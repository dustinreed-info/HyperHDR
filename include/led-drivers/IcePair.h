#pragma once

#include <led-drivers/InfiniteColorEngineRgbw.h>
#include <led-drivers/StandardIce.h>
#include <algorithm>
#include <array>

struct IceTuning
{
	float threshold = 0, intensity = 1.8f;
	linalg::aliases::float3 white{1.f};
	float reserve = 0;
	int shadows = 0;
	bool adaptive = false;
	bool operator==(const IceTuning&) const = default;
};

struct IceSelection
{
	IceTuning standard, enhanced;
	bool useStandard = false;
	bool operator==(const IceSelection&) const = default;
};

// Owned by the output thread. Both engines see the same post-smoothing input.
// Keep state per engine so observing the inactive one cannot affect the wire.
class IcePair
{
public:
	using Frame = std::vector<uint16_t>;
	using Order = LedString::ColorOrder;

	const Frame& render(const std::vector<linalg::aliases::float3>& colors, const IceSelection& settings,
		int interval, Order order, bool compare)
	{
		const bool reorder = order != _order;
		_order = order;
		if (settings.useStandard || compare)
		{
			const auto& s = settings.standard;
			if (!_ranStandard || reorder || s != _previous.standard)
				_standard = StandardIce{};
			_standard.renderRgbwFrame(colors, interval, s.threshold, s.intensity, s.white, _bytes, 0, order);
			_a.resize(colors.size() * 4);
			// Preserve upstream quantization and temporal behavior inside DDP RGBW64.
			for (size_t i = 0; i < _a.size(); ++i) _a[i] = uint16_t(_bytes[i]) * 257;
		}
		if (!settings.useStandard || compare)
		{
			const auto& s = settings.enhanced;
			if (!_ranEnhanced || reorder || s != _previous.enhanced || settings.useStandard != _previous.useStandard)
				resetAdaptive();
			_enhanced.renderRgbwFrame16(colors, s.threshold, s.intensity, s.white, _b, order, s.reserve,
				s.adaptive ? &_history : nullptr, interval);
			if (s.shadows == 1)
				InfiniteColorEngineRgbw::stabilizeNearBlack(_b);
			if (s.shadows == 2)
			{
				if (!_ranEnhanced || reorder || s != _previous.enhanced || _held.size() != _b.size())
					_held.assign(_b.size(), false);
				protectShadows();
			}
		}
		_ranStandard = settings.useStandard || compare;
		_ranEnhanced = !settings.useStandard || compare;
		_previous = settings;
		return settings.useStandard ? _a : _b;
	}

	void resetAdaptive() { _history.clear(); }
	const Frame& standard() const { return _a; }
	const Frame& enhanced() const { return _b; }

private:
	// In the first 8-bit step only, reject small reversals around the
	// midpoint. A true black or bright edge always escapes in one tick.
	void protectShadows()
	{
		for (size_t i = 0; i < _b.size(); i += 4)
		{
			const bool dark = std::max({_b[i], _b[i+1], _b[i+2], _b[i+3]}) < 257;
			for (size_t j = i; j < i+4; ++j)
			{
				_held[j] = _b[j] >= (dark ? (_held[j] ? 103 : 154) : 129);
				if (dark) _b[j] = _held[j] ? 257 : 0;
			}
		}
	}

	StandardIce _standard;
	InfiniteColorEngineRgbw _enhanced;
	IceSelection _previous;
	bool _ranStandard = false, _ranEnhanced = false;
	Order _order = Order::ORDER_RGB;
	std::vector<uint8_t> _bytes, _held;
	std::vector<InfiniteColorEngineRgbw::AdaptivePixel> _history;
	Frame _a, _b;
};
