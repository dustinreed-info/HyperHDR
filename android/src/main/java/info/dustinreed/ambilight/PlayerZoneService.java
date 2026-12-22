package info.dustinreed.ambilight;

import android.app.Service;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.os.*;
import java.util.concurrent.atomic.AtomicBoolean;

/** Local, signature-restricted input. Binding cannot start capture or grant consent.
 * The colors go to the controller under the same HDMI route checks. A sharing session is paused
 * while they arrive, because copying the screen next to a 4K HDR film can hang the graphics driver.
 * https://developer.android.com/develop/background-work/services/aidl
 */
public final class PlayerZoneService extends Service {
    interface Receiver { void frame(int[] colors); }
    interface Direct { boolean submit(int[] colors); }
    private volatile Direct direct;
    private long opened, last;
    private static volatile Endpoint current;
    private static PlayerZoneService bound;

    // Main thread. A player can connect before the controller runs, for example after an update.
    static void controllerReady() {
        if (bound!=null) bound.direct=Output.player(true);
    }

    // Each route has its own lifetime. A pending frame cannot enter a later session.
    static final class Endpoint implements AutoCloseable {
        private final Handler worker;
        private final Receiver receiver;
        private final AtomicBoolean pending=new AtomicBoolean();
        private final long opened=SystemClock.elapsedRealtimeNanos();
        private long last;

        Endpoint(Handler worker,Receiver receiver) {
            this.worker=worker;
            this.receiver=receiver;
            current=this;
        }

        synchronized boolean offer(long timestamp,int[] colors) {
            if (current!=this || !ZoneSamples.valid(colors,timestamp,opened,last,SystemClock.elapsedRealtimeNanos()) ||
                    !pending.compareAndSet(false,true)) return false;
            // Local Binder calls may reuse the caller's array as soon as submit returns.
            int[] copy=colors.clone();
            if (!worker.post(() -> {
                try {
                    if (current==this && ZoneSamples.recent(timestamp,SystemClock.elapsedRealtimeNanos()))
                        receiver.frame(copy);
                } finally { pending.set(false); }
            })) {
                pending.set(false);
                return false;
            }
            last=timestamp;
            return true;
        }

        @Override public void close() {
            if (current==this) current=null;
        }
    }

    private boolean trusted() {
        int caller=Binder.getCallingUid();
        int own=android.os.Process.myUid();
        return caller==own || getPackageManager().checkSignatures(caller,own)==PackageManager.SIGNATURE_MATCH;
    }

    private final IPlayerZones.Stub input=new IPlayerZones.Stub() {
        @Override public boolean ready() { return trusted() && (current!=null || direct!=null); }
        @Override public boolean submit(long capturedNs,int[] colors) {
            if (!trusted()) return false;
            if (direct!=null) return direct(capturedNs,colors);
            Endpoint target=current;
            return target!=null && target.offer(capturedNs,colors);
        }
    };

    private synchronized boolean direct(long stamp,int[] colors) {
        Direct target=direct;
        if (target==null || !ZoneSamples.valid(colors,stamp,opened,last,SystemClock.elapsedRealtimeNanos())) return false;
        last=stamp;
        return target.submit(colors);
    }

    @Override public IBinder onBind(Intent intent) {
        opened=SystemClock.elapsedRealtimeNanos();
        bound=this;
        direct=Output.player(true);
        return input;
    }

    @Override public boolean onUnbind(Intent intent) {
        bound=null;
        direct=null;
        Output.player(false);
        return false;
    }
}
