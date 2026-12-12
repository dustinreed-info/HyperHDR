#pragma once

#include <flatbuffers/parser/FlatBuffersParser.h>
#include <array>
#include <cstdlib>
#include <optional>

namespace FlatBuffersParser
{
	using WarmChart = std::array<std::array<int, 3>, 6>;

	// The Afterglow chart repeats the same six swatches in reverse at the
	// bottom. Only report matched pairs on a red-to-yellow ramp. No pointers
	// into the transient capture survive this call.
	inline std::optional<WarmChart> readWarmChart(const FlatbuffersTransientImage& image)
	{
		const int w = image.width, h = image.height;
		if (image.format != FLATBUFFERS_IMAGE_FORMAT::NV12 || w < 96 || h < 54 || w > 16384 || h > 16384
			|| (w & 1) || (h & 1))
			return {};
		const auto& y = image.firstPlane;
		const auto& uv = image.secondPlane;
		const int stride = y.stride ? y.stride : w;
		if (!y.data || !uv.data || y.stride != uv.stride || stride < w
			|| int64_t(stride) * h > y.size || int64_t(stride) * (h / 2) > uv.size)
			return {};

		auto sample = [&](int x, int row) {
			const int index = (row / 2) * stride + (x & ~1);
			return std::array<int, 3>{y.data[row * stride + x], uv.data[index], uv.data[index + 1]};
		};

		WarmChart chart{};
		for (int i = 0; i < 6; ++i)
		{
			const int x = (2 * i + 1) * w / 12, row = h / 16;
			const auto top = sample(x, row);
			const auto bottom = sample(w - 1 - x, h - 1 - row);
			for (int c = 0; c < 3; ++c)
			{
				if (std::abs(top[c] - bottom[c]) > 5)
					return {};
				chart[i][c] = (top[c] + bottom[c] + 1) / 2;
			}
			if (chart[i][1] > 130 || chart[i][2] < 120 || (i &&
				(chart[i][0] < chart[i-1][0] - 2 || chart[i][1] > chart[i-1][1] + 3 || chart[i][2] > chart[i-1][2] + 3)))
				return {};
		}
		if (chart[5][0] - chart[0][0] < 60 || chart[0][1] - chart[5][1] < 30 || chart[0][2] - chart[5][2] < 45)
			return {};
		return chart;
	}
}
