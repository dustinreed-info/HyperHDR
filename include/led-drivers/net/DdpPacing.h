#pragma once

#include <cstdint>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <atomic>

namespace DdpPacing
{
	// A busy sample alone is normal. Count one run when every observation
	// stays busy for 50 ms. Missing ticks must not turn idle time into a run.
	// The driver thread owns the history. Other threads read only the count.
	class QueuePressure
	{
	public:
		void record(bool busy, uint32_t now)
		{
			if (!busy || !_active || now - _last > 20)
			{
				_first = now;
				_counted = false;
			}
			_active = busy;
			_last = now;
			if (busy && !_counted && now - _first >= 50)
			{
				_counted = true;
				++_runs;
			}
		}

		uint32_t runs() const { return _runs.load(); }

	private:
		bool _active = false, _counted = false;
		uint32_t _first = 0, _last = 0;
		std::atomic<uint32_t> _runs{0};
	};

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
