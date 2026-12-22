package info.dustinreed.ambilight;

import java.nio.ByteBuffer;

/** Colors from a trusted player on this device while it stays bound to PlayerZoneService.
 * The HDMI route, display state and expiry are the same as for edge colors. */
final class PlayerInput implements DirectInput,AutoCloseable {
    private final ByteBuffer rgb=ByteBuffer.allocateDirect(ZoneSamples.COUNT*3);
    private final DisplayMonitor display;
    private volatile boolean awake, closed;
    private volatile long submitted, refused;

    PlayerInput(Controller service) {
        display=new DisplayMonitor(service,ready -> {
            awake=ready;
            if (!ready) Output.endEdges(this);
        });
    }

    void start() { display.start(); }

    @Override public boolean available() { return awake && !closed; }
    @Override public int source() { return SignalState.VIDEO_ZONES; }
    @Override public String status(boolean live) {
        return "Player colors  •  "+(live?"Live":"Waiting for the player")+"\n"+submitted+" submitted   /   "+refused+" refused";
    }

    synchronized boolean submit(int[] colors) {
        int i=0;
        for (int c:colors) {
            rgb.put(i++,(byte)(c>>16));
            rgb.put(i++,(byte)(c>>8));
            rgb.put(i++,(byte)c);
        }
        boolean sent=Output.edges(this,rgb);
        if (sent) submitted++; else refused++;
        return sent;
    }

    @Override public void close() {
        closed=true;
        display.close();
    }
}
