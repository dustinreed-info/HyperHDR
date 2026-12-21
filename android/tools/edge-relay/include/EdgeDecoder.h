#pragma once
#include <stddef.h>
#include <stdint.h>

// Standalone GRB lighting-output adapter. No HDMI or video data are accepted.
namespace edge {
constexpr size_t horizontal = 31, vertical = 17;
constexpr size_t count = 2 * (horizontal + vertical);
constexpr size_t packetBytes = 2 + 3 * count;

// Source distances in pixel steps between corners. Corner indices do not repeat.
struct Layout {
  size_t across;
  size_t down;
  size_t bottomLeft;
  bool reverse;
};

// Scale each edge independently, keeping all four corners and the viewer's orientation.
inline size_t sourceIndex(size_t target, const Layout& layout) {
  const auto half = layout.across + layout.down;
  const auto span = horizontal + vertical;
  const auto local = target % span;
  const auto distance = local < vertical ? (local * layout.down + vertical / 2) / vertical
      : layout.down + ((local - vertical) * layout.across + horizontal / 2) / horizontal;
  const auto along = (target / span) * half + distance;
  return (layout.bottomLeft + (layout.reverse ? 2 * half - along : along)) % (2 * half);
}

// Validate all high pulses and periods before publishing a packet. RMT at 10 MHz
// can end the last low phase at an idle threshold or report it as zero.
template<typename Symbol>
bool decode(const Symbol* symbols, size_t length, const Layout& layout, uint8_t (&packet)[packetBytes]) {
  if (!symbols || !layout.across || !layout.down || layout.across > 160 || layout.down > 160) return false;
  const auto pixels = 2 * (layout.across + layout.down);
  const auto bits = 24 * pixels;
  if (layout.bottomLeft >= pixels || (length != bits && length != bits + 1)) return false;
  if (length > bits && (symbols[bits].duration0 || symbols[bits].duration1)) return false;
  for (size_t i = 0; i < bits; ++i) {
    const auto& bit = symbols[i];
    const unsigned high = bit.duration0, low = bit.duration1;
    if (!bit.level0 || bit.level1 || high < 2 || high == 5 || high > 10) return false;
    if (i + 1 == bits && (!low || low >= 80)) continue;
    if (!low || high + low < 10 || high + low > 16) return false;
  }
  packet[0] = 2;
  packet[1] = 1;
  for (size_t i = 0; i < count; ++i) {
    const auto* pixel = symbols + 24 * sourceIndex(i, layout);
    constexpr uint8_t grb[] = {1, 0, 2};
    for (size_t c = 0; c < 3; ++c) {
      uint8_t value = 0;
      for (size_t b = 0; b < 8; ++b)
        value = uint8_t((value << 1) | (pixel[8 * grb[c] + b].duration0 >= 6));
      packet[2 + 3 * i + c] = value;
    }
  }
  return true;
}
} // namespace edge
