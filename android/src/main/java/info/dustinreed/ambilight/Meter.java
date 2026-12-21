package info.dustinreed.ambilight;

import java.util.Locale;

/** One observation window. A repeated picture may be a genuinely static scene. */
final class Meter {
    static final int[] WIDTH = {256,384,512,640,768};
    static final int[] HEIGHT = {144,216,288,360,432};
    long begin, last, blackSince, acquired, repeats, delivered, errors, processingNs, maxNs, black, skips;
    static final int INDICATOR_ONLY=4, FLAT_GRAY=8;
    private long flatSince;
    private long movingSamples;
    boolean identical, dark, indicatorOnly;
    long indicatorSamples;
    private long lastSubmission;

    private long nextFrame;
    private long submittedSample, recheckedSample;
    long menuRefreshes;

    // A refresh needs its own successful image delivery. No output or
    // sample counter advances just because we ask Android for a new buffer.
    void submitted() {
        delivered++;
        submittedSample=acquired;
        lastSubmission=last;
    }

    // Give short cuts to black the ordinary source timeout. An isolated
    // indicator never renews the timer or counts as a submitted picture.
    boolean waitingForTimeout(long now) {
        return indicatorOnly && delivered>0 && now-lastSubmission<1500;
    }

    // Give the original reader time to recover from loading screens.
    boolean retryFlatVideo(long now) {
        return flatSince!=0 && now-flatSince>=2500 && now-last<=500 && identical;
    }

    // Don't keep an expensive GL consumer just because a surface produced callbacks.
    boolean textureHasPicture(long now) {
        return movingSamples>=2 && !dark && !indicatorOnly && now-last<=1500;
    }

    // Leave 600 ms for Android to respond before the native source times out.
    // A stalled or blank consumer must still time out normally.
    long menuDelay(long now) {
        if (dark || indicatorOnly || acquired!=submittedSample || acquired==recheckedSample ||
            SignalState.classify(this,now)!=SignalState.STREAMING) return -1;
        return Math.max(0,900-(now-last));
    }

    void menuRequested() {
        recheckedSample=acquired;
        menuRefreshes++;
    }

    private boolean sampledEarly;

    Meter(long start) { begin = start; }

    // A new surface can produce a black placeholder and a real picture within
    // one frame interval. A still launcher may never submit that picture again.
    // Keep the original deadline and allow at most one such read per surface.
    boolean due(long nowNs,int ceiling) {
        if (nowNs+1000000L<nextFrame) {
            if (!sampledEarly && acquired==1 && (dark || indicatorOnly)) {
                sampledEarly=true;
                return true;
            }
            skips++;
            return false;
        }
        long period=1000000000L/ceiling;
        nextFrame=Math.max(nowNs-period/2,nextFrame)+period;
        return true;
    }

    void accept(long now, int flags, long ns) {
        acquired++;
        last = now;
        identical = (flags & 1) != 0;
        dark = (flags & 2) != 0;
        indicatorOnly = (flags & INDICATOR_ONLY) != 0;
        if (indicatorOnly) indicatorSamples++;
        if (indicatorOnly && (flags & FLAT_GRAY)!=0) {
            if (flatSince==0 || !identical) flatSince=now;
        } else flatSince=0;
        if (!indicatorOnly && !dark && !identical) movingSamples++;
        if (identical) repeats++;
        if (dark) {
            black++;
            if (blackSince == 0) blackSince = now;
        } else blackSince = 0;
        processingNs += ns;
        maxNs = Math.max(ns, maxNs);
    }

    String health(long now) {
        if (indicatorOnly)
            return "Only the sharing indicator is visible. Waiting for a picture. Protected video may be missing.";
        if (now - (last == 0 ? begin : last) > 3000)
            return "No new buffers • static picture, hidden surface or paused source";
        if (blackSince != 0 && now - blackSince > 2000)
            return "Dark pixels • check a bright menu. Secure video or overlays can be missing.";
        if (last == 0) return "Waiting for the first frame";
        return identical ? "Unchanged picture" : "Receiving pixels";
    }

    String report(int index, long now) {
        double sec = Math.max(1, now - begin) / 1000.;
        return String.format(Locale.US,
            "%d×%d   %.1f s   %.2f read/s   %.2f changed/s\n%d sampled   %d identical   %d dark   %d errors   %d skipped\nPack %.2f ms avg / %.2f ms max   •   %d submitted to engine",
            WIDTH[index], HEIGHT[index], sec, (acquired+skips+errors)/sec, (acquired-repeats)/sec,
            acquired, repeats, black, errors, skips, processingNs/Math.max(1,acquired)/1e6, maxNs/1e6, delivered);
    }
}
