// Replay the room layout at 60 input Hz with a simulated LED clock.
// The decoder supplies RGB code values. It cannot model a TV's HDR conversion.
#include <cassert>
#include <cmath>
#include <fstream>
#include <string>
#include <QFile>
#include <base/ImageColorAveraging.h>
#include <infinite-color-engine/InfiniteProcessing.h>
#include <infinite-color-engine/InfiniteExponentialInterpolator.h>
#include <led-drivers/IcePair.h>

// Use production mapping and color processing without the daemon's logging threads.
#undef Info
#undef Warning
#undef Error
#undef Debug
#define Info(...) ((void)0)
#define Warning(...) ((void)0)
#define Error(...) ((void)0)
#define Debug(...) ((void)0)
#include "../../sources/base/ImageColorAveraging.cpp"
#include "../../sources/infinite-color-engine/InfiniteProcessing.cpp"

// Only the non-secret color settings from the recorded living-room profile.
static QJsonObject calibration(double floor) {
  return {
    {"black", QJsonArray{0,0,0}}, {"white", QJsonArray{255,255,255}},
    {"red", QJsonArray{255,0,0}}, {"green", QJsonArray{0,255,0}}, {"blue", QJsonArray{0,0,255}},
    {"cyan", QJsonArray{0,255,255}}, {"magenta", QJsonArray{255,0,255}}, {"yellow", QJsonArray{255,255,0}},
    {"classic_config", true}, {"gamma", 1.5}, {"scaleOutput", 1.0}, {"temperatureSetting", "disabled"},
    {"luminanceGain", 1.0}, {"saturationGain", 1.0}, {"powerLimit", 1.0},
    {"backlightColored", true}, {"backlightThreshold", floor}
  };
}

static void writeFrame(std::ofstream& file, const IcePair::Frame& frame) {
  assert(frame.size() == 146 * 4);
  file.write(reinterpret_cast<const char*>(frame.data()), frame.size()*sizeof(uint16_t));
  assert(file);
}

// Compare the two Enhanced profiles after mapping, on identical smoothed
// input. Preserve the original Standard versus Enhanced replay separately.
struct Comparison {
  uint64_t tinted = 0, before = 0, after = 0, neutral = 0;
  unsigned maxError = 0;
  void add(const IcePair::Frame& original, const IcePair::Frame& tuned) {
    for (size_t i = 0; i < original.size(); i += 4) {
      const int lo = std::min({original[i], original[i+1], original[i+2]});
      const int hi = std::max({original[i], original[i+1], original[i+2]});
      const int w = original[i+3], v = tuned[i+3];
      assert(v <= w);
      if (hi == lo && w > 0) {
        ++neutral;
        assert(v == w);
      }
      if (hi + 1.8*w >= 20*257 && 2*(hi-lo) >= hi + 1.8*w) {
        ++tinted;
        before += w;
        after += v;
      }
      // Check the shared neutral-emitter reconstruction above the first step.
      if (std::max(hi, w) > 257)
        for (int c = 0; c < 3; ++c)
          maxError = std::max(maxError, unsigned(std::ceil(std::abs(
            (int(original[i+c])-tuned[i+c]) + 1.8*(w-v)))));
    }
  }
};

// Replay a near-black oscillation and ensure a genuine cut to black clears it.
static void checkShadows(const IceSelection& baseline, const IceSelection& tuned) {
  int flips[2]{};
  int index = 0;
  for (const auto& cfg : {baseline,tuned}) {
    IcePair engine;
    int prior = 0;
    for (int t=0; t<34; ++t) {
      const int code = t==0 ? 170 : t==33 ? 0 : (t%2 ? 120 : 138);
      const auto& frame = engine.render({float3{code / 65535.f,0,0}},cfg,17,IcePair::Order::ORDER_RGB,false);
      assert(!frame[1] && !frame[2] && !frame[3]);
      if (t==0) assert(frame[0]==257);
      if (t==33) assert(frame[0]==0);
      if (t>0 && t<33) flips[index] += prior != frame[0];
      prior = frame[0];
    }
    ++index;
  }
  assert(flips[0]==32 && flips[1]==0);
  std::cout << "Near-black reversals " << flips[0] << " to " << flips[1] << ", immediate black at cut\n";
}

// Check the full neutral ramp and tinted amber, orange, yellow and pink.
// These are unitless post-smoothing inputs into the production mixer.
static void checkColors(const IceSelection& baseline, const IceSelection& tuned) {
  std::vector<float3> input;
  for (int step=0; step<=255; ++step) input.emplace_back(step/255.f);
  for (const auto& tint : {float3{1.f,.62f,.17f}, float3{1.f,.35f,.13f},
                           float3{1.f,.92f,.21f}, float3{1.f,.38f,.68f}})
    input.push_back(tint);
  IcePair before, after;
  const auto& original = before.render(input,baseline,17,IcePair::Order::ORDER_RGB,false);
  const auto& revised = after.render(input,tuned,17,IcePair::Order::ORDER_RGB,false);
  assert(std::equal(original.begin(),original.begin()+4*256,revised.begin()));
  for (size_t i=4*256; i<original.size(); i+=4) {
    assert(revised[i+3]>0 && revised[i+3]<original[i+3]);
    for (int c=0; c<3; ++c) {
      const double rgb = int(revised[i+c])-original[i+c];
      const double white = 1.8*(int(revised[i+3])-original[i+3]);
      assert(rgb>0 && std::abs(rgb+white)<=1.01);
    }
  }
  std::cout << "256 matched neutral steps and 4 tinted colors passed\n";
}

