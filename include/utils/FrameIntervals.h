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
		_tight = 0;
		_over16 = 0;
		_lastGap = 0;
		_longestGap = 0;
		for (auto& peak : _peaks) peak = 0;
	}

	void record(uint32_t time = now())
	{
		const uint32_t gap = time - _last.load(std::memory_order_relaxed);
		_last.store(time, std::memory_order_relaxed);
		if (!_started) {
			_started = true;
			return;
		}
		// Match WLED's inclusive 2 ms and 16 ms histogram boundaries.
		if (gap <= 2) ++_tight;
		if (gap > 16) ++_over16;
		if (gap <= 50) return;
		_lastGap = gap;
		if (gap > _longestGap) _longestGap = gap;
		// Publish timestamp and duration together for the diagnostics thread.
		auto& slot = _peaks[(time / 1000) % 4];
		const auto previous = slot.load();
		if (uint32_t(previous >> 32) / 1000 != time / 1000 || gap >= uint32_t(previous))
			slot = (uint64_t(time) << 32) | gap;
		++_gaps;
	}

	struct Peak { uint32_t gap = 0, age = 0; };

	Peak recentPeak(uint32_t time = now()) const
	{
		Peak best;
		for (const auto& slot : _peaks) {
			const auto value = slot.load();
			const uint32_t age = time - uint32_t(value >> 32);
			const uint32_t gap = uint32_t(value);
			if (age < 3000 && (gap > best.gap || (gap == best.gap && age < best.age)))
				best = {gap, age};
		}
		return best;
	}

	uint32_t age() const { const auto last = _last.load(); return now() - last; }
	uint32_t tight() const { return _tight; }
	uint32_t over16() const { return _over16; }
	uint32_t gaps() const { return _gaps; }
	uint32_t lastGap() const { return _lastGap; }
	uint32_t longestGap() const { return _longestGap; }

private:
	bool _started = false;
	std::atomic<uint64_t> _peaks[4]{};
	std::atomic<uint32_t> _last{0}, _gaps{0}, _tight{0}, _over16{0}, _lastGap{0}, _longestGap{0};
};
