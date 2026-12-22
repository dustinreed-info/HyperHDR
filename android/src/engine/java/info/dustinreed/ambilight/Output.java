package info.dustinreed.ambilight;

import android.app.*;
import android.content.*;
import android.graphics.*;
import android.net.*;
import android.os.*;
import android.view.WindowManager;
import android.widget.*;
import com.google.zxing.*;
import com.google.zxing.common.BitMatrix;
import org.qtproject.qt.android.ServiceContext;
import java.io.*;
import java.net.*;
import java.nio.ByteBuffer;
import java.security.SecureRandom;
import java.util.*;

final class Output {
    static void trial(Capture c,String key) {
        new Thread(() -> new SonyTrial().run(c,key),"SonyLocalDiagnostic").start();
    }

    static native void run(String root, String secret);
    private static native void idle(int reason);
    private static native boolean push(ByteBuffer rgb,int width,int height,int source);
    private static int sonyStatus=SignalState.IDLE;
    private static String sonyNote="";
    private static boolean sonyOwnsInput;
    private static RouteLink link;
    private static Capture capture;
    private static DirectInput edges;
    private static long edgeUntil;

    // All Android inputs share one expiring native priority. Only a submitted packet
    // owns it, and only while the HDMI route and display still permit local output.
    static synchronized void attachEdges(DirectInput sender) {
        if (edges!=null) endEdges(edges);
        edges=sender;
        if (loaded && !Capture.active && !sonyOwnsInput)
            idle(sender==null ? SignalState.IDLE : SignalState.EDGE_WAIT);
    }

    static synchronized boolean edgesAllowed(DirectInput sender) {
        return loaded && sender==edges && sender.available() && !sonyOwnsInput &&
            (link==null || link.playerAllowed());
    }

    static synchronized boolean edges(DirectInput sender,ByteBuffer rgb) {
        if (!edgesAllowed(sender)) return false;
        if (!push(rgb,EdgeProtocol.WIDTH,EdgeProtocol.HEIGHT,sender.source())) return false;
        // Detach the existing display surface during edge input. Reattaching requests
        // a fresh image even if the player has since returned to a stationary menu.
        if (edgeUntil==0 && capture!=null) capture.routeAllowed(false);
        edgeUntil=SystemClock.elapsedRealtime()+EdgeProtocol.EXPIRES_MS;
        return true;
    }

    static synchronized void endEdges(DirectInput sender) {
        if (edges!=sender || edgeUntil==0) return;
        edgeUntil=0;
        if (loaded && !sonyOwnsInput) idle(Capture.active?SignalState.STARTING:SignalState.EDGE_WAIT);
        if (capture!=null && !sonyOwnsInput && (link==null || link.localAllowed())) capture.routeAllowed(true);
    }

    static synchronized void expireEdges(DirectInput sender) {
        if (sender==edges && edgeUntil!=0 &&
                (SystemClock.elapsedRealtime()>=edgeUntil || !edgesAllowed(sender))) endEdges(sender);
    }

    static synchronized boolean filmLive() {
        return edges instanceof PlayerInput && SystemClock.elapsedRealtime()<edgeUntil;
    }

    private static boolean edgeLive() {
        if (edges!=null) expireEdges(edges);
        return edgeUntil!=0;
    }

    static synchronized void attach(RouteLink next,Controller service) {
        link=next;
        if (next==null) {
            sonyState(service,SignalState.IDLE,"");
            if (capture!=null) capture.routeAllowed(!edgeLive());
        }
    }

    static synchronized void linkState(RouteLink sender,Controller service,int next,String message,boolean local) {
        if (sender!=link) return;
        updateSource(service,next,message,!local);
        if (capture!=null) capture.routeAllowed(local && !edgeLive());
    }

