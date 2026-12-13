/* InfiniteColorEngineRgbw.cpp
*
*  MIT License
*
*  Copyright (c) 2020-2026 awawa-dev
*
*  Project homesite: https://github.com/awawa-dev/HyperHDR
*
*  Permission is hereby granted, free of charge, to any person obtaining a copy
*  of this software and associated documentation files (the "Software"), to deal
*  in the Software without restriction, including without limitation the rights
*  to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
*  copies of the Software, and to permit persons to whom the Software is
*  furnished to do so, subject to the following conditions:
*
*  The above copyright notice and this permission notice shall be included in all
*  copies or substantial portions of the Software.

*  THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
*  IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
*  FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
*  AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
*  LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
*  OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
*  SOFTWARE.
 */

#include <vector>
#include <QByteArray>
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <linalg.h>
#include <limits>
#include <led-drivers/InfiniteColorEngineRgbw.h>
#include <infinite-color-engine/ColorSpace.h>
using namespace linalg::aliases;

namespace {
	constexpr float denom = 0.00001f;

	// A zero calibration coefficient means W contributes nothing to that
	// channel. It must not constrain the mix even when the target there is zero.
	float3 whiteReciprocal(const float3& white)
	{
		auto inverse = [](float c) { return c > 0.0f ? 1.0f / c : 0.0f; };
		return { inverse(white.x), inverse(white.y), inverse(white.z) };
	}

	float availableWhite(const float3& rgb, const float3& inverse)
	{
		constexpr float unconstrained = std::numeric_limits<float>::max();
		return std::min({ inverse.x > 0 ? rgb.x * inverse.x : unconstrained,
			inverse.y > 0 ? rgb.y * inverse.y : unconstrained,
			inverse.z > 0 ? rgb.z * inverse.z : unconstrained });
	}

	// Match the linear mix and its slope throughout the middle 75% of the
	// ramp. Ease W in at the threshold and out towards full white so small
	// brightness changes near either endpoint cause less RGB/W redistribution.
	float softWhiteMix(float t)
	{
		constexpr float knee = 0.125f;
		const float edge = std::min(t, 1.0f - t);
		if (edge >= knee)
			return t;
		const float u = edge / knee;
		const float eased = edge * u * (2.0f - u);
		return t < knee ? eased : 1.0f - eased;
	}
}

void InfiniteColorEngineRgbw::renderRgbwFrame(const std::vector<float3>& infiniteColors, const int currentInterval, const float whiteMixerThreshold, const float whiteLedIntensity, const float3& whitePointRgb,
											std::vector<uint8_t>& output, size_t writeIndex, LedString::ColorOrder colorOrder)
{
	const size_t ledCount = infiniteColors.size();

	const bool highRefresh = currentInterval > 0 && currentInterval <= 10;
	if (states.size() != ledCount || _lastWhitePoint != whitePointRgb || _lastThreshold != whiteMixerThreshold
		|| _lastIntensity != whiteLedIntensity || _lastOrder != colorOrder || _lastHighRefresh != highRefresh)
	{
		states.assign(ledCount, LEDState{});
		_lastWhitePoint = whitePointRgb;
		_lastThreshold = whiteMixerThreshold;
		_lastIntensity = whiteLedIntensity;
		_lastOrder = colorOrder;
		_lastHighRefresh = highRefresh;
	}

	auto wanted = writeIndex + ledCount * sizeof(byte4);
	if (output.size() < wanted)
		output.resize(wanted, 0x00);

	auto colorIt = infiniteColors.cbegin();
	auto stateIt = states.begin();

	const float whiteMixerThreshold255 = std::clamp(whiteMixerThreshold, 0.0f, 1.0f) * 255.0f;
	constexpr double motionThreshold = 0.01 / 255.0;

	float actualMotionThreshold = (currentInterval > 0 && currentInterval < 17) ? motionThreshold * (currentInterval / 17.0): motionThreshold;
	if (highRefresh)
		actualMotionThreshold = 0.0f; // Keep slow-gradient dithering active on the high-refresh byte path.
	const float3 safeWhitePoint = linalg::clamp(whitePointRgb, 0.0f, 1.0f);
	const bool customWhite = safeWhitePoint != float3{ 1.0f };
	const float3 invWhitePointRgb = whiteReciprocal(safeWhitePoint);
	const float invRamp = whiteMixerThreshold255 < 255.0f ? 1.0f / (255.0f - whiteMixerThreshold255) : 0.0f;
	const float intensity = linalg::maxelem(safeWhitePoint) > 0.0f ? whiteLedIntensity : 0.0f;

	for (; colorIt != infiniteColors.cend(); ++colorIt, ++stateIt)
	{
		byte4 led = (customWhite) ? encodeRgbwFrame<true>(*colorIt, *stateIt, actualMotionThreshold, invRamp, whiteMixerThreshold255, intensity, safeWhitePoint, invWhitePointRgb, colorOrder):
									encodeRgbwFrame<false>(*colorIt, *stateIt, actualMotionThreshold, invRamp, whiteMixerThreshold255, intensity, safeWhitePoint, invWhitePointRgb, colorOrder);
		std::memcpy(output.data() + writeIndex, &led, sizeof(led));
		writeIndex += sizeof(led);
	}
}

