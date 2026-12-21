package info.dustinreed.ambilight;

/** A wake event is a reason to check the display, never permission to use it. */
final class WakeState {
    private boolean off, ready, known;
    private int attempts;

    void screen(boolean off) {
        this.off=off;
        attempts=0;
    }

    boolean update(boolean interactive,boolean locked) {
        boolean next=!off && interactive && !locked;
        boolean changed=!known || next!=ready;
        ready=next;
        known=true;
        return changed;
    }

    boolean ready() { return ready; }

    // Screen off has its own broadcast. Only retry a pending unlock or initial startup.
    int retryDelay() {
        if (off || ready) return 0;
        if (attempts<10) {
            attempts++;
            return 500;
        }
        return 5000;
    }
}