    static synchronized void signal(int reason) {
        if (!loaded || sonyOwnsInput || edgeLive()) return;
        if (edges!=null && reason==SignalState.IDLE) { idle(SignalState.EDGE_WAIT); return; }
        idle(reason==SignalState.IDLE && sonyStatus!=SignalState.IDLE ? sonyStatus : reason);
    }
    // Refreshes are only for the paired HDMI player while its grant is current.
    static synchronized boolean menuAllowed(Capture service) {
        return loaded && capture==service && !sonyOwnsInput && link!=null && link.playerAllowed();
    }
    static synchronized boolean frame(ByteBuffer rgb,int w,int h) {
        return loaded && !sonyOwnsInput && !edgeLive() && (link==null || link.localAllowed()) && push(rgb,w,h,SignalState.STREAMING);
    }
    static synchronized boolean videoZones(Capture service,ByteBuffer rgb) {
        return loaded && capture==service && !sonyOwnsInput && !edgeLive() && (link==null || link.localAllowed()) &&
            push(rgb,ZoneGrid.WIDTH,ZoneGrid.HEIGHT,SignalState.VIDEO_ZONES);
    }
    static synchronized boolean sonyFrame(ByteBuffer rgb,int w,int h) {
        return loaded && sonyOwnsInput && push(rgb,w,h,SignalState.HDMI_LIVE);
    }

    // Share priority 150 with MediaProjection. Invalidate old queued frames on every handoff.
    static synchronized void sonyState(Context c,int next,String note) {
        boolean owns=next==SignalState.HDMI_LIVE || next==SignalState.HDMI_DARK ||
            next==SignalState.HDMI_BLOCKED;
        updateSource(c,next,note,owns);
    }

    private static void updateSource(Context c,int next,String note,boolean owns) {
        boolean handoff=owns!=sonyOwnsInput;
        if (owns) edgeUntil=0;
        if (loaded && (handoff || (next!=sonyStatus && (owns || (!Capture.active && !edgeLive()))))) {
            int reason=next==SignalState.HDMI_LIVE ? SignalState.STARTING : next;
            if (Capture.active && !owns) reason=SignalState.STARTING;
            else if (edges!=null && !owns) reason=SignalState.EDGE_WAIT;
            idle(reason);
        }
        sonyOwnsInput=owns;
        sonyStatus=next;
        sonyNote=note;
        publish(c,Capture.active);
    }
    static PlayerZoneService.Direct player(boolean bound) { return Controller.player(bound); }
    static void controls(Dashboard page) { SonyControls.add(page); }
    static native int[] stats();
    static native void quit();
    static String state="Starting the HyperHDR controller…";
    static volatile int port;
    static long heartbeat;
    private static Thread daemon;
    private static long time;
    private static int[] old = new int[4];
    private static volatile boolean loaded;
    private static String address;
    private static String login;
    private static android.net.wifi.WifiManager.MulticastLock multicast;
    static String status() { return state; }

    // The database and all profiles belong to this package alone.
    private static ProfileStore profile;

    static void boot(Controller c) {
        String secret = c.getSharedPreferences("login",0).getString("initial","");
        if (secret.length()<12) throw new IllegalStateException("Missing initial password");
        try {
            profile=new ProfileStore(c.getFilesDir());
        } catch (IOException e) { throw new IllegalStateException("Profile in use or unavailable",e); }
        ServiceContext.load(c);
        loaded = true;
        daemon = new Thread(() -> run(profile.live.toString(),secret),"HyperHDR");
        daemon.start();
        time = SystemClock.elapsedRealtime();
    }

    static synchronized void start(Capture c) {
        capture=c;
        // Surface changes follow published handoffs. frame() also checks expiry between ticks.
        if (link!=null || edges!=null) c.routeAllowed(!sonyOwnsInput && !edgeLive());
        signal(SignalState.STARTING);
        android.net.wifi.WifiManager wifi = c.getApplicationContext().getSystemService(android.net.wifi.WifiManager.class);
        if (wifi != null && c.getPackageManager().hasSystemFeature("android.hardware.wifi")) {
            multicast = wifi.createMulticastLock("HyperHDR-discovery");
            multicast.acquire();
        }
    }

