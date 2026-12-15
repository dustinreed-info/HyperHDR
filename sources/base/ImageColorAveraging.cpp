/* ImageColorAveraging.cpp
*
*  MIT License
*
*  Copyright (c) 2020-2026 awawa-dev
*
*  Project homesite: https://github.com/awawa-dev/HyperHDR
*
*  Permission is hereby granted, free of charge, to any person obtaining a copy
*  of this software and associated documentation files (the "Software"), to deal
*  in the Software without restriction, including without limitation the rights
*  to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
*  copies of the Software, and to permit persons to whom the Software is
*  furnished to do so, subject to the following conditions:
*
*  The above copyright notice and this permission notice shall be included in all
*  copies or substantial portions of the Software.

*  THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
*  IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
*  FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
*  AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
*  LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
*  OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
*  SOFTWARE.
*/

#include <base/ImageColorAveraging.h>
#include <base/ImageToLedManager.h>
#include <infinite-color-engine/InfiniteProcessing.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <ranges>
#include <iterator>

#define push_back_index(list, index) list.push_back((index) * 3)

using namespace hyperhdr;
using namespace linalg::aliases;

namespace {
	// Work in the original layout for edge identification. Pillarboxing and
	// letterboxing change pixel dimensions but must never flip an LED's edge.
	enum class Side { Interior, Top, Bottom, Left, Right };
	struct Band {
		Side side = Side::Interior;
		float center = 0, start = 0, end = 0;
		float before = 0, after = 0;
		bool lowerCorner = false, upperCorner = false;
		bool horizontal() const { return side == Side::Top || side == Side::Bottom; }
	};

	std::vector<Band> edgeBands(const std::vector<LedString::Led>& leds, unsigned width, unsigned height)
	{
		std::vector<Band> bands(leds.size());
		std::vector<size_t> order;
		order.reserve(leds.size());
		for (size_t i = 0; i < leds.size(); ++i)
		{
			const auto& led = leds[i];
			const double w = led.maxX_frac - led.minX_frac, h = led.maxY_frac - led.minY_frac;
			if (led.disabled || led.group > 0 || w < 1e-6 || h < 1e-6) continue;
			const bool top = led.minY_frac <= .06, bottom = led.maxY_frac >= .94;
			const bool left = led.minX_frac <= .06, right = led.maxX_frac >= .94;
			auto& b = bands[i];
			if (top != bottom && (left == right || h * height >= w * width))
				b.side = top ? Side::Top : Side::Bottom;
			else if (left != right)
				b.side = left ? Side::Left : Side::Right;
			else continue;
			b.start = float(b.horizontal() ? led.minX_frac : led.minY_frac);
			b.end = float(b.horizontal() ? led.maxX_frac : led.maxY_frac);
			b.center = (b.start + b.end) * .5f;
			order.push_back(i);
		}

		// Derive spacing from the geometry, independent of LED wiring order.
		std::sort(order.begin(), order.end(), [&](size_t a, size_t b) {
			return bands[a].side == bands[b].side ? bands[a].center < bands[b].center : bands[a].side < bands[b].side;
		});
		for (size_t n = 1; n < order.size(); ++n)
		{
			auto& a = bands[order[n-1]];
			auto& b = bands[order[n]];
			const float pitch = b.center - a.center;
			if (a.side == b.side && pitch > 1e-5f && a.end > b.start)
				a.after = b.before = pitch;
		}
		std::array<bool, 5> present{};
		for (const auto& b : bands) present[size_t(b.side)] = true;
		for (auto& b : bands)
		{
			b.lowerCorner = present[size_t(b.horizontal() ? Side::Left : Side::Top)];
			b.upperCorner = present[size_t(b.horizontal() ? Side::Right : Side::Bottom)];
		}
		return bands;
	}

	float transition(float t)
	{
		t = std::clamp(t, 0.f, 1.f);
		return t * t * (3.f - 2.f * t);
	}

