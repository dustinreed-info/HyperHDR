#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>

// One producer per stage. Readers can sample without locking the frame path.
// Unsigned milliseconds handle wraparound for intervals below 49 days.
class FrameIntervals
{
public:
	static uint32_t now()
	{
		using namespace std::chrono;
		return uint32_t(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
	}

	void reset()
	{
		_started = false;
		_gaps = 0;
		_lastGap = 0;
		_longestGap = 0;
	}

	void record(uint32_t time = now())
	{
		const uint32_t gap = time - _last.load(std::memory_order_relaxed);
		_last.store(time, std::memory_order_relaxed);
		if (!_started) {
			_started = true;
			return;
		}
		if (gap <= 50) return;
		_lastGap = gap;
		if (gap > _longestGap) _longestGap = gap;
		++_gaps;
	}

	uint32_t age() const { const auto last = _last.load(); return now() - last; }
	uint32_t gaps() const { return _gaps; }
	uint32_t lastGap() const { return _lastGap; }
	uint32_t longestGap() const { return _longestGap; }

private:
	bool _started = false;
	std::atomic<uint32_t> _last{0}, _gaps{0}, _lastGap{0}, _longestGap{0};
};