int main(int argc, char** argv) {
  const bool room = argc == 5 && std::string(argv[4]) == "--room";
  assert(argc == 4 || room);
  const int interval = room ? 17 : 8;
  const float floorLevel = room ? 0.f : .0039f;
  QFile mapFile(argv[1]);
  assert(mapFile.open(QIODevice::ReadOnly));
  const auto layout = LedString::createLedString(QJsonDocument::fromJson(mapFile.readAll()).array(),
                                                LedString::ColorOrder::ORDER_RGB);
  assert(layout.leds().size() == 146);
  std::ifstream rgb(argv[2], std::ios::binary);
  std::ofstream trace(argv[3], std::ios::binary);
  assert(rgb && trace);
  constexpr int width = 640, height = 360;
  Image<ColorRgb> image(width, height);
  hyperhdr::ImageColorAveraging mapper({}, 0, false, width, height, 0, 0, 0, layout.leds());
  IceSelection settings;
  settings.enhanced.shadows = 1;
  IceSelection candidate = settings;
  candidate.enhanced.reserve = .5f;
  candidate.enhanced.shadows = 2;
  Comparison comparison;
  if (room) {
    checkShadows(settings,candidate);
    checkColors(settings,candidate);
  }
  unsigned captures = 0, ticks = 0;
  // Each excerpt starts with independent state. Do not blend across seeks.
  for (int scene = 0; scene < 13; ++scene) {
    IcePair ice, tuned;
    InfiniteProcessing colors;
    colors.updateCurrentConfig(calibration(floorLevel));
    InfiniteExponentialInterpolator smooth(.5f);
    smooth.setTransitionDuration(150);
    smooth.setSceneCutBoost(.5f);
    smooth.setPerceptualSpace(true);
    int input = 0;
    for (int ms = 0; ms < 500; ms += interval) {
      if (input < 30 && input*1000 <= ms*60) {
        rgb.read(reinterpret_cast<char*>(image.rawMem()), width*height*3);
        assert(rgb);
        std::vector<float3> linear;
        mapper.process(linear, image);
        colors.applyyAllProcessingSteps(linear);
        smooth.setTargetColors(std::move(linear), 1000 + (input*1000+30)/60);
        ++input;
        ++captures;
      }
      smooth.updateCurrentColors(1000+ms, floorLevel);
      auto led = smooth.getCurrentColors(floorLevel);
      ice.render(*led, settings, interval, IcePair::Order::ORDER_RGB, !room);
      if (room) {
        tuned.render(*led, candidate, interval, IcePair::Order::ORDER_RGB, false);
        comparison.add(ice.enhanced(),tuned.enhanced());
        writeFrame(trace, ice.enhanced());
        writeFrame(trace, tuned.enhanced());
      } else {
        writeFrame(trace, ice.standard());
        writeFrame(trace, ice.enhanced());
      }
      ++ticks;
    }
    assert(input == 30);
  }
  assert(rgb.peek() == EOF && captures == 390 && ticks == (room ? 390 : 819));
  std::cout << captures << " input samples, " << ticks << " synchronized ICE pairs\n";
  if (room) {
    std::cout << "Tinted samples " << comparison.tinted << ", W sums " << comparison.before
              << " to " << comparison.after << ", neutral W checks " << comparison.neutral
              << ", maximum reconstructed delta above first step " << comparison.maxError << "/65535\n";
    assert(comparison.tinted && comparison.before > comparison.after && comparison.maxError <= 2);
  }
  for (double floor : {.0039, 0.}) {
    InfiniteProcessing colors;
    colors.updateCurrentConfig(calibration(floor));
    std::vector<float3> black(146, float3{0.f});
    colors.applyyAllProcessingSteps(black);
    IcePair ice;
    ice.render(black, settings, 8, IcePair::Order::ORDER_RGB, true);
    std::cout << "Synthetic black at floor " << floor << ", first address Standard / Enhanced RGBW64";
    for (const auto* f : {&ice.standard(), &ice.enhanced()}) {
      std::cout << " [";
      for (int k = 0; k < 4; ++k) std::cout << (k ? "," : "") << (*f)[k];
      std::cout << "]";
      for (size_t i = 0; i < f->size(); ++i)
        assert((*f)[i] == ((floor > 0 && i%4 != 3) ? 257 : 0));
    }
    std::cout << "\n";
  }
}