	// Taper along the edge over one local LED spacing. Fade samples near
	// a corner across the diagonal shared with the perpendicular strip.
	float focusWeight(const Band& band, float along, float depth, float extent, float fraction, float gradient)
	{
		const float delta = along - band.center;
		const float pitch = delta < 0 ? band.before : band.after;
		float lateral = 1.f;
		const float radius = (band.end - band.start) * .5f;
		const float halfBlend = std::min(pitch * .5f, radius - pitch * .5f);
		if (halfBlend > 0)
			lateral = transition(.5f + (pitch * .5f - std::abs(delta)) / (2.f * halfBlend));
		const float clearance = std::min(along, 1.f - along) * extent;
		const float corner = !(along < .5f ? band.lowerCorner : band.upperCorner) ? 1.f : transition(.5f + (clearance - depth) / std::max(4.f, .65f * (clearance + depth)));
		return lateral * corner * (1.f - gradient + gradient * std::exp(-2.3f * gradient * fraction * fraction));
	}
}


ImageColorAveraging::ImageColorAveraging(
				const LoggerName& _log,
				const int mappingType,
				const bool sparseProcessing,
				const unsigned width,
				const unsigned height,
				const unsigned horizontalBorder,
				const unsigned verticalBorder,
				const quint8 instanceIndex,
				const std::vector<LedString::Led>& leds,
				const bool subtitleFilter,
				const float edgeGradient,
				const float chromaWeight)
	: ImageColorAveraging(_log, mappingType, sparseProcessing, width, height,
		horizontalBorder, horizontalBorder, verticalBorder, verticalBorder,
		instanceIndex, leds, subtitleFilter, edgeGradient, chromaWeight)
{
}

