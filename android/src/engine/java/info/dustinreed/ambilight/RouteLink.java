package info.dustinreed.ambilight;

import android.os.*;
import java.io.*;
import java.net.*;
import javax.net.ssl.*;

/** Optional paired controllers. Only an HDMI 2 time interval crosses the authenticated connection.
 * The player continues to do local screen sharing, LED mapping and web preview on its own CPU. */
final class RouteLink implements AutoCloseable {
    private static final int PORT=17492, REQUEST=0x52543132, CHECK=0x43483132;
    private final Controller owner;
    private final boolean tv;
    private final RouteLease lease=new RouteLease();
    private final Handler main=new Handler(Looper.getMainLooper());
    private volatile boolean closed, awake;
    private volatile int generation;
    private volatile String issue="";
    private static final String INPUT_WAIT="Sony input unavailable • Checking again";
    private long lastError, setupUntil;
    private volatile long checkedUntil;

    // Log exception types only. Transport messages can contain addresses and certificate fields.
    private void failure(String stage,Exception e) {
        if (closed || now()-lastError<10000) return;
        lastError=now();
        String kind=e.getClass().getSimpleName();
        if (e.getCause()!=null) kind+=" / "+e.getCause().getClass().getSimpleName();
        android.util.Log.i(Capture.TAG,"HDMI pairing "+stage+" • "+kind);
    }
    private volatile SSLServerSocket listener;
    private volatile SSLSocket connection;
    private final Thread io, check;
    private int previous=-1;
    private boolean previousAllowed;
    private String last="";
    private final DisplayMonitor display;

    // Every actual transition invalidates both the route and replies still in flight.
    private void displayChanged(boolean ready) {
        synchronized (lease) {
            awake=ready;
            ++generation;
            checkedUntil=0;
            lease.clear();
        }
        publish();
    }

    RouteLink(Controller c) {
        owner=c;
        display=new DisplayMonitor(c,this::displayChanged);
        tv=SonyControls.supported();
        io=new Thread(this::network,"RouteTLS");
        check=new Thread(this::poll,"SonyInput");
    }

    void start(boolean checkSetup) {
        if (BuildConfig.DEBUG && checkSetup) setupUntil=now()+20000;
        if (tv) lease.restartTv(now());
        display.start();
        io.start();
        if (tv) check.start();
        main.postDelayed(tick,200);
    }

    private static long now() { return SystemClock.elapsedRealtime(); }

    // Call for every incoming frame as well as on the timer. Never accept a stale peer.
    boolean localAllowed() {
        return !closed && awake && (tv ? lease.tvLocal(now()) : owner.sourceActive() &&
            (lease.left(now())>0 || (lease.held(now()) && Output.filmLive())));
    }

    boolean playerAllowed() { return !tv && localAllowed(); }

    // Drop any old reply in flight as well as the previous session's deadline.
    void sharingEnded() {
        if (tv || owner.sourceActive()) return;
        synchronized (lease) {
            ++generation;
            lease.clear();
        }
    }

    private final Runnable tick=new Runnable() {
        public void run() {
            if (closed) return;
            publish();
            main.postDelayed(this,200);
        }
    };

    private void publish() {
        boolean allow=localAllowed();
        String problem=issue;
        int next;
        if (!awake) next=SignalState.PAUSED;
        else if (!problem.isEmpty()) next=INPUT_WAIT.equals(problem)?SignalState.PAIR_INPUT_WAIT:SignalState.PAIR_ERROR;
        else if (!tv) next=SignalState.playerStatus(owner.sourceActive(),allow);
        else if (allow) next=SignalState.HDMI_WAIT;
        else if (lease.left(now())==0) next=SignalState.PAIR_DRAIN;
        else next=lease.playerRequested(now())?SignalState.PAIR_TV:SignalState.PAIR_NO_PLAYER;
        String text=switch(next) {
            case SignalState.PAUSED -> "Paused during standby";
            case SignalState.PAIR_ERROR, SignalState.PAIR_INPUT_WAIT -> problem;
            case SignalState.PAIR_SHARE -> "Sharing is off • Select Start Android sharing on this player";
            case SignalState.PAIR_NO_PLAYER -> "HDMI 2 selected • Check the paired player and its sharing permission";
            case SignalState.PAIR_DRAIN -> "Waiting for the previous LED source to stop";
            case SignalState.PAIR_TV -> "HDMI 2 selected • Use Live Preview on the paired player";
            case SignalState.PAIR_WAIT -> "Player paused • Waiting for the TV to confirm HDMI 2";
            case SignalState.PAIR_READY -> Capture.active ? "HDMI 2 selected • Player sharing active" :
                "HDMI 2 selected • Edge input enabled";
            default -> "Waiting for HDMI 2";
        };
        if (next!=previous || !last.equals(text) || allow!=previousAllowed) {
            previousAllowed=allow;
            previous=next;
            last=text;
            Output.linkState(this,owner,next,text,allow);
        }
        if (tv && !allow) lease.tvQuiet(now());
    }

