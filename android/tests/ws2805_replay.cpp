// Synthetic RGBW64 on a loopback in memory. No ESP32, display or network is involved.
#include <array>
#include <cstring>
#include <fstream>
#include <vector>
#include "wled_pixel_fixture.h"

constexpr unsigned lengths[] = {58, 36, 25, 27};
constexpr unsigned count = 146;
constexpr unsigned header = 10;
constexpr unsigned payload = 8 * count;
constexpr unsigned frameSize = header + payload;
constexpr unsigned tickNs = 25;
using Channels = std::vector<uint16_t>;

// Only the WS2805 case is expected, including the firmware's default order 0.
bool busTypeHasCCT(uint8_t) { std::abort(); }
bool busTypeHasWhite(uint8_t) { std::abort(); }
#define PROGMEM
#include "mapping.inc"

struct DriverNetWled {
  std::array<uint8_t, 1450> _udpPacket{};
  uint8_t _ddpSequenceNum = 0;
  unsigned _sent = 0, _errors = 0;
  struct { void record() {} } _submissions;
  int writeDdpRgbw64(const Channels& frame);
  int writeBytes(unsigned size, const uint8_t* data) {
    assert(data == _udpPacket.data() && size == frameSize);
    return size;
  }
};

// Model the classic ESP32's eight shared blocks. Pulses are symbols, never GPIO writes.
#define IRAM_ATTR
#define ESP_IDF_VERSION_VAL(x,y,z) ((x << 16) | (y << 8) | z)
#define ESP_IDF_VERSION ESP_IDF_VERSION_VAL(5,5,4)
constexpr unsigned WLED_MAX_RMT_CHANNELS = 8, SOC_RMT_CHANNELS_PER_GROUP = 8;
constexpr unsigned wordsPerBlock = 64;
union rmt_item32_t {
  uint32_t val;
  struct { uint16_t duration0:15, level0:1, duration1:15, level1:1; };
};
using rmt_symbol_word_t = rmt_item32_t;
static_assert(sizeof(rmt_item32_t) == 4);
static rmt_item32_t memory[8 * wordsPerBlock]{};
#define RMTMEM_WORD(channel, offset) memory[(channel) * wordsPerBlock + (offset)]
static unsigned RMT = 0;
unsigned rmt_ll_get_tx_thres_interrupt_status(unsigned* status) { return *status; }
void rmt_ll_clear_tx_thres_interrupt(unsigned* status, int ch) { *status &= ~(1u << ch); }
void rmt_ll_tx_stop(unsigned*, int) { std::abort(); }
void rmt_ll_tx_reset_pointer(unsigned*, int) {}
void rmt_ll_tx_start(unsigned*, int) {}
#include "encoding.inc"

// The configured realtime offset is zero, DMX address is 1, gamma is bypassed,
// and the active DDP frame fits one packet. Reject all other decoder branches.
static std::array<std::array<uint16_t, 4>, count> pixels{};
static unsigned writes;
static void setRealtimePixel16(unsigned i, uint16_t r, uint16_t g, uint16_t b, uint16_t w) {
  assert(i < count && i == writes++);
  pixels[i] = {r, g, b, w};
}
static void setRealtimePixel(unsigned, byte, byte, byte, byte) { std::abort(); }
static uint32_t getRealtimePixel(unsigned) { std::abort(); }
struct { void clearRealtimeRgb16() { std::abort(); } } strip;

static void decode(DriverNetWled& tx, const Channels& source) {
  assert(tx.writeDdpRgbw64(source) == frameSize);
  const auto& d = tx._udpPacket;
  assert(d[0] == 0x41 && d[1] == (tx._sent-1)%15+1 && d[2] == 0x1c && d[3] == 1);
  assert(!(d[4] || d[5] || d[6] || d[7]) && (d[8]*256u+d[9]) == payload);
  const unsigned DMXAddress = 1, ddpChannelsPerLed = 4, ddpBytesPerLed = 8;
  const bool ddpIs16Bit = true, ddpIs16BitRgbw = true;
  #include "decode.inc"
  writes = 0;
  apply(0, d.data()+header, payload);
  assert(writes == count);
}

// Run the actual automatic block allocation, tick rounding and high priority
// refill code against fake registers. All threshold interrupts are timely here.
struct Output {
  static inline uint8_t _expectedChannels = 4, _allocatedCount, _currentChannelIndex, _usedBlocks;
  int8_t _channel = -1;
  WLEDpixelBus::LedTiming _timing = WLEDpixelBus::getLedTiming(TYPE_WS2805);
  NeoEsp32RmtHIChannelState state{};
  std::array<uint8_t, 58*5> bytes{};
  size_t length = 0, read = 0;

  bool begin() {
    #include "begin.inc"
    state.rmtBit0 = bit0.val;
    state.rmtBit1 = bit1.val;
    state.resetDuration = _timing.reset_us * 1000 / tickNs;
    state.batchSize = wordsPerBlock * blocksToUse / 2;
    driverState[_channel] = &state;
    return true;
  }

