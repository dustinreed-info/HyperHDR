package info.dustinreed.ambilight;

import android.content.*;
import android.graphics.Bitmap;
import android.os.*;
import android.view.PixelCopy;
import android.view.Surface;
import java.util.concurrent.atomic.AtomicBoolean;

/** Reference sender. Only the unprotected MP4 player's own Surface is passed to PixelCopy.
 * https://developer.android.com/reference/android/view/PixelCopy
 */
final class LocalVideoZones implements ServiceConnection,AutoCloseable {
    private final Context context;
    private final Surface source;
    private final HandlerThread thread=new HandlerThread("LocalVideoZones");
    private final Handler worker;
    private final AtomicBoolean pending=new AtomicBoolean();
    private final int[] pixels=new int[ZoneSamples.WIDTH*ZoneSamples.HEIGHT];
    private final int[] colors=new int[ZoneSamples.COUNT];
    private final Bitmap bitmap=Bitmap.createBitmap(ZoneSamples.WIDTH,ZoneSamples.HEIGHT,Bitmap.Config.ARGB_8888);
    private volatile IPlayerZones output;
    private volatile boolean closed;
    private boolean bound;
    private long next;

    LocalVideoZones(Context context,Surface source) {
        this.context=context;
        this.source=source;
        thread.start();
        worker=new Handler(thread.getLooper());
        try {
            bound=context.bindService(new Intent(context,PlayerZoneService.class),this,Context.BIND_AUTO_CREATE);
        } catch (RuntimeException ignored) { }
    }

    @Override public void onServiceConnected(ComponentName name,IBinder service) {
        if (!closed) output=IPlayerZones.Stub.asInterface(service);
    }
    @Override public void onServiceDisconnected(ComponentName name) { output=null; }

    // Keep the display thread independent of sampling and Binder. Drop frames under load.
    void updated() {
        long stamp=SystemClock.elapsedRealtimeNanos();
        if (closed || output==null || stamp<next || !pending.compareAndSet(false,true)) return;
        next=stamp+32_000_000L;
        if (!worker.post(() -> copy(stamp))) pending.set(false);
    }

    private void copy(long stamp) {
        IPlayerZones target=output;
        try {
            if (!closed && target!=null && source.isValid() && target.ready()) {
                PixelCopy.request(source,bitmap,result -> {
                    try {
                        if (result==PixelCopy.SUCCESS && !closed && output==target &&
                                ZoneSamples.recent(stamp,SystemClock.elapsedRealtimeNanos())) {
                            bitmap.getPixels(pixels,0,ZoneSamples.WIDTH,0,0,ZoneSamples.WIDTH,ZoneSamples.HEIGHT);
                            ZoneSamples.reduce(pixels,colors);
                            target.submit(stamp,colors);
                        }
                    } catch (RemoteException | RuntimeException ignored) {
                        // Normal projection continues during a controller restart.
                    } finally { pending.set(false); }
                },worker);
                return;
            }
        } catch (RemoteException | RuntimeException ignored) { }
        pending.set(false);
    }

    @Override public void close() {
        if (closed) return;
        closed=true;
        output=null;
        if (bound) context.unbindService(this);
        thread.quitSafely();
    }
}
