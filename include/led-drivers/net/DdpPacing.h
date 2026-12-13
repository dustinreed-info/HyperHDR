#pragma once

#include <cstdint>

namespace DdpPacing
{
	// Leave normal refreshes untouched as soon as the kernel queue drains.
	// The age limit is measured from an actual successful submission.
	inline bool defer(int queuedBytes, uint32_t ageMs, int intervalMs)
	{
		return queuedBytes > 0 && intervalMs > 0 && intervalMs <= 10 && ageMs < 24;
	}
}