    static synchronized void publish(Context c,boolean live) {
        if (loaded) {
            int[] t = stats();
            long now = SystemClock.elapsedRealtime();
            double scale=1000./Math.max(1,now-time);
            port=t[0];
            state = port>0 ? String.format(Locale.US,
                "%.1f processed/s   •   %.1f preview JPEG/s   •   %.1f DDP sent/s\n%d mapped   /   %d previewed   /   %d sent   /   0 capture interpolations",
                (t[1]-old[1])*scale,(t[2]-old[2])*scale,(t[3]-old[3])*scale,t[1],t[2],t[3]) :
                port<0 ? "HyperHDR failed to start. Check Android logs." : "Starting the native engine…";
            if (port>0 && !live && !sonyOwnsInput && edges==null) state="HyperHDR is online  •  Android sharing is off";
            if (edges!=null) state=edges.status(edgeLive())+"\n"+state;
            if (live && !sonyNote.isEmpty()) state="Sony HDMI 2  •  "+sonyNote+"\n"+state;
            old=t; time=now;
        }
        Intent i=new Intent(c,RuntimeStatus.class).putExtra("summary",Capture.summary)
            .putExtra("hdmi",loaded?sonyNote:"").putExtra("active",live).putExtra("engine",loaded?state:"Native engine stopped")
            .putExtra("port",loaded?port:0);
        if (!Capture.history.isEmpty()) i.putExtra("history",Capture.history);
        if (c instanceof Capture cap && cap.trialResult!=null) i.putExtra("sonyResult",cap.trialResult);
        c.sendBroadcast(i);
    }

    static synchronized void stop(Capture c,boolean keep) {
        if (capture==c) {
            capture=null;
            if (link!=null) link.sharingEnded();
        }
        signal(SignalState.IDLE);
        if (multicast!=null && multicast.isHeld()) multicast.release();
        multicast=null;
        publish(c,false);
        if (!keep) c.stopService(new Intent(c,Controller.class));
    }

    // Only an explicit controller shutdown tears down Qt and its process-lifetime globals.
    static void shutdown(Controller service) {
        if (loaded) {
            org.qtproject.qt.android.network.Shutdown.detach(service);
            signal(SignalState.IDLE);
            loaded=false;
            quit();
        }
        publish(service,false);
        new Thread(() -> {
            try { if (daemon!=null) daemon.join(5000); }
            catch (InterruptedException e) { Thread.currentThread().interrupt(); }
            if (Application.getProcessName().endsWith(":runtime"))
                android.os.Process.killProcess(android.os.Process.myPid());
        },"ControllerShutdown").start();
    }

    // The check is answered by the service process, even if Android discarded the UI process.
    static void resume(Dashboard page,boolean quickStart) {
        if (!Boot.enabled(page)) return;
        Boot.start(page,quickStart ? new ResultReceiver(new Handler(Looper.getMainLooper())) {
            @Override protected void onReceiveResult(int active,Bundle ignored) {
                if (active==0 && Boot.enabled(page) && !SonyKey.enabled(page)) page.quickStart();
            }
        } : null);
    }
    static boolean prepare(Dashboard page) { return Boot.start(page,null); }
    static boolean keep(Dashboard page) { return Boot.enabled(page); }

    private static String localUrl(Context c) {
        ConnectivityManager cm=c.getSystemService(ConnectivityManager.class);
        LinkProperties p=cm.getLinkProperties(cm.getActiveNetwork());
        if (p!=null && port>0) for (LinkAddress a:p.getLinkAddresses()) {
            InetAddress ip=a.getAddress();
            if (ip instanceof Inet4Address && ip.isSiteLocalAddress())
                return "http://"+ip.getHostAddress()+":"+port+"/?preview=1";
        }
        return null;
    }

