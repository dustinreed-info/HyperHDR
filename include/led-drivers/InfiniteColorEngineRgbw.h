#pragma once

#include <vector>
#include <linalg.h>
#include <base/LedString.h>

class InfiniteColorEngineRgbw
{
	struct LEDState {
		linalg::aliases::float3 error = linalg::aliases::float3{ 0.0f };
		linalg::aliases::float3 last_input = linalg::aliases::float3{ -1.0f };
		linalg::aliases::byte4 last_sent_bytes = linalg::aliases::byte4{ uint8_t(0) };
		int8_t flow_control = 0;
	};

public:
	struct AdaptivePixel {
		linalg::aliases::float3 rgb{-1.f};
		float white = 0;
	};
	static void stabilizeNearBlack(std::vector<uint16_t>& output);
	void renderRgbwFrame(const std::vector<linalg::aliases::float3>& infiniteColors, const int currentInterval, const float whiteMixerThreshold, const float whiteLedIntensity, const linalg::aliases::float3& whitePointRgb, std::vector<uint8_t>& output, size_t writeIndex, LedString::ColorOrder colorOrder);
	void renderRgbwFrame16(const std::vector<linalg::aliases::float3>& infiniteColors, const float whiteMixerThreshold, const float whiteLedIntensity, const linalg::aliases::float3& whitePointRgb, std::vector<uint16_t>& output, LedString::ColorOrder colorOrder, float colorReserve = 0.0f,
		std::vector<AdaptivePixel>* history = nullptr, int intervalMs = 8) const;

private:
	template<bool CustomWhiteTemp>
	linalg::aliases::byte4 encodeRgbwFrame(const linalg::aliases::float3& rgbCalibrated, LEDState& state, const float motionThreshold, const float invRamp, const float whiteMixerThreshold255, const float whiteLedIntensity, const linalg::aliases::float3& whitePointRgb, const linalg::aliases::float3& invWhitePointRgb, LedString::ColorOrder colorOrder);

	// The slow path reuses the encoded bytes for an unchanged input.
	linalg::aliases::float3 _lastWhitePoint{ 0.0f };
	float _lastThreshold = -1.0f;
	float _lastIntensity = 0.0f;
	LedString::ColorOrder _lastOrder = LedString::ColorOrder::ORDER_RGB;
	bool _lastHighRefresh = false;
	std::vector<LEDState> states;
};
