#pragma once

#include <algorithm>
#include <linalg.h>

// Work in final LED drive ratios so the correction stays consistent across
// brightness levels. Preserve the common RGB component for the white mixer.
class WarmColorAdjustment
{
public:
	WarmColorAdjustment(float orange = 0.f, float yellow = 0.f, float amber = 0.f)
		: _orange(std::clamp(orange, 0.f, .5f))
		, _yellow(std::clamp(yellow, 0.f, .5f))
		, _amber(std::clamp(amber, 0.f, .10f))
	{
	}

	void apply(linalg::aliases::float3& color) const
	{
		if (_orange == 0.f && _yellow == 0.f && _amber == 0.f) return;
		const float r = color.x - color.z;
		const float g = color.y - color.z;
		if (r <= 0.f || g <= 0.f) return;

		// Piecewise linear interpolation between red, orange (3:1), yellow
		// (1:1) and yellow-green (1:2). The 50% cap keeps green monotonic.
		const float orange = std::min(g, .5f * std::max(r - g, 0.f));
		const float yellow = std::max(0.f, std::min(g, 2.f * r - g) - orange);
		color.y -= _orange * orange + _yellow * yellow;

		// Use the original chroma ratio. Peak at G/R = 1/2 and taper to zero
		// at 1/3 and 3/4. The falling slope is at most 0.20, below the
		// minimum remaining green slope of 0.25 after the two reductions.
		if (_amber > 0.f)
			color.y += _amber * std::max(0.f, std::min(3.f * g - r, 1.5f * r - 2.f * g));
	}

private:
	float _orange;
	float _yellow;
	float _amber;
};