    static void extras(Dashboard page) {
        SharedPreferences prefs=page.getSharedPreferences("login",0);
        login=prefs.getString("initial",null);
        if (login==null) {
            byte[] random=new byte[12]; new SecureRandom().nextBytes(random);
            login=Base64.getUrlEncoder().withoutPadding().encodeToString(random);
            if (!prefs.edit().putString("initial",login).commit()) throw new IllegalStateException("Storage unavailable");
        }
        page.label(page.panel,(SonyControls.supported()?"SONY":"ANDROID TV")+"    /    Independent calibration • uncalibrated",13,Dashboard.SOFT);
        page.url=page.label(page.panel,"",15,Dashboard.MINT);
        page.qr=new ImageView(page); page.panel.addView(page.qr,page.dp(108),page.dp(108));
        String startup="Automatic startup    ";
        page.action(startup+(Boot.enabled(page)?"On":"Off"),v -> {
            if (Capture.active) { page.detail("Sharing in progress","Stop sharing before changing startup."); return; }
            boolean enable=!Boot.enabled(page);
            if (!page.getSharedPreferences("automation",0).edit().putBoolean("enabled",enable).commit()) return;
            ((Button)v).setText(startup+(enable?"On":"Off"));
            if (enable) Boot.start(page,null);
            else {
                page.stopService(new Intent(page,Controller.class));
                state="Automatic startup off  •  Start sharing to run manually.";
                port=0;
            }
        });
        if (!Boot.enabled(page)) state="Automatic startup off  •  Start sharing to run manually.";
        page.action("Initial sign-in code",v -> {
            AlertDialog d=new AlertDialog.Builder(page).setTitle("HyperHDR • first login")
                .setMessage(login+"\n\nUse on a trusted LAN. Change the password in HyperHDR. This initial code will then stop working.")
                .setPositiveButton("Close",null).create();
            d.getWindow().addFlags(WindowManager.LayoutParams.FLAG_SECURE);
            d.show();
        });
        page.action("WLED & backups",v -> page.detail("Browser configuration",
            "Open the address on your phone. Under LED hardware, discover WLED and verify its identity before saving. Use the backup and restore controls in General. Keep a backup before each change. Never import an active LG controller assignment."));
        page.action("Save local backup",v -> snapshot(page,false));
        page.action("Roll back profile",v -> snapshot(page,true));
        SonyTrial.controls(page);
        page.action("HDMI 2 pairing",v -> RouteControls.open(page));
        EdgeSettings.add(page);
        address=null;
    }

    // Serialize same-process writers as well as taking the cross-process file lock.
    private static synchronized String copyProfile(File base,boolean restore) {
        try (ProfileStore store=new ProfileStore(base)) {
            if (restore) store.restore(); else store.save();
            return restore ? "Restored. Roll back again to undo." : "Saved on this TV.";
        } catch (IOException | RuntimeException e) {
            return "Backup operation failed. " + e.getMessage();
        }
    }

    private static void snapshot(Dashboard page,boolean restore) {
        if (Capture.active || Boot.enabled(page)) { page.detail("Profile busy","Stop sharing and turn Automatic startup off before changing backups."); return; }
        String title=restore ? "Roll back Sony profile?" : "Save a local backup?";
        String help=restore ? "Swap this TV’s settings, password, controller and LUTs with its backup. Check the controller assignment before restarting." :
            "Replace this TV’s previous backup with its current settings, password, controller and LUTs. Uninstalling deletes both copies.";
        new AlertDialog.Builder(page).setTitle(title).setMessage(help)
            .setNegativeButton("Cancel",null)
            .setPositiveButton(restore ? "Roll back" : "Save",(d,id) -> new Thread(() -> {
                String result=copyProfile(page.getFilesDir(),restore);
                page.runOnUiThread(() -> {
                    if (!page.isFinishing() && !page.isDestroyed()) page.detail("Sony profile",result);
                });
            },"ProfileBackup").start()).show();
    }

    // Encode the address only, never the login secret.
    static void refresh(Dashboard page) {
        if (Capture.active && SystemClock.elapsedRealtime()-heartbeat>8000) {
            Capture.active=false; port=0; state="No runtime heartbeat. Request capture again.";
        }
        String url=localUrl(page);
        page.url.setText(url!=null ? url : "Web address appears when the controller is online on your LAN.");
        page.qr.setVisibility(url==null ? android.view.View.GONE : android.view.View.VISIBLE);
        if (url==null || url.equals(address)) return;
        try {
            BitMatrix code=new MultiFormatWriter().encode(url,BarcodeFormat.QR_CODE,240,240);
            Bitmap bitmap=Bitmap.createBitmap(240,240,Bitmap.Config.RGB_565);
            for (int y=0;y<240;y++) for(int x=0;x<240;x++) bitmap.setPixel(x,y,code.get(x,y)?Color.BLACK:Color.WHITE);
            page.qr.setImageBitmap(bitmap); address=url;
        } catch (WriterException ignored) { page.qr.setVisibility(android.view.View.GONE); }
    }
}
