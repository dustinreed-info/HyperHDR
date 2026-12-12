#pragma once

#ifndef PCH_ENABLED
	#include <cassert>
	#include <sstream>
	#include <math.h>
	#include <algorithm>
	#include <vector>
	#include <map>
#endif

#include <image/Image.h>
#include <utils/Logger.h>
#include <base/LedString.h>

#include <linalg.h>

namespace hyperhdr
{	
	class ImageColorAveraging
	{
	public:
		static constexpr int EdgeFocus = 2;
		ImageColorAveraging(
			const LoggerName& _log,
			const int mappingType,
			const bool sparseProcessing,
			const unsigned width,
			const unsigned height,
			const unsigned topBorder,
			const unsigned bottomBorder,
			const unsigned leftBorder,
			const unsigned rightBorder,
			const quint8 instanceIndex,
			const std::vector<LedString::Led>& leds,
			const bool subtitleFilter = false,
			const float edgeGradient = 0.0f,
			const float chromaWeight = 0.0f);

		ImageColorAveraging(
			const LoggerName& _log,
			const int mappingType,
			const bool sparseProcessing,
			const unsigned width,
			const unsigned height,
			const unsigned horizontalBorder,
			const unsigned verticalBorder,
			const quint8 instanceIndex,
			const std::vector<LedString::Led>& leds,
			const bool subtitleFilter = false,
			const float edgeGradient = 0.0f,
			const float chromaWeight = 0.0f);

		unsigned width() const;
		unsigned height() const;

		unsigned horizontalBorder() const;
		unsigned verticalBorder() const;
		unsigned topBorder() const;
		unsigned bottomBorder() const;
		unsigned leftBorder() const;
		unsigned rightBorder() const;
		QJsonObject samplingMap() const;

		void process(std::vector<linalg::aliases::float3>& ledColors, const Image<ColorRgb>& image);

	private:
		void getUnicolorForLeds(std::vector<linalg::aliases::float3>& ledColors, const Image<ColorRgb>& image) const;
		void getMulticolorForLeds(std::vector<linalg::aliases::float3>& ledColors, const Image<ColorRgb>& image) const;

		const unsigned _width;
		const unsigned _height;
		const bool	_sparseProcessing;
		const unsigned _topBorder;
		const unsigned _bottomBorder;
		const unsigned _leftBorder;
		const unsigned _rightBorder;
		int _mappingType;
		const bool _subtitleFilter;
		const float _edgeGradient;
		const uint32_t _chromaScale;

		std::vector<std::vector<uint32_t>> _colorsMap;
		struct Region {
			int left, top, right, bottom, count, group;
		};
		std::vector<Region> _regions;
		mutable QJsonObject _samplingMap;
		std::vector<std::vector<uint8_t>> _weightsMap;
		std::vector<uint64_t> _weightSums;
		std::vector<bool> _bottomEdge; // LED samples the bottom edge, where subtitles are drawn
		std::vector<bool> _bottomCenter; // bottom LED in the middle 70% of the width, where captions are drawn
		mutable std::vector<uint8_t> _subtitleHold; // frames the subtitle filter stays engaged per LED
		mutable std::vector<uint8_t> _subtitleMode; // 1: dark-scene text, 2: bright-scene white text
		std::map<int, std::vector<uint32_t>> _colorGroups;

		linalg::aliases::float3 calcMulticolorForLeds(const Image<ColorRgb>& image, const std::vector<uint32_t>& colors, const std::vector<uint8_t>& weights, uint64_t weightSum) const;
		linalg::aliases::float3 calcSubtitleFilteredColor(const Image<ColorRgb>& image, const std::vector<uint32_t>& colors, const std::vector<uint8_t>& weights, uint64_t weightSum, bool center, uint8_t& hold, uint8_t& mode) const;
		linalg::aliases::float3 calcUnicolorForLeds(const Image<ColorRgb>& image) const;
	};
}
