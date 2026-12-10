"""Host regression tests for InfiniteColorEngineRgbw (SK6812 color accuracy & dithering)."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
parser = argparse.ArgumentParser()
parser.add_argument("--sanitize", action="store_true")
args = parser.parse_args()

ice_src = (root / "sources/led-drivers/InfiniteColorEngineRgbw.cpp").read_text()
# Strip Qt/HyperHDR header includes so we compile the production implementation directly on host.
ice_body = ice_src[ice_src.index("namespace {"):]

harness = r'''
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include <linalg.h>

namespace LedString {
enum class ColorOrder { ORDER_RGB, ORDER_BGR, ORDER_RBG, ORDER_GRB, ORDER_GBR, ORDER_BRG };
}

class InfiniteColorEngineRgbw {
	struct LEDState {
		linalg::aliases::float3 error = linalg::aliases::float3{ 0.0f };
		linalg::aliases::float3 last_input = linalg::aliases::float3{ -1.0f };
		linalg::aliases::byte4 last_sent_bytes = linalg::aliases::byte4{ uint8_t(0) };
		int8_t flow_control = 0;
	};
public:
	void renderRgbwFrame(const std::vector<linalg::aliases::float3>& infiniteColors, const int currentInterval, const float whiteMixerThreshold, const float whiteLedIntensity, const linalg::aliases::float3& whitePointRgb, std::vector<uint8_t>& output, size_t writeIndex, LedString::ColorOrder colorOrder);
	void renderRgbwFrame16(const std::vector<linalg::aliases::float3>& infiniteColors, const float whiteMixerThreshold, const float whiteLedIntensity, const linalg::aliases::float3& whitePointRgb, std::vector<uint16_t>& output, LedString::ColorOrder colorOrder) const;
private:
	template<bool CustomWhiteTemp>
	linalg::aliases::byte4 encodeRgbwFrame(const linalg::aliases::float3& rgbCalibrated, LEDState& state, const float motionThreshold, const float invWhiteMixerMian255, const float whiteMixerThreshold255, const float whiteLedIntensity, const linalg::aliases::float3& whitePointRgb, const linalg::aliases::float3& invWhitePointRgb, LedString::ColorOrder colorOrder);
	std::vector<LEDState> states;
};

using namespace linalg::aliases;
''' + ice_body + r'''

#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while(0)

int main() {
	std::vector<std::pair<std::string, std::function<void()>>> cases;

	cases.push_back({"dark neutral gray at 1.0/255 with whiteLedIntensity=1.8 uses RGB instead of oscillating W=0<->1", [] {
		InfiniteColorEngineRgbw engine;
		std::vector<float3> in = { float3{ 1.0f / 255.0f, 1.0f / 255.0f, 1.0f / 255.0f } };
		std::vector<uint8_t> out(4, 0);
		for (int f = 0; f < 32; ++f) {
			engine.renderRgbwFrame(in, 8, 0.0f, 1.8f, float3{ 1.0f, 1.0f, 1.0f }, out, 0, LedString::ColorOrder::ORDER_RGB);
			CHECK(out[0] == 1 && out[1] == 1 && out[2] == 1 && out[3] == 0);
		}
	}});

	cases.push_back({"W transition threshold stays rock-steady without W=0<->1 oscillation and preserves exact light", [] {
		InfiniteColorEngineRgbw engine;
		// With whiteMixerThreshold=0 and whiteLedIntensity=1.8, W crosses 1 around common=sqrt(1.8*255)=21.42.
		// At 22.0/255: base_w_amount = 22*(22/255)=1.898 -> floor(1.898/1.8) = W=1 steady, residual RGB = 20.2.
		std::vector<float3> in = { float3{ 22.0f / 255.0f, 22.0f / 255.0f, 22.0f / 255.0f } };
		std::vector<uint8_t> out(4, 0);
		double sumR = 0, sumG = 0, sumB = 0, sumW = 0;
		const int frames = 128;
		for (int f = 0; f < frames; ++f) {
			engine.renderRgbwFrame(in, 8, 0.0f, 1.8f, float3{ 1.0f, 1.0f, 1.0f }, out, 0, LedString::ColorOrder::ORDER_RGB);
			CHECK(out[3] == 1); // W stays steady at 1 on every single frame (no error-induced W bounce)
			sumR += out[0]; sumG += out[1]; sumB += out[2]; sumW += out[3];
		}
		const double emitR = (sumR + sumW * 1.8) / frames;
		const double emitG = (sumG + sumW * 1.8) / frames;
		const double emitB = (sumB + sumW * 1.8) / frames;
		CHECK(std::fabs(emitR - 22.0) < 0.08 && std::fabs(emitG - 22.0) < 0.08 && std::fabs(emitB - 22.0) < 0.08);
	}});

	cases.push_back({"custom SK6812 whitePointRgb divides properly without over-subtracting or tint drift", [] {
		InfiniteColorEngineRgbw engine;
		// Slightly cool-blue white die: W emits (0.90, 0.95, 1.00) * 1.8 per unit W
		const float3 wp = { 0.90f, 0.95f, 1.00f };
		const float3 target = { 180.0f / 255.0f, 190.0f / 255.0f, 200.0f / 255.0f };
		std::vector<float3> in = { target };
		std::vector<uint8_t> out(4, 0);
		double sumR = 0, sumG = 0, sumB = 0, sumW = 0;
		const int frames = 64;
		for (int f = 0; f < frames; ++f) {
			engine.renderRgbwFrame(in, 8, 0.0f, 1.8f, wp, out, 0, LedString::ColorOrder::ORDER_RGB);
			CHECK(out[3] == 87); // common=200 -> base_w=200*(200/255)=156.86 -> floor(156.86/1.8)=87 steady
			sumR += out[0]; sumG += out[1]; sumB += out[2]; sumW += out[3];
		}
		// Exact colorimetric match: emitted RGB + wp * W * 1.8 == (180, 190, 200)
		const double emitR = (sumR + sumW * 1.8 * wp.x) / frames;
		const double emitG = (sumG + sumW * 1.8 * wp.y) / frames;
		const double emitB = (sumB + sumW * 1.8 * wp.z) / frames;
		CHECK(std::fabs(emitR - 180.0) < 0.15 && std::fabs(emitG - 190.0) < 0.15 && std::fabs(emitB - 200.0) < 0.15);
	}});

	cases.push_back({"100Hz+ highRefreshDither renders sub-0.5/255 shadows smoothly instead of snapping to black", [] {
		InfiniteColorEngineRgbw engine;
		std::vector<float3> in = { float3{ 0.25f / 255.0f, 0.25f / 255.0f, 0.25f / 255.0f } };
		std::vector<uint8_t> out(4, 0);
		double sumR = 0;
		const int frames = 128;
		for (int f = 0; f < frames; ++f) {
			engine.renderRgbwFrame(in, 8, 0.0f, 1.8f, float3{ 1.0f, 1.0f, 1.0f }, out, 0, LedString::ColorOrder::ORDER_RGB);
			sumR += out[0];
		}
		const double avg = sumR / frames;
		CHECK(avg > 0.18 && avg < 0.32); // Smooth ~25% duty cycle instead of 0
		// Truly dark (< 0.05/255) still snaps cleanly to zero
		in[0] = float3{ 0.02f / 255.0f, 0.02f / 255.0f, 0.02f / 255.0f };
		engine.renderRgbwFrame(in, 8, 0.0f, 1.8f, float3{ 1.0f, 1.0f, 1.0f }, out, 0, LedString::ColorOrder::ORDER_RGB);
		CHECK(out[0] == 0 && out[1] == 0 && out[2] == 0 && out[3] == 0);
	}});

	cases.push_back({"renderRgbwFrame16 outputs exact continuous 16-bit RGBW64 with custom white point and threshold", [] {
		InfiniteColorEngineRgbw engine;
		const float3 wp = { 0.90f, 0.95f, 1.00f };
		std::vector<float3> in = {
			float3{ 0.25f / 255.0f, 0.25f / 255.0f, 0.25f / 255.0f }, // sub-LSB dark gray (below 0.20 threshold -> W=0, smooth 16-bit RGB)
			float3{ 180.0f / 255.0f, 190.0f / 255.0f, 200.0f / 255.0f } // bright neutral (above threshold -> continuous W + residual RGB)
		};
		std::vector<uint16_t> out;
		engine.renderRgbwFrame16(in, 0.20f, 1.8f, wp, out, LedString::ColorOrder::ORDER_RGB);
		CHECK(out.size() == 8);
		// Pixel 0: 0.25/255 -> ~64/65535 on RGB, W=0
		CHECK(out[0] >= 62 && out[0] <= 66 && out[1] == out[0] && out[2] == out[0] && out[3] == 0);
		// Pixel 1: exact colorimetric reconstruction to < 0.01/255 (16-bit precision!)
		const double r = out[4] / 257.0, g = out[5] / 257.0, b = out[6] / 257.0, w = out[7] / 257.0;
		CHECK(w > 60.0);
		CHECK(std::fabs((r + w * 1.8 * wp.x) - 180.0) < 0.02);
		CHECK(std::fabs((g + w * 1.8 * wp.y) - 190.0) < 0.02);
		CHECK(std::fabs((b + w * 1.8 * wp.z) - 200.0) < 0.02);
		// Verify colorOrder permutation (GRB) keeps W in slot 3
		std::vector<uint16_t> outGrb;
		engine.renderRgbwFrame16(in, 0.20f, 1.8f, wp, outGrb, LedString::ColorOrder::ORDER_GRB);
		CHECK(outGrb[4] == out[5] && outGrb[5] == out[4] && outGrb[6] == out[6] && outGrb[7] == out[7]);
	}});

	unsigned failures = 0;
	for (const auto& entry : cases) {
		try {
			entry.second();
			std::cout << "PASS " << entry.first << '\n';
		} catch (const std::exception& e) {
			failures++;
			std::cout << "FAIL " << entry.first << ": " << e.what() << '\n';
		}
	}
	std::cout << (cases.size() - failures) << '/' << cases.size() << " ICE RGBW cases passed\n";
	return failures ? 1 : 0;
}
'''

with tempfile.TemporaryDirectory(prefix="hyperhdr-ice-rgbw-") as tmp:
	cpp = Path(tmp) / "test_ice_rgbw.cpp"
	exe = Path(tmp) / "test_ice_rgbw"
	cpp.write_text(harness)
	flags = ["-fsanitize=address,undefined", "-fno-omit-frame-pointer"] if args.sanitize else []
	subprocess.run(
		["g++", "-std=c++20", "-O2", "-Wall", "-Wextra", "-I", str(root / "external/linalg"), *flags, str(cpp), "-o", str(exe)],
		check=True,
	)
	subprocess.run([str(exe)], check=True)