  void start() {
    state.txDataCurrent = state.txDataStart = bytes.data();
    state.txDataEnd = bytes.data() + length * 5;
    read = 0;
    RmtStartWrite(_channel, state);
  }

  // Independently decode each symbol, including the reset marker and the final
  // end-of-frame word. Check that the contents match even after memory wraps.
  bool consume() {
    const size_t batch = state.batchSize;
    unsigned lowTicks = 0;
    for (size_t i = 0; i < batch; ++i, ++read) {
      auto word = RMTMEM_WORD(_channel, read % (2 * batch));
      if (read < 8) {
        assert(!word.level0 && !word.level1);
        lowTicks += word.duration0 + word.duration1;
        if (read == 7) assert(lowTicks * tickNs == 302500);
        continue;
      }
      size_t bit = read - 8;
      if (bit == length * 40) {
        assert(word.val == 0 && state.txDataCurrent == state.txDataEnd);
        return false;
      }
      assert(word.level0 && !word.level1);
      const bool high = bytes[bit/8] & (0x80u >> (bit%8));
      assert(word.val == (high ? state.rmtBit1 : state.rmtBit0));
    }
    RMT |= 1u << _channel;
    return true;
  }
};

// Contrast in raw command units between even and odd groups on the left half.
// Track the smaller of RGB separately to detect neutral RGB as well as dedicated whites.
static std::array<unsigned, 2> contrast(const Output& bottom) {
  int white = 0, neutral = 0;
  for (int i = 0; i < 18; ++i) {
    const auto* px = &bottom.bytes[5*i];
    const int sign = i%2 ? 1 : -1;
    white += sign * (px[3] + px[4]);
    neutral += sign * std::min({px[0], px[1], px[2]});
  }
  return {unsigned(std::abs(white)), unsigned(std::abs(neutral))};
}

