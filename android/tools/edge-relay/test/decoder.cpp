#include "EdgeDecoder.h"
#include <cassert>
#include <cstdio>
#include <vector>

struct Pulse {
  unsigned duration0, duration1, level0, level1;
};

// Encode a known color at each physical index into a 10 MHz synthetic GRB waveform.
static std::vector<Pulse> makeFrame(size_t pixels) {
  std::vector<Pulse> result;
  for (size_t i = 0; i < pixels; ++i) {
    const uint8_t color[] = {uint8_t(255 - i), uint8_t(i), 0xa5};
    for (uint8_t value : color)
      for (int bit = 7; bit >= 0; --bit)
        result.push_back(value & (1 << bit) ? Pulse{8, 4, 1, 0} : Pulse{3, 9, 1, 0});
  }
  result.back().duration1 = 0;
  return result;
}

// Verify each sample, anchor index, color order and rejection of damaged or ambiguous frames.
int main() {
  constexpr edge::Layout profile{31, 17, 0, false};
  uint8_t packet[edge::packetBytes]{};
  auto frame = makeFrame(edge::count);
  assert(edge::decode(frame.data(), frame.size(), profile, packet));
  assert(packet[0] == 2 && packet[1] == 1 && sizeof(packet) == 290);
  for (size_t i = 0; i < edge::count; ++i) {
    assert(packet[2 + 3*i] == i);
    assert(packet[3 + 3*i] == 255 - i);
    assert(packet[4 + 3*i] == 0xa5);
  }
  for (size_t n = 0; n < frame.size(); ++n) assert(!edge::decode(frame.data(), n, profile, packet));
  for (size_t i = 0; i < frame.size(); ++i) {
    auto saved = frame[i];
    frame[i].duration0 = 5;
    assert(!edge::decode(frame.data(), frame.size(), profile, packet));
    frame[i] = saved;
  }
  frame.back().duration1 = 100;
  frame.push_back({});
  assert(edge::decode(frame.data(), frame.size(), profile, packet));
  frame.back().duration0 = 7;
  assert(!edge::decode(frame.data(), frame.size(), profile, packet));
  frame = makeFrame(160);
  assert(edge::decode(frame.data(), frame.size(), {50, 30, 2, true}, packet));
  assert(packet[2] == 2 && packet[2 + 3*17] == 132);
  assert(packet[2 + 3*48] == 82 && packet[2 + 3*65] == 52);
  assert(!edge::decode(frame.data(), frame.size(), {50, 30, 160, false}, packet));
  assert(!edge::decode(frame.data(), frame.size(), {0, 80, 0, false}, packet));
  frame[0].level0 = 0;
  assert(!edge::decode(frame.data(), frame.size(), {50, 30, 0, false}, packet));
  std::puts("96 samples, 2304 truncations, 2304 timing faults and 160-pixel reversed layout passed");
}
