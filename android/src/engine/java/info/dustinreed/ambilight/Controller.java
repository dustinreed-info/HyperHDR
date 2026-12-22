package info.dustinreed.ambilight;

import android.app.*;
import android.content.*;
import android.content.pm.ServiceInfo;
import android.os.*;
import android.util.Log;

/** The LED controller and authenticated web UI live independently of Android's sharing grant. */
public final class Controller extends Service {
    private final Handler main=new Handler(Looper.getMainLooper());
    private boolean ready;
    private SonySource sony;
    private RouteLink link;
    private RouteSetup setup;
    private volatile EdgeInput edge;
    private volatile PlayerInput player;
    private static Controller running;

    boolean sourceActive() { return Capture.active || edge!=null || player!=null; }

    // Main thread. A player keeps its input only while it is bound, and never replaces edge input.
    static PlayerZoneService.Direct player(boolean bound) {
        Controller c=running;
        if (c==null) return null;
        c.stopPlayer();
        if (!bound || c.edge!=null) return null;
        PlayerInput input=new PlayerInput(c);
        c.player=input;
        Output.attachEdges(input);
        input.start();
        c.status();
        return input::submit;
    }

    private void stopPlayer() {
        if (player==null) return;
        Output.attachEdges(null);
        player.close();
        player=null;
    }

    // Drop packets from the old socket before changing the HDMI route or sender.
    private void stopEdge() {
        if (edge==null) return;
        Output.attachEdges(null);
        edge.close();
        edge=null;
    }

    private void stopLink() {
        if (link==null) return;
        link.close();
        Output.attach(null,this);
        link=null;
    }

    @Override public IBinder onBind(Intent intent) { return null; }

    @Override public void onCreate() {
        super.onCreate();
        NotificationManager nm=getSystemService(NotificationManager.class);
        nm.createNotificationChannel(new NotificationChannel("controller","LED controller",NotificationManager.IMPORTANCE_LOW));
        // An explicit tap follows the same user-initiated flow as the TV launcher.
        Intent show=new Intent(this,Dashboard.class).setAction(Intent.ACTION_MAIN)
            .addCategory(Intent.CATEGORY_LEANBACK_LAUNCHER);
        PendingIntent open=PendingIntent.getActivity(this,2,show,PendingIntent.FLAG_IMMUTABLE);
        Notification notice=new Notification.Builder(this,"controller").setSmallIcon(R.drawable.icon)
            .setContentTitle("HyperHDR TV").setContentText("LED controller • Open for sharing and startup controls")
            .setOngoing(true).setContentIntent(open).build();
        try {
            if (Build.VERSION.SDK_INT>=29) startForeground(13,notice,ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE);
            else startForeground(13,notice);
            Output.boot(this);
            if (BuildConfig.DEBUG) {
                setup=new RouteSetup(this);
                setup.startWatching();
            }
            ready=true;
            running=this;
        } catch (RuntimeException | LinkageError e) {
            Log.e(Capture.TAG,"Controller unavailable",e);
            stopSelf();
        }
    }

    private final Runnable tick=this::status;

    // Sharing normally supplies the dashboard heartbeat. Edge input can run independently.
    private void status() {
        main.removeCallbacks(tick);
        Output.publish(this,Capture.active);
        if (Output.port==0 || edge!=null || player!=null) main.postDelayed(tick,1000);
    }

    // Same main-thread transition as dashboard pairing, with a single connection check.
    void applyPairing() {
        if (!BuildConfig.DEBUG || Capture.active || !RouteIdentity.paired(this)) return;
        stopLink();
        if (sony!=null) { sony.close(); sony=null; }
        startLink(true);
    }

    private void startLink(boolean check) {
        link=new RouteLink(this);
        Output.attach(link,this);
        link.start(check);
    }

    @Override public int onStartCommand(Intent intent,int flags,int id) {
        if (!ready) return START_NOT_STICKY;
        main.removeCallbacksAndMessages(null);
        boolean automatic=intent==null || intent.getBooleanExtra("automatic",false);
        boolean paired=RouteIdentity.paired(this);
        boolean reload=intent!=null && intent.getBooleanExtra("reload",false);
        if (reload || !automatic) stopEdge();
        if (!paired || reload) stopLink();
        boolean useSony=!paired && automatic && SonyControls.supported() && SonyKey.enabled(this);
        if (sony!=null && (!useSony || (intent!=null && intent.getBooleanExtra("reload",false)))) {
            sony.close();
            sony=null;
        }
        if (paired && link==null) startLink(false);
        if (player==null && edge==null) PlayerZoneService.controllerReady();
        if (useSony && sony==null) sony=new SonySource(this);
        if (automatic && edge==null) {
            EdgeProtocol input=EdgeSettings.read(this);
            if (input!=null) {
                stopPlayer();
                edge=new EdgeInput(this,input);
                Output.attachEdges(edge);
                edge.start();
            }
        }
        status();
        ResultReceiver check=intent==null?null:intent.getParcelableExtra("check");
        // A film sends its own colors, but everything else still needs sharing.
        if (check!=null) check.send(Capture.active || edge!=null ? 1 : 0,null);
        return automatic ? START_STICKY : START_NOT_STICKY;
    }

    @Override public void onDestroy() {
        running=null;
        if (setup!=null) setup.close();
        main.removeCallbacksAndMessages(null);
        stopEdge();
        stopPlayer();
        if (sony!=null) { sony.close(); sony=null; }
        stopLink();
        stopService(new Intent(this,Capture.class));
        Output.shutdown(this);
        stopForeground(STOP_FOREGROUND_REMOVE);
        super.onDestroy();
    }
}