ImageColorAveraging::ImageColorAveraging(
				const LoggerName& _log,
				const int mappingType,
				const bool sparseProcessing,
				const unsigned width,
				const unsigned height,
				const unsigned topBorder,
				const unsigned bottomBorder,
				const unsigned leftBorder,
				const unsigned rightBorder,
				const quint8 /*instanceIndex*/,
				const std::vector<LedString::Led>& leds,
				const bool subtitleFilter,
				const float edgeGradient,
				const float chromaWeight)
	: _width(width)
	, _height(height)
	, _sparseProcessing(sparseProcessing)
	, _topBorder((topBorder + bottomBorder < height) ? topBorder : 0)
	, _bottomBorder((topBorder + bottomBorder < height) ? bottomBorder : 0)
	, _leftBorder((leftBorder + rightBorder < width) ? leftBorder : 0)
	, _rightBorder((leftBorder + rightBorder < width) ? rightBorder : 0)
	, _subtitleFilter(subtitleFilter)
	, _edgeGradient(std::clamp(edgeGradient, 0.0f, 1.0f))
	, _chromaScale(static_cast<uint32_t>(std::lround(std::clamp(chromaWeight, 0.0f, 1.0f) * 12.0f)))
	, _colorsMap()
	, _weightsMap()
	, _weightSums()
	, _colorGroups()
{
	Q_ASSERT(_width > _leftBorder + _rightBorder);
	Q_ASSERT(_height > _topBorder + _bottomBorder);
	Q_ASSERT(_width < 10000);
	Q_ASSERT(_height < 10000);

	_mappingType = mappingType;

	const auto bands = mappingType == EdgeFocus ? edgeBands(leds, width, height) : std::vector<Band>{};
	_colorsMap.reserve(leds.size());
	_regions.reserve(leds.size());
	_weightsMap.reserve(leds.size());
	_weightSums.reserve(leds.size());
	_bottomEdge.reserve(leds.size());
	for (const LedString::Led& led : leds)
	{
		const double centerX = (led.minX_frac + led.maxX_frac) / 2;
		// Grouped LEDs average the pixels of the whole group, so one LED's position does not describe them.
		const bool bottom = bands.empty() ? led.minY_frac >= 0.8 && led.group <= 0 :
			bands[_bottomEdge.size()].side == Side::Bottom;
		_bottomEdge.push_back(bottom);
		_bottomCenter.push_back(bottom && centerX >= 0.15 && centerX <= 0.85);
	}
	_subtitleHold.assign(leds.size(), 0);
	_subtitleMode.assign(leds.size(), 0);

	const int32_t xOffset = _leftBorder;
	const int32_t actualWidth = _width - _leftBorder - _rightBorder;
	const int32_t yOffset = _topBorder;
	const int32_t actualHeight = _height - _topBorder - _bottomBorder;

	size_t   totalCount = 0;
	size_t   totalCapasity = 0;

	for (int ledIndex = -1; const LedString::Led& led : leds)
	{
		ledIndex++;
		// Keep the contributing bounds before disjoint groups are merged.
		auto& region = _regions.emplace_back(Region{int(width), int(height), -1, -1, 0, led.group});

		if ((led.maxX_frac - led.minX_frac) < 1e-6 || (led.maxY_frac - led.minY_frac) < 1e-6)
		{
			_colorsMap.emplace_back();
			_weightsMap.emplace_back();
			_weightSums.push_back(0);
			continue;
		}

		int32_t minX_idx = xOffset + int32_t(qRound(actualWidth * led.minX_frac));
		int32_t maxX_idx = xOffset + int32_t(qRound(actualWidth * led.maxX_frac));
		int32_t minY_idx = yOffset + int32_t(qRound(actualHeight * led.minY_frac));
		int32_t maxY_idx = yOffset + int32_t(qRound(actualHeight * led.maxY_frac));

		minX_idx = qMin(minX_idx, xOffset + actualWidth - 1);
		if (minX_idx == maxX_idx)
		{
			maxX_idx++;
		}
		minY_idx = qMin(minY_idx, yOffset + actualHeight - 1);
		if (minY_idx == maxY_idx)
		{
			maxY_idx++;
		}

		const int32_t maxYLedCount = qMin(maxY_idx, yOffset + actualHeight);
		const int32_t maxXLedCount = qMin(maxX_idx, xOffset + actualWidth);
		const int32_t realYLedCount = qAbs(maxYLedCount - minY_idx);
		const int32_t realXLedCount = qAbs(maxXLedCount - minX_idx);

		bool   sparseIndexes = sparseProcessing;
		size_t totalSize = static_cast<size_t>(realYLedCount) * realXLedCount;

		if (!sparseIndexes && totalSize > 1600)
		{
			Warning(_log, "This is large image area for lamp: {:d}. It contains {:d} indexes for captured video frame so reduce it by four. Enabling 'sparse processing' option for you. Consider to enable it permanently in the processing configuration to hide that warning.", ledIndex, totalSize);
			sparseIndexes = true;
		}

		const Band band = bands.empty() ? Band{} : bands[ledIndex];
		const bool focus = band.side != Side::Interior && realXLedCount >= 4 && realYLedCount >= 4;
		const int32_t increment = sparseIndexes && !focus ? 2 : 1;
		const bool useWeights = focus || (_edgeGradient > 0.001f);
		const bool trimCone = (_edgeGradient >= 0.5f && totalSize >= 16);
		// Allow up to 6% edge gap so bezel-weighted cones still activate when overscan margins are configured.
		const bool nearTop = (led.minY_frac <= 0.06);
		const bool nearBottom = (led.maxY_frac >= 0.94);
		const bool nearLeft = (led.minX_frac <= 0.06);
		const bool nearRight = (led.maxX_frac >= 0.94);
		const float aspect = static_cast<float>(std::max<int32_t>(1, actualWidth)) / static_cast<float>(std::max<int32_t>(1, actualHeight));
		const float boxWPhys = static_cast<float>(led.maxX_frac - led.minX_frac) * aspect;
		const float boxHPhys = static_cast<float>(led.maxY_frac - led.minY_frac);
		const bool horizEdge = (nearTop != nearBottom) && (!(nearLeft != nearRight) || boxHPhys >= boxWPhys);
		const bool vertEdge = (nearLeft != nearRight) && !horizEdge;
		// Scale the along-edge axis by physical box proportions so narrow high-density LED boxes don't over-trim along the bezel.
		const float alongScale = horizEdge
			? std::clamp(0.5f * boxWPhys / std::max(boxHPhys, 1e-4f), 0.35f, 1.0f)
			: (vertEdge ? std::clamp(0.5f * boxHPhys / std::max(boxWPhys, 1e-4f), 0.35f, 1.0f) : 1.0f);
		const float spanX = static_cast<float>(std::max<int32_t>(1, maxXLedCount - 1 - minX_idx));
		const float spanY = static_cast<float>(std::max<int32_t>(1, maxYLedCount - 1 - minY_idx));

		std::vector<uint32_t> ledColor;
		std::vector<uint8_t> ledWeights;
		uint64_t weightSum = 0;
		if (!led.disabled)
		{
			const size_t estSize = (sparseIndexes)
				? ((static_cast<unsigned long long>(realYLedCount / 2)) + (realYLedCount % 2)) * ((realXLedCount / 2) + (realXLedCount % 2))
				: totalSize;
			ledColor.reserve(estSize);
			if (useWeights)
				ledWeights.reserve(estSize);

			for (int32_t y = minY_idx; y < maxYLedCount; y += increment)
			{
				const float v = std::clamp(static_cast<float>(y - minY_idx) / spanY, 0.0f, 1.0f);
				for (int32_t x = minX_idx; x < maxXLedCount; x += increment)
				{
					if (focus)
					{
						const bool horizontal = band.horizontal();
						const int depth = band.side == Side::Top ? y - minY_idx :
							band.side == Side::Bottom ? maxYLedCount - 1 - y :
							band.side == Side::Left ? x - minX_idx : maxXLedCount - 1 - x;
						// Keep both bezel rows at full resolution. Inside, a fixed
						// permutation samples every row and column of each 4x4 tile.
						const int axis = horizontal ? x - xOffset : y - yOffset;
						constexpr int phase[] = {1, 3, 0, 2};
						if (sparseIndexes && depth >= 2 && (axis & 3) != phase[depth & 3]) continue;
						const float extent = float(horizontal ? actualWidth : actualHeight);
						const float along = (axis + .5f) / extent;
						const float fraction = depth / (horizontal ? spanY : spanX);
						const float gain = focusWeight(band, along, depth + .5f, extent, fraction, _edgeGradient);
						const float scale = sparseIndexes && depth < 2 ? 4.f : 16.f;
						const int w = int(std::lround(scale * gain));
						if (w == 0) continue;
						ledWeights.push_back(uint8_t(w));
						weightSum += w;
					}
					else if (useWeights)
					{
						const float u = std::clamp(static_cast<float>(x - minX_idx) / spanX, 0.0f, 1.0f);
						float rd = 0.0f;
						float ra = 0.0f;
						if (horizEdge)
						{
							rd = nearTop ? v : (1.0f - v);
							if (nearLeft && !nearRight)
								ra = std::max(0.0f, (u - 0.25f) / 0.75f);
							else if (nearRight && !nearLeft)
								ra = std::max(0.0f, (0.75f - u) / 0.75f);
							else
								ra = std::fabs(2.0f * u - 1.0f);
						}
						else if (vertEdge)
						{
							rd = nearLeft ? u : (1.0f - u);
							if (nearTop && !nearBottom)
								ra = std::max(0.0f, (v - 0.25f) / 0.75f);
							else if (nearBottom && !nearTop)
								ra = std::max(0.0f, (0.75f - v) / 0.75f);
							else
								ra = std::fabs(2.0f * v - 1.0f);
						}
						else
						{
							rd = 2.0f * u - 1.0f;
							ra = 2.0f * v - 1.0f;
						}

						const float raScaled = ra * alongScale;
						const float r2 = rd * rd + raScaled * raScaled;
						if (trimCone && r2 > 1.10f)
							continue;

						const float gauss = std::exp(-2.3f * _edgeGradient * r2);
						const float wNorm = (1.0f - _edgeGradient) + _edgeGradient * gauss;
						const uint8_t w = static_cast<uint8_t>(std::clamp<int>(static_cast<int>(std::lround(1.0f + 15.0f * wNorm)), 1, 16));
						ledWeights.push_back(w);
						weightSum += w;
					}
					push_back_index(ledColor, y * width + x);
					region.left = std::min(region.left, int(x));
					region.top = std::min(region.top, int(y));
					region.right = std::max(region.right, int(x));
					region.bottom = y;
				}
			}
		}
		// Tiny projected zones can fall between quantized weights.
		if (focus && ledColor.empty() && !led.disabled)
		{
			const int x = (minX_idx + maxXLedCount - 1) / 2, y = (minY_idx + maxYLedCount - 1) / 2;
			push_back_index(ledColor, y * width + x);
			ledWeights.push_back(1);
			weightSum = 1;
			region.left = region.right = x;
			region.top = region.bottom = y;
		}
		totalCount += ledColor.size();
		region.count = int(ledColor.size());
		totalCapasity += ledColor.capacity();
		_colorsMap.push_back(std::move(ledColor));
		_weightsMap.push_back(std::move(ledWeights));
		_weightSums.push_back(weightSum);

		if (led.group > 0)
		{
			if (_colorGroups.contains(led.group))
			{
				int master = _colorGroups[led.group].front();
				auto& dest_vec = _colorsMap[master];
				auto& source_vec = _colorsMap.back();

				dest_vec.insert(
					dest_vec.end(),
					std::make_move_iterator(source_vec.begin()),
					std::make_move_iterator(source_vec.end())
				);

				source_vec.clear();

				if (!_weightsMap.back().empty())
				{
					auto& dest_w = _weightsMap[master];
					auto& source_w = _weightsMap.back();
					dest_w.insert(dest_w.end(), source_w.begin(), source_w.end());
					source_w.clear();
					_weightSums[master] += _weightSums.back();
					_weightSums.back() = 0;
				}
			}
			_colorGroups[led.group].push_back(ledIndex);
		}
	}
	Info(_log, "Total index number is: {:d} (memory: {:d}). User sparse processing is: {:s}, image size: {:d} x {:d}, area number: {:d}",
		totalCount, totalCapasity, (sparseProcessing) ? "enabled" : "disabled", width, height, leds.size());
}

