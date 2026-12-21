#include "wled_pixel_fixture.h"

// Test one saved solid color across every dither phase. The controller allowance is
// part of WLED's estimate. The fixture has no model of the electrical installation.
void checkEstimate(uint16_t brightness, uint32_t rgb, int low, int high) {
  int smallest = 10000, largest = 0;
  for (int phase = 0; phase < 8; ++phase) {
    int total = 120;
    int start = 0;
    for (int length : {58, 36, 25, 27}) {
      BusDigital bus;
      bus._bri16 = brightness;
      bus.count = length;
      bus._ditherPhase = phase;
      for (int i = 0; i < length; ++i)
        bus.encodePixelQ8(i, start+i, R(rgb)<<8, G(rgb)<<8, B(rgb)<<8, 0, rgb);
      bus.estimateCurrent();
      total += bus._milliAmpsTotal;
      start += length;
    }
    smallest = std::min(smallest, total);
    largest = std::max(largest, total);
  }
  std::printf("RGB %06x at %.3f/255, modeled %d to %d mA across eight phases\n",
              rgb, brightness / 256., smallest, largest);
  assert(smallest == low && largest == high);
}
