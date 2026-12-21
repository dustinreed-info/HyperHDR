#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#ifdef __ARM_NEON
#include <arm_neon.h>
#endif

namespace capture {
constexpr unsigned BLACK_LIMIT = 3;
constexpr unsigned REPEAT = 1, BLACK = 2, INDICATOR_ONLY = 4, FLAT_GRAY = 8;

// The paired onn player can return its sharing indicator on an otherwise
// black surface. Report a possible match without erasing any picture data.
// The measured 640 x 360 bounds are [613,632) x [8,20). Require a compact,
// substantially filled shape there, plus darkness everywhere else.
inline bool onlyIndicator(const uint8_t* rgb, int width, int height) {
  if (width < 256 || width > 768 || width*9 != height*16) return false;
  const auto bright = [](const uint8_t* p, unsigned limit) {
    return p[0] > limit || p[1] > limit || p[2] > limit;
  };
  // The onn also delivered a repeated gray field near code 16 during video.
  // Require the same neutral triplet everywhere outside the badge. Raising
  // BLACK_LIMIT would discard genuine shadow detail in unrelated scenes.
  const auto* center = rgb + 3*((height/2)*width+width/2);
  const unsigned gray = center[0];
  const bool flat = gray>=15 && gray<=17 && center[1]==gray && center[2]==gray;
  if (!flat && bright(center, BLACK_LIMIT)) return false;
  const auto scene = [&](const uint8_t* p) {
    return flat ? p[0]!=gray || p[1]!=gray || p[2]!=gray : bright(p, BLACK_LIMIT);
  };
  const int left = 613*width/640, right = (632*width+639)/640;
  const int top = 8*height/360, bottom = (20*height+359)/360;
  const int area = (right-left)*(bottom-top);
  int lit=0, corners=0;
  for (int y=top; y<bottom; ++y) {
    for (int x=left; x<right; ++x) {
      if (bright(rgb+3*(y*width+x), 32)) {
        ++lit;
        corners |= 1 << ((2*x>=left+right) + 2*(2*y>=top+bottom));
      }
    }
  }
  if (lit*2 < area || corners != 15) return false;
  // Only scan a whole frame for an apparent match. Allow one resampling
  // pixel around the indicator. Keep even a single visible scene pixel.
  for (int y=0; y<height; ++y) {
    const auto* row = rgb+3*y*width;
    const bool within = y>=top-1 && y<=bottom;
    const int end = within ? left-1 : width;
    for (int x=0; x<end; ++x)
      if (scene(row+3*x)) return false;
    if (within)
      for (int x=right+1; x<width; ++x)
        if (scene(row+3*x)) return false;
  }
  return true;
}

// Android may pad rows or pixels. Ignore padding and alpha in equality and darkness tests.
// The previous packed RGB image doubles as the next destination, retained across callbacks.
inline int pack(const uint8_t* src, size_t available, int width, int height, int row, int pixel,
                uint8_t* rgb, size_t capacity, bool havePrevious) {
  if (!src || !rgb || width < 1 || height < 1 || width > 4096 || height > 4096 ||
      pixel < 4 || pixel > 64 || row < width * pixel ||
      uint64_t(row) * (height - 1) + (width - 1) * pixel + 4 > available ||
      size_t(width) * height * 3 > capacity) return -1;
  unsigned difference = !havePrevious;
  const uint8_t* const start = rgb;
  unsigned bright = 0;
#ifdef __ARM_NEON
  uint8x16_t peaks = vdupq_n_u8(0), delta = vdupq_n_u8(0);
#endif
  for (int y = 0; y < height; ++y) {
    const uint8_t* in = src + size_t(y) * row;
    int x = 0;
#ifdef __ARM_NEON
    if (pixel == 4) {
      for (; x + 16 <= width; x += 16, in += 64, rgb += 48) {
        const auto rgba = vld4q_u8(in);
        uint8x16x3_t packed;
        for (int i = 0; i < 3; ++i) {
          peaks = vmaxq_u8(peaks, rgba.val[i]);
          packed.val[i] = rgba.val[i];
        }
        if (!difference) {
          const auto old = vld3q_u8(rgb);
          for (int i = 0; i < 3; ++i)
            delta = vorrq_u8(delta, veorq_u8(old.val[i], packed.val[i]));
        }
        vst3q_u8(rgb, packed);
      }
    }
#endif
    for (; x < width; ++x, rgb += 3) {
      for (int c = 0; c < 3; ++c) {
        bright |= in[c] > BLACK_LIMIT;
        if (!difference) difference |= in[c] ^ rgb[c];
        rgb[c] = in[c];
      }
      if (x + 1 < width) in += pixel;
    }
  }
#ifdef __ARM_NEON
  uint8_t p[16], d[16];
  vst1q_u8(p, peaks);
  vst1q_u8(d, delta);
  for (int i = 0; i < 16; ++i) {
    bright |= p[i] > BLACK_LIMIT;
    difference |= d[i];
  }
#endif
  const unsigned same = difference ? 0 : REPEAT;
  if (!bright) return same | BLACK;
  if (!onlyIndicator(start,width,height)) return same;
  return same | INDICATOR_ONLY | (start[0] > BLACK_LIMIT ? FLAT_GRAY : 0);
}
}