// A crop, layout or processing change constructs a new mapper. Serialize these
// immutable bounds only for a preview client, on the instance thread.
QJsonObject ImageColorAveraging::samplingMap() const
{
	if (!_samplingMap.isEmpty()) return _samplingMap;
	QJsonArray boxes;
	if (_mappingType == 1)
	{
		// Unicolor traverses the whole image independently of detected borders.
		const int step = _sparseProcessing ? 2 : 1;
		const int lastX = (int(_width) - 1) / step * step;
		const int lastY = (int(_height) - 1) / step * step;
		boxes.append(QJsonArray{0, 0, lastX + 1, lastY + 1, (lastX / step + 1) * (lastY / step + 1), 0});
	}
	else
	{
		for (size_t i = 0; i < _regions.size(); ++i)
		{
			const auto& box = _regions[i];
			if (box.count == 0)
			{
				boxes.append(QJsonValue::Null);
				continue;
			}
			const int w = box.right - box.left + 1, h = box.bottom - box.top + 1;
			QJsonArray entry{box.left, box.top, w, h, box.count, box.group};
			if (_mappingType == EdgeFocus && box.group <= 0 && !_weightsMap[i].empty())
			{
				// Cache a compact spatial weight map, before any content-dependent
				// chroma and subtitle adjustments. Omit merged groups.
				std::array<uint32_t,16> cells{};
				for (size_t k = 0; k < _colorsMap[i].size(); ++k)
				{
					const int index = int(_colorsMap[i][k] / 3);
					const int x = index % int(_width) - box.left, y = index / int(_width) - box.top;
					cells[(4*y/h)*4 + 4*x/w] += _weightsMap[i][k];
				}
				const auto peak = *std::max_element(cells.begin(), cells.end());
				QString grid;
				grid.reserve(16);
				for (const auto cell : cells)
					grid += QLatin1Char("0123456789abcdef"[(cell * 15ULL + peak/2) / peak]);
				entry.append(grid);
			}
			boxes.append(entry);
		}
	}
	_samplingMap = {{"width", int(_width)}, {"height", int(_height)}, {"boxes", boxes},
		{"unicolor", _mappingType == 1}, {"applied", _mappingType == 1 ? QJsonArray{0, 0, 0, 0} :
			QJsonArray{int(_topBorder), int(_bottomBorder), int(_leftBorder), int(_rightBorder)}}};
	if (_mappingType == EdgeFocus) _samplingMap["edgeFocus"] = true;
	return _samplingMap;
}

