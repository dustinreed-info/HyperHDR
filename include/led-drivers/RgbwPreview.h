#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <atomic>
#include <algorithm>
#include <mutex>
#include <vector>
#include <linalg.h>
#include <utils/FrameIntervals.h>
#include <base/LedString.h>

// A preview request samples the next successful RGBW64 submission. Never wait
// for a viewer on the LED thread or allocate per frame when the panel is closed.
class RgbwPreview
{
public:
	void offer(const std::vector<uint16_t>& frame, LedString::ColorOrder order,
		const linalg::aliases::float3& white, float intensity, uint32_t now = FrameIntervals::now(), bool balance = false)
	{
		if (!_requested.load(std::memory_order_relaxed)) return;
		std::unique_lock lock(_mutex, std::try_to_lock);
		if (!lock) return;
		_frame = frame;
		_order = order;
		_white = white * intensity;
		// Show the picture color, not the drive that compensates for the LEDs.
		_scale = balance ? linalg::max(white, .05f) : linalg::aliases::float3{1.f};
		_time = now;
		_requested.store(false, std::memory_order_relaxed);
	}

	QJsonObject sample(uint32_t now = FrameIntervals::now())
	{
		std::unique_lock lock(_mutex);
		_requested.store(true, std::memory_order_relaxed);
		if (_frame.empty() || _frame.size() % 4 != 0 || now - _time > 500) return {};
		const auto frame = _frame;
		const auto order = _order;
		const auto white = _white;
		const auto scale = _scale;
		const auto age = now - _time;
		lock.unlock();

		// Undo the wire permutation and reconstruct the estimated combined
		// RGB contribution. The separate W array represents white drive only.
		const auto channels = LedString::colorOrderToString(order);
		const int index[] = { int(channels.indexOf('r')), int(channels.indexOf('g')), int(channels.indexOf('b')) };
		if (channels.size() != 3 || *std::min_element(index, index + 3) < 0) return {};
		QJsonArray rgb, w;
		for (size_t i = 0; i < frame.size(); i += 4)
		{
			const float drive = frame[i + 3] / 257.0f;
			w.append(int(drive + 0.5f));
			for (int c = 0; c < 3; ++c)
				rgb.append(int(std::clamp((frame[i + index[c]] / 257.0f + drive * white[c]) / scale[c], 0.0f, 255.0f) + 0.5f));
		}
		return {{"leds", rgb}, {"white", w}, {"outputAgeMs", int(age)}};
	}

private:
	std::atomic<bool> _requested{false};
	std::mutex _mutex;
	std::vector<uint16_t> _frame;
	LedString::ColorOrder _order = LedString::ColorOrder::ORDER_RGB;
	linalg::aliases::float3 _white{0.0f};
	linalg::aliases::float3 _scale{1.0f};
	uint32_t _time = 0;
};