// Evaluate a fixed profile at the room's recorded settings. Compare every wire
// byte against an independent continuous approximation, allowing one code for
// fixed-point scaling, rounding and adaptive dither.
static void replay(bool custom, const char* clip = nullptr, bool room = false) {
  Output::_allocatedCount = Output::_currentChannelIndex = Output::_usedBlocks = 0;
  Output outputs[4];
  DriverNetWled tx;
  uint8_t legacy[WLEDpixelBus::MAX_CUSTOM_CHANNELS]{};
  assert(legacyColorOrderToChannelMap(TYPE_WS2805, 0, legacy) == 5);
  const uint8_t trial[] = {2, 1, 3, 5, 6, 0};
  assert(std::equal(legacy, legacy+6, trial));
  WLEDpixelBus::ColorEncoder encoder(custom ? trial : legacy, 5, 0, false);
  assert(encoder.getPixelFormat() == 5);
  for (unsigned j = 0; j < 4; ++j) {
    auto& out = outputs[j];
    out.length = lengths[j];
    if (custom && j == 1) out._timing = WLEDpixelBus::LedTiming(325,975,675,625,300);
    assert(out.begin() && out._channel == int(2*j) && out.state.batchSize == 64);
    if (j == 1) {
      rmt_item32_t z{}, o{};
      z.val = out.state.rmtBit0;
      o.val = out.state.rmtBit1;
      std::printf("Bottom pulses (ns) 0=%u/%u 1=%u/%u, modeled reset 302.5 us\n",
          z.duration0*tickNs, z.duration1*tickNs, o.duration0*tickNs, o.duration1*tickNs);
    }
  }
  realtimeMode = realtimeHasWhite = true;
  Channels source(count*4);
  unsigned blackBottom = 0, whiteLeak = 0;
  unsigned estimated = 0;
  auto frame = [&](int bri, int cct, int bits, int phase) {
    decode(tx, source);
    estimated = 120;
    Bus::_cct = cct;
    unsigned address = 0;
    bool dark = true;
    for (unsigned j = 0; j < 4; ++j) {
      BusDigital bus;
      bus._bri16 = bri << 8;
      bus._ditherBits = bits;
      bus._ditherPhase = phase;
      auto& out = outputs[j];
      for (unsigned i = 0; i < out.length; ++i, ++address) {
        const auto& q = pixels[address];
        bus.encodePixelQ8(i, address, q[0], q[1], q[2], q[3], 0);
        uint8_t* wire = &out.bytes[5*i];
        encoder.encodeCCT(bus.sink.rgb, CctPixel{bus.sink.whites}, wire);
        const auto* p = &source[4*address];
        const double scale = bri / 65535.;
        const double expect[] = {p[1]*scale, p[0]*scale, p[2]*scale,
                                 p[3]*scale*(255-cct)/255., p[3]*scale*cct/255.};
        for (unsigned k = 0; k < 5; ++k) {
          assert(std::abs(wire[k] - expect[k]) <= 1.01);
          if (expect[k] == 0) assert(wire[k] == 0);
          if (j == 1 && wire[k]) dark = false;
        }
        if (!p[3] && (wire[3] || wire[4])) ++whiteLeak;
      }
      bus.count = out.length;
      bus.estimateCurrent();
      estimated += bus._milliAmpsTotal;
      out.start();
    }
    assert(address == count);
    blackBottom += dark;
    bool active[4] = {true, true, true, true};
    do {
      for (unsigned j = 0; j < 4; ++j) if (active[j]) active[j] = outputs[j].consume();
      if (!RMT) break;
      NeoEsp32RmtMethodISR(nullptr);
    } while (true);
  };
  if (clip) {
    std::ifstream file(clip, std::ios::binary);
    assert(file);
    struct Metrics {
      unsigned peak = 0, active = 0, peakAlternating = 0, peakNeutral = 0;
      uint64_t warm = 0, cool = 0;
    } stats[2];
    // Each pair is a single instant. Both engines use the same RMT dither phase.
    const int ticks = room ? 390 : 819;
    for (int t = 0; t < ticks; ++t) for (auto& m : stats) {
      file.read(reinterpret_cast<char*>(source.data()), source.size()*sizeof(uint16_t));
      assert(file);
      frame(room ? 128 : 230, room ? 127 : 105, 3, (t%(room ? 30 : 63))%8);
      m.peak = std::max(m.peak, estimated);
      for (int i = 0; i < 36; ++i) {
        const auto* pixel = &outputs[1].bytes[5*i];
        m.warm += pixel[3];
        m.cool += pixel[4];
        const int whites = pixel[3] + pixel[4];
        if (whites) ++m.active;
      }
      const auto [white, neutral] = contrast(outputs[1]);
      m.peakAlternating = std::max(m.peakAlternating, white);
      m.peakNeutral = std::max(m.peakNeutral, neutral);
    }
    assert(file.peek() == EOF && !whiteLeak && tx._sent == unsigned(2*ticks) && !tx._errors);
    for (auto& m : stats) {
      const char* label = room ? (&m == stats ? "Enhanced baseline" : "Enhanced reserve 0.5, steady")
                               : (&m == stats ? "Standard" : "Enhanced");
      std::printf("%s, %u/%d bottom whites active, WW/CW sums %llu/%llu, left odd/even peak W %.2f and neutral RGB %.2f, peak pre-limit estimate %u mA\n",
                  label, m.active, ticks*36,
                  (unsigned long long)m.warm, (unsigned long long)m.cool, m.peakAlternating/9.,
                  m.peakNeutral/9., m.peak);
    }
    return;
  }
  // Isolate every component on every address, including both sides of each
  // transition between a TV edge and another output. Follow each with black.
  for (unsigned k = 0; k < source.size(); ++k) {
    source[k] = 65535;
    frame(230, 105, 3, k%8);
    source[k] = 0;
    frame(230, 105, 3, (k+1)%8);
  }
  for (int bits : {0,2,3}) for (int phase = 0; phase < 8; ++phase)
  for (int bri : {128,230}) for (int cct : {0,105,127,255}) {
    // White followed by the actual three primary commands and then black.
    for (const auto& color : std::array<std::array<int,4>,5>{{{0,0,0,255}, {70,0,0,0},
                                                             {0,65,0,0}, {0,0,75,0}, {0,0,0,0}}}) {
      std::fill(source.begin(), source.end(), 0);
      for (unsigned i = 58; i < 94; ++i)
        for (unsigned k = 0; k < 4; ++k) source[4*i+k] = color[k]*257;
      frame(bri, cct, bits, phase);
    }
    for (unsigned k = 0; k < source.size(); ++k) source[k] = uint16_t(k*7907u + phase*1831u);
    frame(bri, cct, bits, phase);
  }
  // A deliberately alternating pattern must register in either white path.
  for (bool dedicated : {true, false}) {
    std::fill(source.begin(), source.end(), 0);
    for (unsigned i = 58; i < 76; i += 2) {
      if (dedicated) source[i*4+3] = 65535;
      else std::fill_n(&source[i*4], 3, 65535);
    }
    frame(230, 105, 0, 0);
    const auto [white, neutral] = contrast(outputs[1]);
    assert((dedicated ? white : neutral) == 230*9);
    assert((dedicated ? neutral : white) == 0);
    std::fill(source.begin(), source.end(), 0);
    frame(230, 105, 0, 0);
    assert(contrast(outputs[1]) == (std::array<unsigned,2>{0,0}));
  }
  assert(tx._sent == 2324 && blackBottom == 1218);
  assert(!whiteLeak && !tx._errors);
  std::printf("%u single-packet RGBW64 frames, %u pixel checks, %u dark bottom frames, %u unexpected white pairs\n",
              tx._sent, tx._sent*count, blackBottom, whiteLeak);
}

int main(int argc, char** argv) {
  const bool room = argc == 4 && !std::strcmp(argv[3],"--room");
  assert(argc == 1 || argc == 3 || room);
  replay(false);
  replay(true);
  if (argc == 3 || room) {
    puts("Afterglow SDR");
    replay(true, argv[1], room);
    puts("Afterglow HDR10 code values");
    replay(true, argv[2], room);
  }
}
