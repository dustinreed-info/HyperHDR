package info.dustinreed.ambilight;

import java.nio.ByteBuffer;

/** One worker owns this grid. Only a changing, spatial video signal wins priority. */
final class ZoneGrid {
    static final int WIDTH=32, HEIGHT=18;
    private static final long STALE_MS=750;
    final ByteBuffer rgb=ByteBuffer.allocateDirect(WIDTH*HEIGHT*3);
    private long last=-1, lastChange=-1;
    private boolean ready;
    long received, changed, dark, submitted, rejected;

    void reset() {
        ready=false;
        last=lastChange=-1;
    }

    boolean live(long now) {
        return ready && now>=last && now-lastChange<STALE_MS;
    }

    // PixelFormat.RGB_888 as packed 0xRRGGBB. Reject a changed geometry,
    // compressed data or a different source instead of guessing its layout.
    boolean accept(long now,boolean valid,int width,int height,int[] colors) {
        if (!valid || width!=WIDTH || height!=HEIGHT || colors==null || colors.length!=WIDTH*HEIGHT) {
            rejected++;
            reset();
            return false;
        }
        // Some drivers keep repeating their last grid when the video plane vanishes.
        if (last>=0 && (now<last || now-last>=STALE_MS || (ready && !live(now)))) reset();
        int index=0, lit=0;
        boolean different=false;
        for (int color:colors) {
            int red=(color>>16)&255, green=(color>>8)&255, blue=color&255;
            if (red>3 || green>3 || blue>3) lit++;
            different |= rgb.get(index)!=(byte)red || rgb.get(index+1)!=(byte)green || rgb.get(index+2)!=(byte)blue;
            rgb.put(index++,(byte)red);
            rgb.put(index++,(byte)green);
            rgb.put(index++,(byte)blue);
        }
        received++;
        // A single lit zone could be a sharing badge on a black background.
        if (lit<2) {
            dark++;
            reset();
            return false;
        }
        if (last>=0 && different) {
            changed++;
            lastChange=now;
            ready=true;
        }
        last=now;
        return ready;
    }
}
