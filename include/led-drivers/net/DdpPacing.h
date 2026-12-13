#pragma once

#include <cstdint>
#include <algorithm>
#include <cmath>
#include <cstddef>

namespace DdpPacing
{
	// Leave normal refreshes untouched as soon as the kernel queue drains.
	// The age limit is measured from an actual successful submission.
	inline bool defer(int queuedBytes, uint32_t ageMs, int intervalMs)
	{
		return queuedBytes > 0 && intervalMs > 0 && intervalMs <= 10 && ageMs < 24;
	}

	// Compare against the last successful submission. A local flash, a
	// broad change, or either edge of a blackout deserves the next tick.
	template<class Frame>
	bool priority(const Frame& previous, const Frame& current)
	{
		if (previous.size() != current.size() || current.empty()) return true;
		constexpr float flash = 0.25f, step = 1.f / 16.f;
		const std::size_t broad = (current.size() + 7) / 8;
		std::size_t changed = 0;
		bool wasBlack = true, isBlack = true;
		for (std::size_t i = 0; i < current.size(); ++i)
		{
			float delta = 0.f;
			for (int c = 0; c < 3; ++c)
			{
				const float a = previous[i][c], b = current[i][c];
				wasBlack &= a <= 0.f;
				isBlack &= b <= 0.f;
				delta = std::max(delta, std::abs(b - a));
			}
			if (delta >= flash || (delta >= step && ++changed >= broad)) return true;
		}
		return wasBlack != isBlack;
	}
}
