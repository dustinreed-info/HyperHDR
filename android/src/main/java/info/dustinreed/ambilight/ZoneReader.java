package info.dustinreed.ambilight;

import android.annotation.TargetApi;
import android.content.Context;
import android.graphics.PixelFormat;
import android.media.quality.*;
import android.os.Handler;

/** Isolate all Android 16 symbols. Registration alone does not establish usable colors.
 * https://developer.android.com/reference/android/media/quality/MediaQualityManager
 */
@TargetApi(36)
final class ZoneReader implements AutoCloseable {
    interface Sink {
        void colors(boolean valid,int width,int height,int[] rgb);
        void lost();
    }

    private final MediaQualityManager manager;
    private final Sink sink;
    private final String client;
    private boolean registered,requested,closed;
    private final MediaQualityManager.AmbientBacklightCallback callback=this::onEvent;

    ZoneReader(Context context,Sink sink) {
        manager=context.getSystemService(MediaQualityManager.class);
        client=context.getPackageName();
        this.sink=sink;
    }

    // All Android callbacks run on the same capture worker as projection.
    boolean open(Handler worker) {
        if (manager==null || manager.isAmbientBacklightEnabled()) return false;
        manager.registerAmbientBacklightCallback(worker::post,callback);
        registered=true;
        manager.setAmbientBacklightSettings(new AmbientBacklightSettings(
            AmbientBacklightSettings.SOURCE_VIDEO,60,PixelFormat.RGB_888,
            ZoneGrid.WIDTH,ZoneGrid.HEIGHT,false,0));
        manager.setAmbientBacklightEnabled(true);
        requested=true;
        return true;
    }

    // An interruption transfers ownership. Do not disable another application's detector.
    private void onEvent(AmbientBacklightEvent event) {
        if (closed || event==null) return;
        int type=event.getEventType();
        if (type==AmbientBacklightEvent.AMBIENT_BACKLIGHT_EVENT_INTERRUPTED ||
                type==AmbientBacklightEvent.AMBIENT_BACKLIGHT_EVENT_DISABLED) {
            requested=false;
            sink.lost();
        } else if (type==AmbientBacklightEvent.AMBIENT_BACKLIGHT_EVENT_METADATA_AVAILABLE) {
            AmbientBacklightMetadata m=event.getMetadata();
            if (m==null || !client.equals(m.getPackageName())) return;
            boolean valid=m.getSource()==AmbientBacklightSettings.SOURCE_VIDEO &&
                m.getColorFormat()==PixelFormat.RGB_888 &&
                m.getCompressionAlgorithm()==AmbientBacklightMetadata.ALGORITHM_NONE;
            sink.colors(valid,m.getHorizontalZonesCount(),m.getVerticalZonesCount(),m.getZoneColors());
        }
    }

    @Override public void close() {
        if (closed) return;
        closed=true;
        if (requested) {
            try { manager.setAmbientBacklightEnabled(false); }
            catch (RuntimeException | LinkageError ignored) { }
        }
        if (registered) {
            try { manager.unregisterAmbientBacklightCallback(callback); }
            catch (RuntimeException | LinkageError ignored) { }
        }
    }
}
