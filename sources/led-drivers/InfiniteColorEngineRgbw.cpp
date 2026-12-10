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
}

void InfiniteColorEngineRgbw::renderRgbwFrame(const std::vector<float3>& infiniteColors, const int currentInterval, const float whiteMixerThreshold, const float whiteLedIntensity, const float3& whitePointRgb,
											std::vector<uint8_t>& output, size_t writeIndex, LedString::ColorOrder colorOrder)
{
	const size_t ledCount = infiniteColors.size();

	if (states.size() != ledCount)
	{
		states.assign(ledCount, LEDState{});
	}

	auto wanted = writeIndex + ledCount * sizeof(byte4);
	if (output.size() < wanted)
		output.resize(wanted, 0x00);

	auto colorIt = infiniteColors.cbegin();
	auto stateIt = states.begin();

	const float whiteMixerThreshold255 = whiteMixerThreshold * 255.0f;
	constexpr double motionThreshold = 0.01 / 255.0;

	float actualMotionThreshold = (currentInterval > 0 && currentInterval < 17) ? motionThreshold * (currentInterval / 17.0): motionThreshold;
	if (currentInterval > 0 && currentInterval <= 10)
		actualMotionThreshold = 0.0f; // >=100 Hz: keep slow-gradient temporal dithering active (50-60 Hz cycle is invisible)
	bool customWhite = linalg::minelem(whitePointRgb) < 0.99999f || linalg::maxelem(whitePointRgb) > 1.00001f;
	const float3 safeWhitePoint = linalg::max(whitePointRgb, float3{ denom });
	const float3 invWhitePointRgb = customWhite
		? float3{ 1.0f / safeWhitePoint.x, 1.0f / safeWhitePoint.y, 1.0f / safeWhitePoint.z }
		: float3{ 1.0f, 1.0f, 1.0f };
	float invWhiteMixerMian255 = (255.0f - whiteMixerThreshold255);
	invWhiteMixerMian255 = (invWhiteMixerMian255 > denom) ? 1.0f / invWhiteMixerMian255 : 0.0f;

	for (; colorIt != infiniteColors.cend(); ++colorIt, ++stateIt)
	{
		byte4 led = (customWhite) ? encodeRgbwFrame<true>(*colorIt, *stateIt, actualMotionThreshold, invWhiteMixerMian255, whiteMixerThreshold255, whiteLedIntensity, safeWhitePoint, invWhitePointRgb, colorOrder):
									encodeRgbwFrame<false>(*colorIt, *stateIt, actualMotionThreshold, invWhiteMixerMian255, whiteMixerThreshold255, whiteLedIntensity, safeWhitePoint, invWhitePointRgb, colorOrder);
		std::memcpy(output.data() + writeIndex, &led, sizeof(led));
		writeIndex += sizeof(led);
	}
}

void InfiniteColorEngineRgbw::renderRgbwFrame16(const std::vector<float3>& infiniteColors, const float whiteMixerThreshold, const float whiteLedIntensity, const float3& whitePointRgb,
											std::vector<uint16_t>& output, LedString::ColorOrder colorOrder) const
{
	const size_t ledCount = infiniteColors.size();
	output.resize(ledCount * 4);

	const float whiteMixerThreshold255 = whiteMixerThreshold * 255.0f;
	const bool customWhite = linalg::minelem(whitePointRgb) < 0.99999f || linalg::maxelem(whitePointRgb) > 1.00001f;
	const float3 safeWhitePoint = linalg::max(whitePointRgb, float3{ denom });
	const float3 invWhitePointRgb = customWhite
		? float3{ 1.0f / safeWhitePoint.x, 1.0f / safeWhitePoint.y, 1.0f / safeWhitePoint.z }
		: float3{ 1.0f, 1.0f, 1.0f };
	float invWhiteMixerMian255 = (255.0f - whiteMixerThreshold255);
	invWhiteMixerMian255 = (invWhiteMixerMian255 > denom) ? 1.0f / invWhiteMixerMian255 : 0.0f;

	auto toU16 = [](float v255) -> uint16_t {
		return static_cast<uint16_t>(std::lround(std::clamp(v255 * 257.0f, 0.0f, 65535.0f)));
	};

	uint16_t* dst = output.data();
	for (const float3& rgbCalibrated : infiniteColors)
	{
		if (linalg::maxelem(rgbCalibrated) <= 1e-6f)
		{
			dst[0] = 0; dst[1] = 0; dst[2] = 0; dst[3] = 0;
			dst += 4;
			continue;
		}

		const float3 base255 = linalg::clamp(rgbCalibrated, 0.0f, 1.0f) * 255.0f;
		float w_output = 0.0f;
		float3 residualRgb = base255;

		if (whiteLedIntensity > denom)
		{
			const float common = std::max(0.0f, customWhite ? linalg::minelem(base255 * invWhitePointRgb) : linalg::minelem(base255));
			const float w_factor = (invWhiteMixerMian255 > denom) ? std::clamp((common - whiteMixerThreshold255) * invWhiteMixerMian255, 0.0f, 1.0f) : 1.0f;
			const float base_w_amount = common * w_factor;
			w_output = std::min(255.0f, base_w_amount / whiteLedIntensity);
			if (w_output > 0.0f)
			{
				const float3 rgbSub = customWhite ? (safeWhitePoint * (w_output * whiteLedIntensity)) : float3{ w_output * whiteLedIntensity };
				residualRgb = linalg::max(base255 - rgbSub, float3{ 0.0f });
			}
		}

		const uint16_t r16 = toU16(residualRgb.x);
		const uint16_t g16 = toU16(residualRgb.y);
		const uint16_t b16 = toU16(residualRgb.z);
		const uint16_t w16 = toU16(w_output);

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

template<bool CustomWhiteTemp>
byte4 InfiniteColorEngineRgbw::encodeRgbwFrame(const float3& rgbCalibrated, LEDState& state, const float motionThreshold, const float invWhiteMixerMian255, const float whiteMixerThreshold255, const float whiteLedIntensity, const float3& whitePointRgb, const float3& invWhitePointRgb, LedString::ColorOrder colorOrder)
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

	const float3 base255 = rgbCalibrated * 255.0f;
	float4 target4;
	if (whiteLedIntensity > denom)
	{
		// Compute W from the stable un-dithered base255 so error diffusion never bounces W across integer steps.
		// Divide by whitePointRgb so whitePointRgb * w * intensity never exceeds base255 on any channel,
		// and floor w_output so sub-W luminance stays in RGB without negative clamping or W=0<->1 flicker.
		const float common = std::max(0.0f, (CustomWhiteTemp) ? linalg::minelem(base255 * invWhitePointRgb) : linalg::minelem(base255));
		const float w_factor = (invWhiteMixerMian255 > denom) ? std::clamp((common - whiteMixerThreshold255) * invWhiteMixerMian255, 0.0f, 1.0f) : 1.0f;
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