    // On the TV only, ask for input identity. The paired mode never requests a Sony screenshot.
    private void poll() {
        try {
            SonyApi api=new SonyApi();
            String key=SonyKey.read(owner);
            boolean checked=false;
            while (!closed) {
                if (!awake) { Thread.sleep(500); continue; }
                int token=generation;
                try {
                    if (!checked) { api.checkInput(); checked=true; }
                    long start=now();
                    boolean match=api.hdmi2(key);
                    synchronized (lease) {
                        if (token==generation && !closed && awake) {
                            lease.observed(start,match);
                            checkedUntil=start+RouteLease.MAX_MS;
                            issue="";
                        }
                    }
                    Thread.sleep(Math.max(300,1300-(now()-start)));
                } catch (SonyApi.Refusal denied) { throw denied; }
                catch (IOException temporary) {
                    checkedUntil=0;
                    lease.clear();
                    issue=INPUT_WAIT;
                    Thread.sleep(2000);
                }
            }
        } catch (InterruptedException stop) { Thread.currentThread().interrupt(); }
        catch (Exception error) {
            checkedUntil=0;
            lease.clear();
            issue="Sony input authorization unavailable • Check HDMI 2 settings";
        }
    }

    private void network() {
        try {
            RouteIdentity id=new RouteIdentity(owner);
            while (!closed) {
                try {
                    if (tv) serve(id);
                    else if (awake && (owner.sourceActive() || setupUntil>now())) query(id);
                } catch (Exception e) {
                    failure(tv?"server":"client",e);
                    if (!tv) lease.lost();
                }
                if (!closed) Thread.sleep(750);
            }
        } catch (InterruptedException stop) { Thread.currentThread().interrupt(); }
        catch (Exception error) {
            lease.clear();
            issue="HDMI 2 pairing unavailable • Check both certificates";
        }
    }

    // One peer at a time. Reject unexpected IPs before the TLS handshake. No remote control methods.
    private void serve(RouteIdentity id) throws Exception {
        try (SSLServerSocket server=(SSLServerSocket)id.tls.getServerSocketFactory().createServerSocket()) {
            listener=server;
            server.setReuseAddress(true);
            server.setNeedClientAuth(true);
            server.bind(new InetSocketAddress(PORT),1);
            server.setSoTimeout(1200);
            if (setupUntil>now() && !closed) {
                RouteSetup.reply(owner,"listening");
                setupUntil=0;
            }
            while (!closed) {
                try (SSLSocket socket=(SSLSocket)server.accept()) {
                    connection=socket;
                    if (!awake || !id.peer.equals(socket.getInetAddress())) continue;
                    id.handshake(socket,true);
                    DataInputStream in=new DataInputStream(socket.getInputStream());
                    DataOutputStream out=new DataOutputStream(socket.getOutputStream());
                    while (awake && !closed) {
                        int command=in.readInt();
                        if (BuildConfig.DEBUG && command==CHECK) {
                            // Verify the selected route without reserving it or starting projection.
                            synchronized (lease) {
                                long time=now();
                                command=awake && !closed && checkedUntil>time ? (lease.left(time)>0?1:0) : -1;
                            }
                            out.writeInt(command);
                            out.flush();
                            break;
                        }
                        if (command!=REQUEST) break;
                        out.writeInt(awake && !closed?lease.offer(now()):0);
                        out.flush();
                        Thread.sleep(150);
                    }
                } catch (SocketTimeoutException idle) { /* Check for shutdown between accepts. */ }
                catch (IOException disconnect) { failure("peer",disconnect); }
                finally { connection=null; }
            }
        } finally { listener=null; }
    }

    // One outstanding request. Use a local monotonic clock so clock skew cannot extend the lease.
    private void query(RouteIdentity id) throws Exception {
        try (SSLSocket socket=(SSLSocket)id.tls.getSocketFactory().createSocket()) {
            connection=socket;
            socket.connect(new InetSocketAddress(id.peer,PORT),1800);
            id.handshake(socket,false);
            DataInputStream in=new DataInputStream(socket.getInputStream());
            DataOutputStream out=new DataOutputStream(socket.getOutputStream());
            if (!closed && awake && !Capture.active && setupUntil>now()) {
                int token=generation;
                out.writeInt(CHECK);
                out.flush();
                int observed=in.readInt();
                if (!closed && awake && token==generation && (observed==0 || observed==1)) {
                    RouteSetup.reply(owner,observed==1?"selected":"other");
                    setupUntil=0;
                }
                return;
            }
            while (!closed && awake && owner.sourceActive()) {
                int token=generation;
                long start=now();
                out.writeInt(REQUEST);
                out.flush();
                int remaining=in.readInt();
                synchronized (lease) {
                    if (token==generation && !closed && awake && owner.sourceActive())
                        lease.received(start,now(),remaining);
                }
                Thread.sleep(RouteLease.pollDelay(start,now()));
            }
        } finally { connection=null; lease.lost(); }
    }

    @Override public void close() {
        closed=true;
        lease.clear();
        display.close();
        main.removeCallbacksAndMessages(null);
        io.interrupt();
        check.interrupt();
        final SSLServerSocket server=listener;
        final SSLSocket socket=connection;
        new Thread(() -> {
            try { if (server!=null) server.close(); } catch (IOException ignored) {}
            try { if (socket!=null) socket.close(); } catch (IOException ignored) {}
        },"RouteClose").start();
    }
}
