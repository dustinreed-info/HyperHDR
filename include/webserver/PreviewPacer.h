#pragma once

#include <algorithm>
#include <cstdint>

// Keep a fractional frame deadline instead of rounding 60 Hz to 17 ms.
// Under sustained pressure lower only the preview ceiling. Never catch up
// by emitting a burst of old frames after a stall.
class PreviewPacer
{
public:
	explicit PreviewPacer(int rate) : _limit(rate ? rate : 144), _rate(_limit) {}
	int rate() const { return _rate; }
	bool due(int64_t now) const { return now + 1000 >= _next; }
	void advance(int64_t now)
	{
		const int64_t period = 1000000 / _rate;
		_next = std::max(_next + period, now + period / 2);
		if (_next <= now + period / 2) _next = now + period;
	}
	void feedback(int64_t now, bool pressure)
	{
		if (pressure)
		{
			_lastPressure = now;
			if (++_strikes >= 3)
			{
				_rate = _rate > 60 ? 60 : std::max(15, _rate / 2);
				_strikes = 0;
			}
		}
		else
		{
			if (_strikes) --_strikes;
			if (_rate < _limit && now - _lastPressure >= 5000000)
			{
				_rate = _rate >= 60 ? _limit : std::min(_limit, _rate * 2);
				_lastPressure = now;
			}
		}
	}
private:
	const int _limit;
	int _rate, _strikes = 0;
	int64_t _next = 0, _lastPressure = 0;
};