void InfiniteColorEngineRgbw::renderRgbwFrame16(const std::vector<float3>& infiniteColors, const float whiteMixerThreshold, const float whiteLedIntensity, const float3& whitePointRgb,
											std::vector<uint16_t>& output, LedString::ColorOrder colorOrder, float colorReserve,
											std::vector<AdaptivePixel>* history, int intervalMs) const
{
	const size_t ledCount = infiniteColors.size();
	output.resize(ledCount * 4);

	const float threshold = std::clamp(whiteMixerThreshold, 0.0f, 1.0f);
	const float3 white = linalg::clamp(whitePointRgb, 0.0f, 1.0f);
	const bool enabled = whiteLedIntensity > denom && linalg::maxelem(white) > 0.0f;
	const float invRamp = enabled && threshold < 1.0f ? 1.0f / (1.0f - threshold) : 0.0f;
	const float invIntensity = enabled ? 65535.0f / whiteLedIntensity : 0.0f;
	const float3 inverse = whiteReciprocal(white);
	const bool neutral = white == float3{ 1.0f };

	auto toU16 = [](float v) -> uint16_t {
		return static_cast<uint16_t>(std::clamp(v, 0.0f, 65535.0f) + 0.5f);
	};

	// This filter runs after normal smoothing. Keep per-address history
	// only for an opted-in Enhanced profile.
	if (history && history->size() != ledCount)
		history->assign(ledCount, AdaptivePixel{});
	const float tick = intervalMs > 0 ? float(intervalMs) : 8.f;
	const float gain = tick / (tick + 24.f);
	uint16_t* dst = output.data();
	for (size_t i = 0; i < ledCount; ++i)
	{
		float3 rgb = linalg::clamp(infiniteColors[i], 0.0f, 1.0f);
		auto* state = history ? &(*history)[i] : nullptr;
		const float change = state ? linalg::maxelem(linalg::abs(rgb - state->rgb)) : 1.f;
		if (state && change < 0.5f / 255.f && linalg::maxelem(rgb) < 2.f / 255.f)
		{
			// Attenuate sub-code chatter without lighting a zero channel
			// or rounding a dim stationary field to black.
			for (int c = 0; c < 3; ++c)
				if (rgb[c] > 0.f && state->rgb[c] > 0.f)
					rgb[c] = state->rgb[c] + gain * (rgb[c] - state->rgb[c]);
		}
		float3 residual = rgb * 65535.0f;
		float filteredWhite = 0.f;
		uint16_t w16 = 0;
		if (enabled)
		{
			const float common = neutral ? linalg::minelem(rgb) : availableWhite(rgb, inverse);
			if (common > threshold || threshold == 1.0f)
			{
				// Threshold 1 bypasses the soft mixer. An optional RGB reserve
				// tapers white away from neutral, retaining the balance in RGB.
				float mix = threshold == 1.0f ? 1.0f : softWhiteMix(std::min((common - threshold) * invRamp, 1.0f));
				if (colorReserve > 0.0f && threshold < 1.0f)
				{
					const float peak = linalg::maxelem(rgb);
					const float chroma = (peak - linalg::minelem(rgb)) / std::max(peak, denom);
					mix *= 1.0f - std::min(colorReserve, 1.0f) * chroma * chroma;
				}
				if (state && threshold < 1.f)
				{
					// Keep more tinted highlights on RGB. Neutral highlights
					// retain the calibrated split.
					const float peak = linalg::maxelem(rgb);
					const float tint = peak - linalg::minelem(rgb);
					mix *= 1.f - 0.5f * tint * std::clamp((peak - 0.7f) / 0.3f, 0.f, 1.f);
				}
				// Quantize W first, then subtract exactly what the receiver will
				// see. Never round W beyond the limiting calibrated channel.
				const float limit = std::min(common * invIntensity, 65535.0f);
				float drive = common * invIntensity * mix;
				if (state)
				{
					drive = std::min(drive, limit);
					// Ignore history on cuts. Fade out damping between one
					// and eight codes so large transitions incur no extra tick.
					const float weight = (1.f - gain) * std::clamp((8.f - change * 255.f) / 7.f, 0.f, 1.f);
					drive += weight * (state->white - drive);
					filteredWhite = std::clamp(drive, 0.f, limit);
					drive = filteredWhite;
				}
				w16 = static_cast<uint16_t>(std::min(drive + 0.5f, limit));
				residual -= white * (w16 * whiteLedIntensity);
			}
		}

		if (state)
		{
			state->rgb = rgb;
			state->white = filteredWhite;
		}
		const uint16_t r16 = toU16(residual.x);
		const uint16_t g16 = toU16(residual.y);
		const uint16_t b16 = toU16(residual.z);

		switch (colorOrder)
		{
			case LedString::ColorOrder::ORDER_BGR:
				dst[0] = b16; dst[1] = g16; dst[2] = r16; dst[3] = w16;
				break;
			case LedString::ColorOrder::ORDER_RBG:
				dst[0] = r16; dst[1] = b16; dst[2] = g16; dst[3] = w16;
				break;
			case LedString::ColorOrder::ORDER_GRB:
				dst[0] = g16; dst[1] = r16; dst[2] = b16; dst[3] = w16;
				break;
			case LedString::ColorOrder::ORDER_GBR:
				dst[0] = g16; dst[1] = b16; dst[2] = r16; dst[3] = w16;
				break;
			case LedString::ColorOrder::ORDER_BRG:
				dst[0] = b16; dst[1] = r16; dst[2] = g16; dst[3] = w16;
				break;
			default: [[likely]]
				dst[0] = r16; dst[1] = g16; dst[2] = b16; dst[3] = w16;
				break;
		}
		dst += 4;
	}
}

