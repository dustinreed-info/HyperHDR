package info.dustinreed.ambilight;

// Version 1 sends aggregate video colors from a cooperating local player.
// Time uses SystemClock.elapsedRealtimeNanos(). Each frame contains exactly
// 32 x 18 packed 0x00RRGGBB values in row-major display order.
interface IPlayerZones {
    boolean ready();
    boolean submit(long capturedNs, in int[] colors);
}