unsigned ImageColorAveraging::width() const
{
	return _width;
}

unsigned ImageColorAveraging::height() const
{
	return _height;
}

unsigned ImageColorAveraging::horizontalBorder() const
{
	return std::min(_topBorder, _bottomBorder);
}

unsigned ImageColorAveraging::verticalBorder() const {
	return std::min(_leftBorder, _rightBorder);
}

unsigned ImageColorAveraging::topBorder() const
{
	return _topBorder;
}

unsigned ImageColorAveraging::bottomBorder() const
{
	return _bottomBorder;
}

unsigned ImageColorAveraging::leftBorder() const
{
	return _leftBorder;
}

unsigned ImageColorAveraging::rightBorder() const
{
	return _rightBorder;
}

void ImageColorAveraging::process(std::vector<float3>& ledColors, const Image<ColorRgb>& image)
{
	ledColors.clear();
	ledColors.reserve(_colorsMap.size());

	switch (_mappingType)
	{
		case 1: getUnicolorForLeds(ledColors, image); break;
		default: getMulticolorForLeds(ledColors, image);
	}

	if (!_colorGroups.empty() && _mappingType != 1)
	{
		for (auto& group : _colorGroups)
		{
			const auto& combined = ledColors[group.second.front()];
			for (int g = 1; g < static_cast<int>(group.second.size()); g++)
			{
				ledColors[group.second[g]] = combined;
			}
		}
	}
}

