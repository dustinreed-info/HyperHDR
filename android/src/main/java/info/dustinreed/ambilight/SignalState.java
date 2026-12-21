package info.dustinreed.ambilight;

/** Wire values used by the native controller and authenticated live preview. */
final class SignalState {
    static final int IDLE=0, STREAMING=1, PAUSED=2, STALE=3, DARK=4, STARTING=5, DIAGNOSTIC=6;
    static final int HDMI_WAIT=7, HDMI_LIVE=8, HDMI_RETRY=9, HDMI_DENIED=10, HDMI_DARK=11, HDMI_BLOCKED=12, HDMI_UNSUPPORTED=13;

    static final int PAIR_TV=14, PAIR_WAIT=15, PAIR_READY=16, PAIR_ERROR=17, PAIR_DRAIN=18;

    static final int PAIR_SHARE=19, PAIR_NO_PLAYER=20, PAIR_INPUT_WAIT=21;
    static final int INDICATOR_ONLY=22;
    static final int VIDEO_ZONES=23;
    static final int EDGE_COLORS=24, EDGE_WAIT=25;

    // Lack of an Android sharing session is independent of the last TV input check.
    static int playerStatus(boolean sharing,boolean allowed) {
        if (!sharing) return PAIR_SHARE;
        return allowed?PAIR_READY:PAIR_WAIT;
    }

    static int classify(Meter meter,long now) {
        if (meter.indicatorOnly) return INDICATOR_ONLY;
        if (now-(meter.last==0 ? meter.begin : meter.last)>1500) return STALE;
        if (meter.last==0) return STARTING;
        if (meter.blackSince!=0 && (meter.delivered==0 || now-meter.blackSince>2000)) return DARK;
        return STREAMING;
    }

    static boolean canPause(boolean keep,boolean sweep,boolean trial) {
        return keep && !sweep && !trial;
    }

    static boolean canResume(boolean paused,boolean interactive,boolean locked) {
        return paused && interactive && !locked;
    }
}
