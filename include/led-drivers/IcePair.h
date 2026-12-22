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
	// Drive RGB in the proportions of the white LED, so mixed and direct whites match.
	bool balance = false;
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
			_standard.renderRgbwFrame(colors, interval, s.threshold, s.intensity, mixerWhite(s), _bytes, 0, order);
			_a.resize(colors.size() * 4);
			// Preserve upstream quantization and temporal behavior inside DDP RGBW64.
			for (size_t i = 0; i < _a.size(); ++i) _a[i] = uint16_t(_bytes[i]) * 257;
			balance(_a, s, order);
		}
		if (!settings.useStandard || compare)
		{
			const auto& s = settings.enhanced;
			if (!_ranEnhanced || reorder || s != _previous.enhanced || settings.useStandard != _previous.useStandard)
				resetAdaptive();
			_enhanced.renderRgbwFrame16(colors, s.threshold, s.intensity, mixerWhite(s), _b, order, s.reserve,
				s.adaptive ? &_history : nullptr, interval);
			balance(_b, s, order);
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
	static linalg::aliases::float3 mixerWhite(const IceTuning& s)
	{
		return s.balance ? linalg::aliases::float3{1.f} : s.white;
	}

	// The mixer has split a neutral amount into W and equal RGB. Scale the RGB
	// part to the measured color of W. Applying the tint before the mixer would
	// make neutral colors look saturated to the RGB reserve.
	static void balance(Frame& frame, const IceTuning& s, Order order)
	{
		if (!s.balance) return;
		const auto white = linalg::clamp(s.white, 0.f, 1.f);
		int r = 0, g = 1, b = 2;
		switch (order)
		{
			case Order::ORDER_BGR: r = 2; b = 0; break;
			case Order::ORDER_RBG: g = 2; b = 1; break;
			case Order::ORDER_GRB: r = 1; g = 0; break;
			case Order::ORDER_GBR: r = 2; g = 0; b = 1; break;
			case Order::ORDER_BRG: r = 1; g = 2; b = 0; break;
			default: break;
		}
		for (size_t i = 0; i + 3 < frame.size(); i += 4)
		{
			frame[i+r] = uint16_t(frame[i+r] * white.x + .5f);
			frame[i+g] = uint16_t(frame[i+g] * white.y + .5f);
			frame[i+b] = uint16_t(frame[i+b] * white.z + .5f);
		}
	}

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
