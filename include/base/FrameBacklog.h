#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>

// Tells an instance whether a newer picture of the same source already waits in
// its event queue. Skipping the older one keeps a slow instance current. Without
// it the queue grows by one whole picture per frame, and callers that wait for
// this thread, such as the web server, hang behind it.
//
// Connect the queued picture handler first and counter() second. A picture that
// arrives between the two is then counted late, which only delays skipping. The
// other order could leave the count ahead and skip every picture.
class FrameBacklog
{
	using Counters = std::array<std::atomic<uint32_t>, 256>;

public:
	// Runs on the sender's thread and holds no pointer to the instance.
	auto counter() const
	{
		return [posted = _posted](int priority) { (*posted)[uint8_t(priority)].fetch_add(1, std::memory_order_release); };
	}

	// Call once for every delivered picture, on the instance's thread.
	bool superseded(int priority)
	{
		const auto index = uint8_t(priority);
		return int32_t((*_posted)[index].load(std::memory_order_acquire) - ++_handled[index]) > 0;
	}

private:
	std::shared_ptr<Counters> _posted = std::make_shared<Counters>();
	std::array<uint32_t, 256> _handled{};
};
