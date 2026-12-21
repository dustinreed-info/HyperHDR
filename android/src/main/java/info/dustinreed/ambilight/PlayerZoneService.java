package info.dustinreed.ambilight;

import android.app.Service;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.os.*;
import java.util.concurrent.atomic.AtomicBoolean;

/** Local, signature-restricted input. Binding cannot start capture, grant consent or turn on lights.
 * https://developer.android.com/develop/background-work/services/aidl
 */
public final class PlayerZoneService extends Service {
    interface Receiver { void frame(int[] colors); }
    private static volatile Endpoint current;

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
        @Override public boolean ready() { return trusted() && current!=null; }
        @Override public boolean submit(long capturedNs,int[] colors) {
            Endpoint target=current;
            return target!=null && trusted() && target.offer(capturedNs,colors);
        }
    };

    @Override public IBinder onBind(Intent intent) { return input; }
}
