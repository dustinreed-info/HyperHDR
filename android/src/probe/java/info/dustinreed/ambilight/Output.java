package info.dustinreed.ambilight;

import java.nio.ByteBuffer;

final class Output {
    static void trial(Capture c,String key) { c.completeTrial("No vendor requests in offline mode."); }

    static String status() { return "Offline probe  •  No network or LED output"; }
    static void start(Capture service) {}
    static boolean menuAllowed(Capture service) { return false; }
    static boolean frame(ByteBuffer rgb, int width, int height) { return false; }
    static boolean videoZones(Capture service,ByteBuffer rgb) { return false; }
    static void publish(Capture c,boolean live) {}
    static void signal(int reason) {}
    static boolean prepare(Dashboard page) { return true; }
    static boolean keep(Dashboard page) { return false; }
    static void resume(Dashboard page, boolean quickStart) {}
    static void stop(Capture c,boolean keep) {}
    static PlayerZoneService.Direct player(boolean bound) { return null; }
    static void controls(Dashboard page) {}
    static void extras(Dashboard page) {}
    static void refresh(Dashboard page) {}
}