// An 8-bit strip can only approximate fractions of its first step by flashing
// on and off. Round those pixels as a unit, retaining full 16-bit precision
// even for dim secondary channels whenever any channel reaches one step.
void InfiniteColorEngineRgbw::stabilizeNearBlack(std::vector<uint16_t>& output)
{
	constexpr uint16_t step = 65535 / 255;
	for (size_t i = 0; i + 3 < output.size(); i += 4)
	{
		auto pixel = output.data() + i;
		if (pixel[0] >= step || pixel[1] >= step || pixel[2] >= step || pixel[3] >= step)
			continue;
		for (unsigned channel = 0; channel < 4; ++channel)
			pixel[channel] = pixel[channel] > step / 2 ? step : 0;
	}
}

template<bool CustomWhiteTemp>
byte4 InfiniteColorEngineRgbw::encodeRgbwFrame(const float3& rgbCalibrated, LEDState& state, const float motionThreshold, const float invRamp, const float whiteMixerThreshold255, const float whiteLedIntensity, const float3& whitePointRgb, const float3& invWhitePointRgb, LedString::ColorOrder colorOrder)
{
	auto signFun = [](float x) noexcept {
		return (x > 0) - (x < 0);
	};

	const bool highRefreshDither = (motionThreshold <= 0.0f);
	if (!highRefreshDither && state.last_input == rgbCalibrated) {
		state.error = float3{ 0.0f };
		return state.last_sent_bytes;
	}

	// At >=100 Hz, allow smooth sub-LSB temporal dithering down to 0.05/255 instead of hard-snapping at 0.5/255.
	const float blackFloor = highRefreshDither ? (0.05f / 255.0f) : (0.5f / 255.0f);
	if (linalg::maxelem(rgbCalibrated) < blackFloor) {
		state = LEDState{};
		state.last_input = rgbCalibrated;
		return state.last_sent_bytes;
	}	

	const float3 diff = rgbCalibrated - state.last_input;
	const float3 diffAbs = linalg::abs(diff);
	const int    diffMaxIndex = linalg::argmax(diffAbs);
	const int8_t newFlow = signFun(diff[diffMaxIndex]);	
	bool enableDithering = highRefreshDither || ((std::exchange(state.flow_control, newFlow) == newFlow) && diffAbs[diffMaxIndex] >= motionThreshold);

	const float3 base255 = linalg::clamp(rgbCalibrated, 0.0f, 1.0f) * 255.0f;
	float4 target4;
	if (whiteLedIntensity > denom)
	{
		// Compute W from the stable un-dithered base255 so error diffusion never bounces W across integer steps.
		// Divide by whitePointRgb so whitePointRgb * w * intensity never exceeds base255 on any channel,
		// and floor w_output so sub-W luminance stays in RGB without negative clamping or W=0<->1 flicker.
		const float common = std::max(0.0f, (CustomWhiteTemp) ? availableWhite(base255, invWhitePointRgb) : linalg::minelem(base255));
		const float w_factor = invRamp == 0.0f ? 1.0f : std::clamp((common - whiteMixerThreshold255) * invRamp, 0.0f, 1.0f);
		const float base_w_amount = common * w_factor;
		const float w_output = std::min(255.0f, std::floor(base_w_amount / whiteLedIntensity));
		const float3 rgbSub = (CustomWhiteTemp) ? (whitePointRgb * (w_output * whiteLedIntensity)) : float3{ w_output * whiteLedIntensity };
		const float3 residualRgb = (w_output > 0.0f) ? (base255 - rgbSub) : base255;
		const float3 targetRgb = enableDithering ? (residualRgb + state.error) : residualRgb;
		target4 = float4(targetRgb.x, targetRgb.y, targetRgb.z, w_output);
	}
	else {
		const float3 targetRgb = enableDithering ? (base255 + state.error) : base255;
		target4 = float4(targetRgb.x, targetRgb.y, targetRgb.z, 0.0f);
	}

	const float4 target_rounded = linalg::clamp(linalg::round(target4), 0.0f, 255.0f);

	if (enableDithering){
		const float delta_motion = linalg::length2(diff);
		const float leak = linalg::lerp(0.96f, 0.80f, std::clamp(delta_motion * 50.0f, 0.0f, 1.0f));
		state.error.x = std::clamp((target4.x - target_rounded.x) * leak, -1.5f, 1.5f);
		state.error.y = std::clamp((target4.y - target_rounded.y) * leak, -1.5f, 1.5f);
		state.error.z = std::clamp((target4.z - target_rounded.z) * leak, -1.5f, 1.5f);
	}
	else {
		state.error = float3{ 0.0f };
	}
	
	switch (const auto base = static_cast<byte4>(target_rounded);  colorOrder)
	{
		case LedString::ColorOrder::ORDER_BGR:
			state.last_sent_bytes = { base.z, base.y, base.x, base.w };
			break;
		case LedString::ColorOrder::ORDER_RBG:
			state.last_sent_bytes = { base.x, base.z, base.y, base.w };
			break;
		case LedString::ColorOrder::ORDER_GRB:
			state.last_sent_bytes = { base.y, base.x, base.z, base.w };
			break;
		case LedString::ColorOrder::ORDER_GBR:
			state.last_sent_bytes = { base.y, base.z, base.x, base.w };
			break;
		case LedString::ColorOrder::ORDER_BRG:
			state.last_sent_bytes = { base.z, base.x, base.y, base.w };
			break;
		default: [[likely]]
			state.last_sent_bytes = base;
	};

	state.last_input = rgbCalibrated;

	return state.last_sent_bytes;
}