void  ImageColorAveraging::getUnicolorForLeds(std::vector<float3>& ledColors, const Image<ColorRgb>& image) const
{
	ledColors.resize(_colorsMap.size(), calcUnicolorForLeds(image));
}


void ImageColorAveraging::getMulticolorForLeds(std::vector<float3>& ledColors, const Image<ColorRgb>& image) const
{
	for (size_t i = 0; i < _colorsMap.size(); ++i)
	{
		if (_subtitleFilter && _bottomEdge[i])
			ledColors.push_back(calcSubtitleFilteredColor(image, _colorsMap[i], _weightsMap[i], _weightSums[i], _bottomCenter[i], _subtitleHold[i], _subtitleMode[i]));
		else
			ledColors.push_back(calcMulticolorForLeds(image, _colorsMap[i], _weightsMap[i], _weightSums[i]));
	}
}

// Subtitle filter for bottom-edge LEDs, so caption text does not light the LEDs.
// Caption text is light and only weakly coloured; capture chroma subsampling tints it with the
// background colour, so "white" is judged by the channel ratio rather than exact neutrality.
// Dark scenes: an area made of dark pixels plus such light pixels (including dimmer ones from words
// fading in) is caption text over the scene; leave the text pixels out of the average.
// Bright scenes (middle of the bottom edge only, where captions are drawn): a minority of pixels
// much brighter than the area's median is caption text; leave it out. Large light areas are kept.
// Once engaged, the filter is held for a few frames so new words or scrolling lines cannot flash.
float3 ImageColorAveraging::calcSubtitleFilteredColor(const Image<ColorRgb>& image, const std::vector<uint32_t>& colors, const std::vector<uint8_t>& weights, uint64_t weightSum, bool center, uint8_t& hold, uint8_t& mode) const
{
	constexpr uint8_t HOLD_FRAMES = 12;
	constexpr uint8_t DARK_TEXT = 1, BRIGHT_TEXT = 2;
	if (colors.empty())
		return float3{ 0, 0, 0 };

	const uint8_t* imgData = image.rawMem();
	const auto luma = [](unsigned r, unsigned g, unsigned b) { return (54 * r + 183 * g + 19 * b) >> 8; };
	const auto weaklyColoured = [](unsigned r, unsigned g, unsigned b) {
		const unsigned hi = std::max({ r, g, b }), lo = std::min({ r, g, b });
		return lo * 10 >= hi * 6 || (r > 150 && g > 150 && b < r / 2); // light grey/white (possibly tinted) or yellow
	};

	const bool weighted = (!weights.empty() && weights.size() == colors.size() && weightSum > 0);
	const uint32_t* cPtr = colors.data();
	const uint8_t* wPtr = weighted ? weights.data() : nullptr;
	const size_t n = colors.size();

	// Fuse full-area linear accumulation with the histogram pass so the common
	// non-subtitle path (hold == 0) avoids a redundant second pixel walk.
	std::array<uint16_t, 256> histogram{};
	size_t dark = 0, darkText = 0;
	linalg::vec<uint_fast64_t, 3> allSumLinear(0, 0, 0);
	uint64_t allWeight = 0;
	for (size_t k = 0; k < n; ++k)
	{
		const uint32_t offset = cPtr[k];
		const unsigned r = imgData[offset], g = imgData[offset + 1], b = imgData[offset + 2];
		const unsigned hi = std::max({ r, g, b });
		const unsigned lo = std::min({ r, g, b });
		const unsigned y = luma(r, g, b);
		histogram[y]++;
		if (y < 26)
			dark++;
		else if (lo * 10 >= hi * 6 || (r > 150 && g > 150 && b < r / 2))
			darkText++;

		const auto lin = InfiniteProcessing::srgbNonlinearToLinear(byte3(r, g, b));
		uint32_t w = wPtr ? static_cast<uint32_t>(wPtr[k]) : 1U;
		if (_chromaScale > 0)
			w *= (256U + _chromaScale * (hi - lo));
		if (w != 1U)
		{
			allSumLinear.x += static_cast<uint32_t>(lin.x) * w;
			allSumLinear.y += static_cast<uint32_t>(lin.y) * w;
			allSumLinear.z += static_cast<uint32_t>(lin.z) * w;
			allWeight += w;
		}
		else
		{
			allSumLinear += lin;
			allWeight++;
		}
	}
	unsigned median = 0;
	for (size_t seen = 0; median < 256; ++median)
		if ((seen += histogram[median]) * 2 >= n) break;
	const unsigned brightText = std::max(150u, median + 60);

	const auto isDarkText = [&](unsigned r, unsigned g, unsigned b) { return luma(r, g, b) >= 26 && weaklyColoured(r, g, b); };
	const auto isBrightText = [&](unsigned r, unsigned g, unsigned b) { return luma(r, g, b) >= brightText && weaklyColoured(r, g, b); };
	// Anti-aliased letter edges: slightly brighter than the area and next to a text pixel.
	const uint32_t rowBytes = image.width() * 3, imageBytes = rowBytes * image.height();
	const auto isTextAt = [&](uint32_t offset) { return isBrightText(imgData[offset], imgData[offset + 1], imgData[offset + 2]); };
	const auto isTextEdge = [&](uint32_t offset, unsigned r, unsigned g, unsigned b) {
		if (luma(r, g, b) < median + 15 || !weaklyColoured(r, g, b))
			return false;
		const uint32_t x = (offset % rowBytes) / 3;
		return (x > 0 && isTextAt(offset - 3)) || (x + 1 < image.width() && isTextAt(offset + 3)) ||
			(offset >= rowBytes && isTextAt(offset - rowBytes)) || (offset + rowBytes < imageBytes && isTextAt(offset + rowBytes));
	};

	const bool mostlyDark = dark * 10 >= n * 3;
	const bool contrast = center && median <= 150;
	size_t brightCount = 0;
	if (contrast)
	{
		// Skip the second pixel pass entirely when the luma histogram proves zero bright-text candidates exist.
		size_t brightCandidates = 0;
		for (unsigned y = brightText; y < 256; ++y)
			brightCandidates += histogram[y];
		if (brightCandidates > 0)
		{
			for (const uint32_t offset : colors)
			{
				const unsigned r = imgData[offset], g = imgData[offset + 1], b = imgData[offset + 2];
				if (isBrightText(r, g, b))
					brightCount++;
			}
		}
	}
	if (darkText > 0 && mostlyDark && (dark + darkText) * 10 >= n * 9)
		{ hold = HOLD_FRAMES; mode = DARK_TEXT; }
	else if (contrast && brightCount > 0 && brightCount * 10 <= n * 4)
		{ hold = HOLD_FRAMES; mode = BRIGHT_TEXT; }
	else if (hold > 0 && (mode == DARK_TEXT ? mostlyDark : contrast))
		hold--;
	else
		hold = 0;
	if (hold == 0)
		return (static_cast<float3>(allSumLinear) / static_cast<float>(allWeight)) / 65535.0f;

	linalg::vec<uint_fast64_t, 3> sumLinear(0, 0, 0);
	uint64_t keptWeight = 0;
	for (size_t k = 0; k < n; ++k)
	{
		const uint32_t offset = cPtr[k];
		const unsigned r = imgData[offset], g = imgData[offset + 1], b = imgData[offset + 2];
		if (mode == DARK_TEXT ? isDarkText(r, g, b) : (isBrightText(r, g, b) || isTextEdge(offset, r, g, b)))
			continue;
		const auto lin = InfiniteProcessing::srgbNonlinearToLinear(byte3(r, g, b));
		uint32_t w = wPtr ? static_cast<uint32_t>(wPtr[k]) : 1U;
		if (_chromaScale > 0)
		{
			const unsigned hi = std::max({ r, g, b });
			const unsigned lo = std::min({ r, g, b });
			w *= (256U + _chromaScale * (hi - lo));
		}
		if (w != 1U)
		{
			// lin <= 65535 and w <= 16*(256+12*255) = 53056, so 32-bit product <= 3.48e9 < UINT32_MAX (fast ARMv7 MUL).
			sumLinear.x += static_cast<uint32_t>(lin.x) * w;
			sumLinear.y += static_cast<uint32_t>(lin.y) * w;
			sumLinear.z += static_cast<uint32_t>(lin.z) * w;
			keptWeight += w;
		}
		else
		{
			sumLinear += lin;
			keptWeight++;
		}
	}
	if (keptWeight == 0)
		return (static_cast<float3>(allSumLinear) / static_cast<float>(allWeight)) / 65535.0f;
	return (static_cast<float3>(sumLinear) / static_cast<float>(keptWeight)) / 65535.0f;
}

