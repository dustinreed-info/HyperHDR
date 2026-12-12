"""Compile the actual sender method against a synchronous UDP recording model."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
parser = argparse.ArgumentParser()
parser.add_argument("--baseline", action="store_true")
parser.add_argument("--sanitize", action="store_true")
args = parser.parse_args()
source_path = "sources/led-drivers/net/DriverNetWled.cpp"
source = subprocess.check_output(["git", "show", "v22.0.0.0:" + source_path], cwd=root, text=True) if args.baseline else (root / source_path).read_text()
def extract_method(src, sig):
    start = src.index(sig)
    brace = src.index("{", start)
    depth = 1
    end = brace + 1
    while depth:
        depth += (src[end] == "{") - (src[end] == "}")
        end += 1
    return src[start:end]

method = (
    (extract_method(source, "int DriverNetWled::writeRawChannels(") + "\n"
     + extract_method(source, "int DriverNetWled::writeDdpRgb48(") + "\n"
     + extract_method(source, "int DriverNetWled::writeDdpRgbw64(") + "\n")
    if not args.baseline else ""
) + extract_method(source, "int DriverNetWled::writeFiniteColors(")
ice_src = (root / "sources/led-drivers/InfiniteColorEngineRgbw.cpp").read_text()
ice_body = ice_src[ice_src.index("namespace {"):]
ice_header = (root / "include/led-drivers/InfiniteColorEngineRgbw.h").read_text()
ice_class = ice_header[ice_header.index("class InfiniteColorEngineRgbw"):]
_tmpdir = tempfile.TemporaryDirectory(prefix="hyperhdr-wled-packets-")
build = Path(_tmpdir.name)
harness = r'''
#include <array>
#include <vector>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdlib>
#include <iostream>
#include <new>
#include <linalg.h>
#include <image/ColorRgb.h>
#include <utils/FrameIntervals.h>
static bool tracking = false;
static std::size_t allocations = 0;
void* operator new(std::size_t size) {
    if (tracking) ++allocations;
    if (void* p = std::malloc(size ? size : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
struct Datagram { unsigned size = 0; std::array<uint8_t, 1472> data{}; };
namespace LedString {
enum class ColorOrder { ORDER_RGB, ORDER_BGR, ORDER_RBG, ORDER_GRB, ORDER_GBR, ORDER_BRG };
}
''' + ice_class + r'''
using namespace linalg::aliases;
''' + ice_body + r'''
class DriverNetWled {
public:
    unsigned _ledCount = 0, _ledRGBCount = 0, packetCount = 0;
    FrameIntervals _submissions;
    unsigned _sent = 0, _errors = 0;
    bool _useDdp = false;
    uint8_t _ddpSequenceNum = 0;
    int result = 0;
    InfiniteColorEngineRgbw _infiniteColorEngineRgbw;
    float _ice_white_mixer_threshold = 0.20f;
    bool _stabilizeNearBlack = false;
    float _ice_white_led_intensity = 1.8f;
    linalg::aliases::float3 _ice_white_temperatur{ 1.0f, 1.0f, 1.0f };
    LedString::ColorOrder _colorOrder = LedString::ColorOrder::ORDER_RGB;
    std::vector<uint16_t> _rgbw16Buffer;
    std::array<uint8_t, 1472> _udpPacket{};
    std::array<Datagram, 200> packets{};
    void setLedCount(int count) { _ledCount = count; _ledRGBCount = count * sizeof(ColorRgb); }
    int writeBytes(unsigned size, const uint8_t* bytes) {
        if (size > 1472 || packetCount >= packets.size()) std::abort();
        auto& p = packets[packetCount++]; p.size = size;
        std::memcpy(p.data.data(), bytes, size);
        return result;
    }
    int writeRawChannels(const uint8_t* data, std::size_t ledCount, bool isRgbw);
    int writeDdpRgb48(const std::vector<linalg::aliases::float3>& colors);
    int writeDdpRgbw64(const std::vector<uint16_t>& channels);
    int sendEnhanced(const std::vector<linalg::aliases::float3>& colors) {
        _infiniteColorEngineRgbw.renderRgbwFrame16(colors, _ice_white_mixer_threshold, _ice_white_led_intensity, _ice_white_temperatur, _rgbw16Buffer, _colorOrder);
        if (_stabilizeNearBlack) InfiniteColorEngineRgbw::stabilizeNearBlack(_rgbw16Buffer);
        return writeDdpRgbw64(_rgbw16Buffer);
    }
    int writeFiniteColors(const std::vector<ColorRgb>& colors);
};
''' + method + r'''
static unsigned checks = 0;
static void require(bool okay) { ++checks; if (!okay) std::abort(); }
int main() {
    static_assert(sizeof(ColorRgb) == 3);
    FrameIntervals intervals;
    for (uint32_t tick : {0xfffffffeu, 0u, 3u, 19u, 36u, 37u, 88u}) intervals.record(tick);
    require(intervals.tight() == 2 && intervals.over16() == 2 && intervals.gaps() == 1);
    intervals.reset();
    require(intervals.tight() == 0 && intervals.over16() == 0);
    intervals.record(UINT32_MAX - 20);
    intervals.record(29);
    require(intervals.gaps() == 0);
    intervals.record(280);
    intervals.record(340);
    require(intervals.gaps() == 2 && intervals.lastGap() == 60 && intervals.longestGap() == 251);
    intervals.reset();
    intervals.record(777);
    require(intervals.gaps() == 0 && intervals.lastGap() == 0);
    intervals.record(3277);
    intervals.record(3343);
    require(intervals.lastGap() == 66 && intervals.recentPeak(3900).gap == 2500);
    require(intervals.recentPeak(3900).age == 623 && intervals.recentPeak(6500).gap == 0);
    intervals.reset();
    require(intervals.recentPeak(3900).gap == 0);
    DriverNetWled sender;
    for (unsigned count : {1u, 9u, 165u, 166u, 489u, 490u, 491u, 978u, 979u, 2000u, 65535u}) {
        for (unsigned black : {0u, 1u}) {
            std::vector<ColorRgb> colors(count);
            for (unsigned i = 0; i < count; ++i) if (!black)
                colors[i] = ColorRgb(uint8_t(i*7+3), uint8_t(i*11+5), uint8_t(i*13+9));
            sender._useDdp = false; sender.setLedCount(count); sender.packetCount = 0; sender.result = 0;
            int rc = sender.writeFiniteColors(colors);
            require(rc == (count <= 490 ? 0 : int(count*3)));
            require(sender.packetCount == (count <= 490 ? 1 : (count+488)/489));
            unsigned offset = 0;
            for (unsigned p = 0; p < sender.packetCount; ++p) {
                auto& packet = sender.packets[p];
                unsigned header = count <= 490 ? 2 : 4;
                require(packet.data[0] == (count <= 490 ? 2 : 4));
                require(packet.data[1] == 255);
                require((packet.size-header)%3 == 0);
                if (header == 4) require(((unsigned(packet.data[2])<<8)|packet.data[3]) == offset);
                unsigned pixels = (packet.size-header)/3;
                require(pixels <= count-offset);
                require(std::memcmp(packet.data.data()+header, colors.data()+offset, pixels*3) == 0);
                offset += pixels;
            }
            require(offset == count);
        }
    }
#ifndef V22_BASELINE
    // Verify DDP RGB, DDP RGBW, and WLED DRGBW/DNRGBW framing + sequence wraparound
    if constexpr (true) {
        for (bool useDdp : {false, true}) {
            for (bool isRgbw : {false, true}) {
                const unsigned bpl = isRgbw ? 4u : 3u;
                for (unsigned count : {1u, 165u, 360u, 361u, 367u, 368u, 480u, 481u, 1000u}) {
                    std::vector<uint8_t> raw(count * bpl);
                    for (std::size_t i = 0; i < raw.size(); ++i) raw[i] = uint8_t((i * 17 + 5) & 0xFF);
                    sender._useDdp = useDdp; sender._ddpSequenceNum = 14; sender.packetCount = 0; sender.result = 0;
                    sender.writeRawChannels(raw.data(), count, isRgbw);
                    if (useDdp) {
                        const unsigned maxChunkLeds = isRgbw ? 360u : 480u;
                        require(sender.packetCount == (count + maxChunkLeds - 1) / maxChunkLeds);
                        unsigned byteOff = 0;
                        for (unsigned p = 0; p < sender.packetCount; ++p) {
                            auto& pkt = sender.packets[p];
                            bool isLast = (p + 1 == sender.packetCount);
                            require(pkt.data[0] == (isLast ? 0x41 : 0x40));
                            require(pkt.data[1] == 15);
                            require(pkt.data[2] == (isRgbw ? 0x1B : 0x0B));
                            require(pkt.data[3] == 0x01);
                            uint32_t hdrOff = (uint32_t(pkt.data[4])<<24)|(uint32_t(pkt.data[5])<<16)|(uint32_t(pkt.data[6])<<8)|pkt.data[7];
                            uint16_t hdrLen = (uint16_t(pkt.data[8])<<8)|pkt.data[9];
                            require(hdrOff == byteOff && hdrLen == pkt.size - 10);
                            require(std::memcmp(pkt.data.data() + 10, raw.data() + byteOff, hdrLen) == 0);
                            byteOff += hdrLen;
                        }
                        require(byteOff == raw.size());
                        // Sequence wraps 15 -> 1 (never 0)
                        sender.packetCount = 0;
                        sender.writeRawChannels(raw.data(), 1, isRgbw);
                        require(sender.packets[0].data[1] == 1);
                    } else if (isRgbw) {
                        const unsigned header = count <= 367 ? 2u : 4u;
                        require(sender.packetCount == (count + 366) / 367);
                        unsigned ledOff = 0;
                        for (unsigned p = 0; p < sender.packetCount; ++p) {
                            auto& pkt = sender.packets[p];
                            require(pkt.data[0] == (count <= 367 ? 3 : 5));
                            require(pkt.data[1] == 255);
                            if (header == 4) require(((unsigned(pkt.data[2])<<8)|pkt.data[3]) == ledOff);
                            unsigned leds = (pkt.size - header) / 4;
                            require(std::memcmp(pkt.data.data() + header, raw.data() + ledOff * 4, leds * 4) == 0);
                            ledOff += leds;
                        }
                        require(ledOff == count);
                    }
                }
            }
        }
    }
#endif
    sender._useDdp = false;
    std::vector<ColorRgb> sk(166, ColorRgb(0,0,0));
    sender.setLedCount(165); sender.packetCount = 0;
    require(sender.writeFiniteColors(sk) == 0 && sender.packetCount == 0 && sender._ledCount == 166);
    sender.result = -1; sender.packetCount = 0;
    require(sender.writeFiniteColors(sk) == -1);
    sender.result = 0; sender.packetCount = 0;
    require(sender.writeFiniteColors(sk) == 0 && sender.packets[0].size == 500);
#ifndef V22_BASELINE
    std::vector<uint8_t> skRgbw(165 * 4, 0);
    sender._useDdp = true;
    for (unsigned count : {180u,181u,240u,241u,500u}) {
        std::vector<linalg::aliases::float3> frame(count);
        std::vector<uint8_t> raw(count*4);
        sender.result = -1;
        auto sentBefore = sender._sent, errorsBefore = sender._errors;
        sender.packetCount = 0;
        require(sender.writeDdpRgb48(frame) == -1 && sender.packetCount == 1);
        sender.packetCount = 0;
        require(sender.sendEnhanced(frame) == -1 && sender.packetCount == 1);
        sender.packetCount = 0;
        require(sender.writeRawChannels(raw.data(), count, true) == -1 && sender.packetCount == 1);
        require(sender._sent == sentBefore && sender._errors == errorsBefore + 3);
    }
    sender.result = 0;
    std::vector<linalg::aliases::float3> skFloat(165, linalg::aliases::float3{0.002f, 0.5f, 1.0f});
    // Verify DDP 16-bit RGB48 framing (dataType 0x0C), 240-LED chunking, and big-endian rounding
    for (unsigned count : {1u, 165u, 240u, 241u, 500u}) {
        std::vector<linalg::aliases::float3> f(count);
        for (unsigned i = 0; i < count; ++i) {
            f[i] = linalg::aliases::float3{
                float(i % 256) / 255.0f,
                (i == 0) ? (0.5f / 255.0f) : 0.5f,
                1.0f
            };
        }
        sender._useDdp = true; sender._ddpSequenceNum = 14; sender.packetCount = 0; sender.result = 0;
        sender.writeDdpRgb48(f);
        require(sender.packetCount == (count + 239u) / 240u);
        unsigned byteOff = 0;
        for (unsigned p = 0; p < sender.packetCount; ++p) {
            auto& pkt = sender.packets[p];
            bool isLast = (p + 1 == sender.packetCount);
            require(pkt.data[0] == (isLast ? 0x41 : 0x40));
            require(pkt.data[1] == 15);
            require(pkt.data[2] == 0x0C);
            require(pkt.data[3] == 0x01);
            uint32_t hdrOff = (uint32_t(pkt.data[4])<<24)|(uint32_t(pkt.data[5])<<16)|(uint32_t(pkt.data[6])<<8)|pkt.data[7];
            uint16_t hdrLen = (uint16_t(pkt.data[8])<<8)|pkt.data[9];
            require(hdrOff == byteOff && hdrLen == pkt.size - 10 && hdrLen % 6 == 0);
            if (p == 0) {
                uint16_t r0 = (uint16_t(pkt.data[10])<<8)|pkt.data[11];
                uint16_t g0 = (uint16_t(pkt.data[12])<<8)|pkt.data[13];
                uint16_t b0 = (uint16_t(pkt.data[14])<<8)|pkt.data[15];
                require(r0 == 0 && g0 == 129 && b0 == 65535);
            }
            byteOff += hdrLen;
        }
        require(byteOff == count * 6u);
    }
    // Verify DDP 16-bit RGBW64 framing (dataType 0x1C), 180-LED chunking (165 LEDs in 1 UDP packet), and big-endian encoding
    for (unsigned count : {1u, 165u, 180u, 181u, 400u}) {
        std::vector<linalg::aliases::float3> f(count, linalg::aliases::float3{0.8f, 0.8f, 0.8f});
        sender._useDdp = true; sender._ddpSequenceNum = 14; sender.packetCount = 0; sender.result = 0;
        sender.sendEnhanced(f);
        require(sender.packetCount == (count + 179u) / 180u);
        unsigned byteOff = 0;
        for (unsigned p = 0; p < sender.packetCount; ++p) {
            auto& pkt = sender.packets[p];
            bool isLast = (p + 1 == sender.packetCount);
            require(pkt.data[0] == (isLast ? 0x41 : 0x40));
            require(pkt.data[1] == 15);
            require(pkt.data[2] == 0x1C);
            require(pkt.data[3] == 0x01);
            uint32_t hdrOff = (uint32_t(pkt.data[4])<<24)|(uint32_t(pkt.data[5])<<16)|(uint32_t(pkt.data[6])<<8)|pkt.data[7];
            uint16_t hdrLen = (uint16_t(pkt.data[8])<<8)|pkt.data[9];
            require(hdrOff == byteOff && hdrLen == pkt.size - 10 && hdrLen % 8 == 0);
            if (p == 0) {
                uint16_t w0 = (uint16_t(pkt.data[16])<<8)|pkt.data[17];
                require(w0 > 10000);
            }
            byteOff += hdrLen;
        }
        require(byteOff == count * 8u);
    }
    for (bool stabilize : {false, true}) {
        sender._stabilizeNearBlack = stabilize;
        sender.packetCount = 0;
        sender.sendEnhanced({linalg::aliases::float3{128, 129, 0} / 65535.f});
        const auto* data = sender.packets[0].data.data() + 10;
        require((data[0] * 256 + data[1]) == (stabilize ? 0 : 128));
        require((data[2] * 256 + data[3]) == (stabilize ? 257 : 129));
    }
    // Warm up _rgbw16Buffer before zero-allocation steady-state check
    sender.packetCount = 0;
    sender.sendEnhanced(skFloat);
#endif
    allocations = 0; tracking = true;
    for (unsigned i = 0; i < 1000; ++i) {
        sender.packetCount = 0;
        sender._useDdp = false;
        sender.writeFiniteColors(sk);
#ifndef V22_BASELINE
        sender.packetCount = 0;
        sender._useDdp = true;
        sender.writeRawChannels(skRgbw.data(), 165, true);
        sender.packetCount = 0;
        sender.writeDdpRgb48(skFloat);
        sender.packetCount = 0;
        sender.sendEnhanced(skFloat);
#endif
    }
    tracking = false;
    std::cout << "{\"checks\":" << checks << ",\"steady166FrameAllocationsPer1000\":" << allocations << "}\n";
}
'''
cpp = build / "actual-sender-model.cpp"
cpp.write_text(harness)
flags = ["-fsanitize=address,undefined", "-fno-omit-frame-pointer"] if args.sanitize else []
if args.baseline:
    flags.append("-DV22_BASELINE")
command = ["g++", "-std=c++20", "-O2", "-I", str(root / "include"), "-I", str(root / "external" / "linalg"), *flags, str(cpp), "-o", str(build / "probe")]
subprocess.run(command, check=True)
result = json.loads(subprocess.check_output([str(build / "probe")], text=True))
expected = 1000 if args.baseline else 0
assert result["steady166FrameAllocationsPer1000"] == expected, result
result.update({"baseline": args.baseline, "sanitized": args.sanitize, "actualMethodSha256": hashlib.sha256(method.encode()).hexdigest(), "limits": "Host recording/allocator model; not live UDP delivery, TV CPU speedup, or an ESP output test."})
(build / "result.json").write_text(json.dumps(result, indent=2) + "\n")
print(json.dumps(result, indent=2))
