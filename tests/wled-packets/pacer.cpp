#include <led-drivers/net/DdpPacing.h>
#include <webserver/PreviewPacer.h>
#include <cassert>
#include <iostream>

int main()
{
	for (int tick : {0, 6, 8, 10, 12, 16})
		for (int pending : {-1, 0, 2304})
			for (unsigned age = 0; age <= 50; ++age)
				assert(DdpPacing::defer(pending, age, tick) == (tick && tick <= 10 && pending > 0 && age < 24));
	assert(!DdpPacing::defer(100, UINT32_MAX, 8));
	for (int limit : {0, 30, 60, 120, 144})
	{
		PreviewPacer clock(limit);
		int delivered = 0;
		for (int64_t now = 0; now < 10000000; now += 3000)
		{
			if (!clock.due(now)) continue;
			clock.advance(now);
			++delivered;
		}
		assert(std::abs(delivered - (limit ? limit : 144) * 10) < 2);
		constexpr int64_t stall = 30000000;
		assert(clock.due(stall));
		clock.advance(stall);
		assert(!clock.due(stall + 2000));
		const int original = clock.rate();
		for (int i = 0; i < 12; ++i) clock.feedback(stall + i, true);
		assert(clock.rate() == 15);
		clock.feedback(stall + 4000000, false);
		assert(clock.rate() == 15);
		for (int i = 1; i <= 4; ++i) clock.feedback(stall + i * 5100000, false);
		assert(clock.rate() == original);
	}
	std::cout << "All preview ceilings, stalls, adaptive limits and recovery passed\n";
}