float3 ImageColorAveraging::calcMulticolorForLeds(const Image<ColorRgb>& image, const std::vector<uint32_t>& colors, const std::vector<uint8_t>& weights, uint64_t weightSum) const
{
	if (colors.empty())
	{
		return float3{ 0, 0, 0 };
	}

	linalg::vec<uint_fast64_t, 3> sumLinear(0, 0, 0);

	const uint8_t* imgData = image.rawMem();

	const bool weighted = (!weights.empty() && weights.size() == colors.size() && weightSum > 0);
	if (_chromaScale > 0)
	{
		const uint32_t* cPtr = colors.data();
		const uint8_t* wPtr = weighted ? weights.data() : nullptr;
		const size_t n = colors.size();
		uint64_t totalWeight = 0;
		for (size_t k = 0; k < n; ++k)
		{
			const uint32_t colorOffset = cPtr[k];
			const unsigned r = imgData[colorOffset];
			const unsigned g = imgData[colorOffset + 1];
			const unsigned b = imgData[colorOffset + 2];
			const unsigned hi = std::max({ r, g, b });
			const unsigned lo = std::min({ r, g, b });
			const uint32_t baseW = wPtr ? static_cast<uint32_t>(wPtr[k]) : 1U;
			const uint32_t wEff = baseW * (256U + _chromaScale * (hi - lo));
			const auto lin = InfiniteProcessing::srgbNonlinearToLinear(byte3(r, g, b));
			// lin <= 65535 and wEff <= 53056 -> 32x32 product fits in uint32_t, avoiding 64-bit __aeabi_lmul on ARMv7.
			sumLinear.x += static_cast<uint32_t>(lin.x) * wEff;
			sumLinear.y += static_cast<uint32_t>(lin.y) * wEff;
			sumLinear.z += static_cast<uint32_t>(lin.z) * wEff;
			totalWeight += wEff;
		}
		return (static_cast<float3>(sumLinear) / static_cast<float>(totalWeight)) / 65535.0f;
	}

	if (weighted)
	{
		const uint32_t* cPtr = colors.data();
		const uint8_t* wPtr = weights.data();
		const size_t n = colors.size();
		for (size_t k = 0; k < n; ++k)
		{
			const uint32_t colorOffset = cPtr[k];
			const uint32_t w = wPtr[k];
			const auto lin = InfiniteProcessing::srgbNonlinearToLinear(byte3(imgData[colorOffset], imgData[colorOffset + 1], imgData[colorOffset + 2]));
			sumLinear.x += static_cast<uint32_t>(lin.x) * w;
			sumLinear.y += static_cast<uint32_t>(lin.y) * w;
			sumLinear.z += static_cast<uint32_t>(lin.z) * w;
		}
		return (static_cast<float3>(sumLinear) / static_cast<float>(weightSum)) / 65535.0f;
	}

	for (const uint32_t colorOffset : colors)
	{		
		sumLinear += InfiniteProcessing::srgbNonlinearToLinear(byte3(imgData[colorOffset], imgData[colorOffset + 1], imgData[colorOffset + 2]));
	}

	auto averageLinear = (static_cast<float3>(sumLinear) / static_cast<float>(colors.size())) / 65535.0f;

	return averageLinear;
}

float3 ImageColorAveraging::calcUnicolorForLeds(const Image<ColorRgb>& image) const
{
	uint_fast64_t sum = 0;
	linalg::vec<uint_fast64_t, 3> sumLinear(0, 0, 0);

	const uint8_t* imgData = image.rawMem();
	const uint32_t rowSize = image.width() * static_cast<uint32_t>(sizeof(ColorRgb));
	const uint32_t increment = (_sparseProcessing) ? 2 : 1;

	for (uint32_t y = 0; y < image.height(); y += increment)
	{
		for (uint32_t colorOffset = y * rowSize; colorOffset < y * rowSize + rowSize; colorOffset += increment * static_cast<uint32_t>(sizeof(ColorRgb)))
		{
			sumLinear += InfiniteProcessing::srgbNonlinearToLinear(byte3(imgData[colorOffset], imgData[colorOffset + 1], imgData[colorOffset + 2]));
			sum++;
		}
	}

	auto averageLinear = (static_cast<float3>(sumLinear) / static_cast<float>(sum)) / 65535.0f;

	return averageLinear;
}

