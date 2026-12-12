// BlackBorders includes
#include <blackborder/BlackBorderDetector.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

using namespace hyperhdr;

BlackBorderDetector::BlackBorderDetector(double threshold)
	: _blackborderThreshold(calculateThreshold(threshold))
{
}

uint8_t BlackBorderDetector::calculateThreshold(double threshold)
{
	int rgbThreshold = int(std::ceil(threshold * 255));

	if (rgbThreshold < 0)
		rgbThreshold = 0;
	else if (rgbThreshold > 255)
		rgbThreshold = 255;

	uint8_t blackborderThreshold = uint8_t(rgbThreshold);

	return blackborderThreshold;
}

// An inconclusive border scan alone doesn't imply a fade. Check the interior
// too, using a bounded grid only on frames without a measurable edge.
bool BlackBorderDetector::isDarkFrame(const Image<ColorRgb>& image) const
{
	const unsigned width = image.width(), height = image.height();
	if (!width || !height)
		return false;
	constexpr unsigned samples = 12;
	for (unsigned row = 0; row < samples; ++row)
		for (unsigned col = 0; col < samples; ++col)
			if (!isBlack(image((2 * col + 1) * width / (2 * samples), (2 * row + 1) * height / (2 * samples))))
				return false;
	return true;
}

bool BlackBorder::operator== (const BlackBorder& other) const
{
	if (unknown)
	{
		return other.unknown;
	}

	return (other.unknown == false)
		&& (effectiveTop() == other.effectiveTop())
		&& (effectiveBottom() == other.effectiveBottom())
		&& (effectiveLeft() == other.effectiveLeft())
		&& (effectiveRight() == other.effectiveRight());
}

BlackBorder BlackBorderDetector::process(const Image<ColorRgb>& image) const
{
	const int width = image.width();
	const int height = image.height();
	if (width < 3 || height < 3)
		return BlackBorder{ true, -1, -1 };

	const int width33 = width / 3;
	const int height33 = height / 3;
	const int x25 = width / 4;
	const int x50 = width / 2;
	const int x75 = x25 * 3;
	const int y25 = height / 4;
	const int y50 = height / 2;
	const int y75 = y25 * 3;
	const int lastX = width - 1;
	const int lastY = height - 1;

	int leftBorder = -1;
	for (int x = 0; x < width33; ++x)
	{
		if (!isBlack(image(x, y25)) || !isBlack(image(x, y50)) || !isBlack(image(x, y75)))
		{
			leftBorder = x;
			break;
		}
	}

	int rightBorder = -1;
	for (int x = 0; x < width33; ++x)
	{
		if (!isBlack(image(lastX - x, y25)) || !isBlack(image(lastX - x, y50)) || !isBlack(image(lastX - x, y75)))
		{
			rightBorder = x;
			break;
		}
	}

	int topBorder = -1;
	for (int y = 0; y < height33; ++y)
	{
		if (!isBlack(image(x25, y)) || !isBlack(image(x50, y)) || !isBlack(image(x75, y)))
		{
			topBorder = y;
			break;
		}
	}

	int bottomBorder = -1;
	for (int y = 0; y < height33; ++y)
	{
		if (!isBlack(image(x25, lastY - y)) || !isBlack(image(x50, lastY - y)) || !isBlack(image(x75, lastY - y)))
		{
			bottomBorder = y;
			break;
		}
	}

	BlackBorder detectedBorder{};
	detectedBorder.unknown = (leftBorder == -1 || rightBorder == -1 || topBorder == -1 || bottomBorder == -1);
	detectedBorder.topSize = topBorder;
	detectedBorder.bottomSize = bottomBorder;
	detectedBorder.leftSize = leftBorder;
	detectedBorder.rightSize = rightBorder;
	detectedBorder.horizontalSize = detectedBorder.unknown ? -1 : std::min(topBorder, bottomBorder);
	detectedBorder.verticalSize = detectedBorder.unknown ? -1 : std::min(leftBorder, rightBorder);

	return detectedBorder;
}


///
/// classic detection mode (topleft single line mode)
BlackBorder BlackBorderDetector::process_classic(const Image<ColorRgb>& image) const
{
	// only test the topleft third of the image
	int width = image.width() / 3;
	int height = image.height() / 3;
	int maxSize = std::max(width, height);

	int firstNonBlackXPixelIndex = -1;
	int firstNonBlackYPixelIndex = -1;

	// find some pixel of the image
	for (int i = 0; i < maxSize; ++i)
	{
		int x = std::min(i, width);
		int y = std::min(i, height);

		const ColorRgb& color = image(x, y);
		if (!isBlack(color))
		{
			firstNonBlackXPixelIndex = x;
			firstNonBlackYPixelIndex = y;
			break;
		}
	}

	// expand image to the left
	for (; firstNonBlackXPixelIndex > 0; --firstNonBlackXPixelIndex)
	{
		const ColorRgb& color = image(firstNonBlackXPixelIndex - 1, firstNonBlackYPixelIndex);
		if (isBlack(color))
		{
			break;
		}
	}

	// expand image to the top
	for (; firstNonBlackYPixelIndex > 0; --firstNonBlackYPixelIndex)
	{
		const ColorRgb& color = image(firstNonBlackXPixelIndex, firstNonBlackYPixelIndex - 1);
		if (isBlack(color))
		{
			break;
		}
	}

	// Construct result
	BlackBorder detectedBorder{};

	detectedBorder.unknown = firstNonBlackXPixelIndex == -1 || firstNonBlackYPixelIndex == -1;
	detectedBorder.horizontalSize = firstNonBlackYPixelIndex;
	detectedBorder.verticalSize = firstNonBlackXPixelIndex;

	return detectedBorder;
}


///
/// letterbox detection mode (5lines top-bottom only detection)
BlackBorder BlackBorderDetector::process_letterbox(const Image<ColorRgb>& image) const
{
	// Measure top (25%, 50%, 75%) and bottom (25%, 75% to avoid centered captions) independently.
	const int width = image.width();
	const int height = image.height();
	if (width < 3 || height < 3)
		return BlackBorder{ true, -1, 0 };

	const int width25percent = width / 4;
	const int height33percent = height / 3;
	const int width75percent = width25percent * 3;
	const int xCenter = width / 2;
	const int lastY = height - 1;

	int topBorder = -1;
	for (int y = 0; y < height33percent; ++y)
	{
		if (!isBlack(image(xCenter, y))
			|| !isBlack(image(width25percent, y))
			|| !isBlack(image(width75percent, y)))
		{
			topBorder = y;
			break;
		}
	}

	int bottomBorder = -1;
	for (int y = 0; y < height33percent; ++y)
	{
		if (!isBlack(image(width25percent, lastY - y))
			|| !isBlack(image(width75percent, lastY - y)))
		{
			bottomBorder = y;
			break;
		}
	}

	BlackBorder detectedBorder{};
	detectedBorder.unknown = (topBorder == -1 || bottomBorder == -1);
	detectedBorder.topSize = topBorder;
	detectedBorder.bottomSize = bottomBorder;
	detectedBorder.leftSize = 0;
	detectedBorder.rightSize = 0;
	detectedBorder.horizontalSize = detectedBorder.unknown ? -1 : std::min(topBorder, bottomBorder);
	detectedBorder.verticalSize = 0;

	return detectedBorder;
}

// Accept scan positions from the 10% grid in issue #821. Invalid or empty
// selections fall back to defaults so detection always has samples on both sides.
void BlackBorderDetector::setSubtitleScanlines(const std::vector<int>& top, const std::vector<int>& bottom)
{
	auto toMask = [](const std::vector<int>& positions, uint16_t fallback) {
		uint16_t mask = 0;
		for (int position : positions)
		{
			if (position >= int(SCANLINE_SPACING) && position <= int(SCANLINE_COUNT * SCANLINE_SPACING) && position % SCANLINE_SPACING == 0)
				mask |= 1u << (position / SCANLINE_SPACING - 1);
		}
		return mask ? mask : fallback;
	};
	_subtitleTopScanlines = toMask(top, DEFAULT_TOP_SCANLINES);
	_subtitleBottomScanlines = toMask(bottom, DEFAULT_BOTTOM_SCANLINES);
}

// Subtitle mode for letterboxed video (https://github.com/awawa-dev/HyperHDR/issues/821).
// Keep opposing measurements independent so text on one side cannot trigger
// the short, symmetric aspect-ratio switch.
BlackBorder BlackBorderDetector::process_subtitle(const Image<ColorRgb>& image) const
{
	const BlackBorder unknownBorder{ true, -1, 0 };
	if (image.width() == 0 || image.height() < 3)
		return unknownBorder;

	constexpr unsigned TOP_COLUMNS = 9; // 10%, 20% ... 90%
	std::array<unsigned, TOP_COLUMNS> cols{};
	for (unsigned i = 0; i < TOP_COLUMNS; ++i)
		cols[i] = uint64_t(image.width() - 1) * ((i + 1) * 10) / 100;

	const unsigned lastRow = image.height() - 1;
	auto measure = [&](uint16_t mask, bool bottom) {
		for (unsigned y = 0; y < image.height() / 3; ++y)
			for (unsigned i = 0; i < TOP_COLUMNS; ++i)
				if ((mask & (1u << i)) && !isBlack(image(cols[i], bottom ? lastRow - y : y)))
					return int(y);
		return -1;
	};
	if (image.width() < 3) {
		const int top = measure(_subtitleTopScanlines, false);
		const int bottom = measure(_subtitleBottomScanlines, true);
		if (top < 0 || bottom < 0) return unknownBorder;
		return BlackBorder{ false, std::min(top, bottom), 0, top, bottom, 0, 0 };
	}

	// Also detect 4:3 pillarbox side bars independently across mid-frame rows (25%, 50%, 75%)
	// so classic TV, retro content, and asymmetric UI sidebars light both edges accurately.
	const unsigned lastCol = image.width() - 1;
	const unsigned y25 = image.height() / 4;
	const unsigned y50 = image.height() / 2;
	const unsigned y75 = (image.height() * 3) / 4;
	int leftBorder = -1;
	for (unsigned x = 0; x < image.width() / 3; ++x)
	{
		if (!isBlack(image(x, y25)) || !isBlack(image(x, y50)) || !isBlack(image(x, y75)))
		{
			leftBorder = int(x);
			break;
		}
	}
	int rightBorder = -1;
	for (unsigned x = 0; x < image.width() / 3; ++x)
	{
		if (!isBlack(image(lastCol - x, y25)) || !isBlack(image(lastCol - x, y50)) || !isBlack(image(lastCol - x, y75)))
		{
			rightBorder = int(x);
			break;
		}
	}
	// A centered 9:16 video on a 16:9 canvas starts at 34.2% of the
	// capture, beyond the normal one-third scan. Overlay buttons can also
	// hit one of the three fast probes. Require matching vertical edges
	// on a majority of rows on both sides before replacing either result.
	bool portrait = false;
	if (image.width() >= 96 && image.height() >= 48 && image.width() > image.height()
		&& (leftBorder < 0 || rightBorder < 0 || (leftBorder > 0 && rightBorder > 0)))
	{
		const unsigned quarter = image.width() / 4;
		const unsigned limit = uint64_t(image.width()) * 2 / 5;
		auto portraitEdge = [&](bool right) {
			std::array<int, 9> edges;
			edges.fill(-1);
			for (size_t row = 0; row < edges.size(); ++row)
			{
				const unsigned y = uint64_t(row + 2) * lastRow / 12;
				for (unsigned x = 0; x < limit; ++x)
				{
					if (isBlack(image(right ? lastCol - x : x, y))) continue;
					if (x >= quarter) edges[row] = int(x);
					break;
				}
			}
			// Choose the shallowest crop supported by at least five rows.
			const int tolerance = std::max(2, int(image.width() / 100));
			int best = -1;
			for (int edge : edges)
			{
				if (edge < 0 || (best >= 0 && edge >= best)) continue;
				const auto agrees = [=](int x) { return x >= edge && x - edge <= tolerance; };
				if (std::count_if(edges.begin(), edges.end(), agrees) >= 5) best = edge;
			}
			return best;
		};
		const int left = portraitEdge(false);
		const int right = left >= 0 ? portraitEdge(true) : -1;
		if (right >= 0 && std::abs(left - right) <= int(image.width() / 12)
			&& left + right >= int(uint64_t(image.width()) * 3 / 5))
		{
			leftBorder = left;
			rightBorder = right;
			portrait = true;
		}
	}
	if (leftBorder == -1 || rightBorder == -1)
		return unknownBorder;

	// In 4:3 content both 10% and 90% bottom samples can land in a side bar.
	// Interpret the selected columns relative to the measured picture width.
	if (leftBorder || rightBorder) {
		const unsigned span = lastCol - leftBorder - rightBorder;
		for (unsigned i = 0; i < TOP_COLUMNS; ++i)
			cols[i] = leftBorder + uint64_t(span) * ((i + 1) * SCANLINE_SPACING) / 100;
	}
	const int top = measure(_subtitleTopScanlines, false);
	const int bottom = measure(_subtitleBottomScanlines, true);
	if (top < 0 || bottom < 0) return unknownBorder;
	return BlackBorder{ false, std::min(top, bottom), std::min(leftBorder, rightBorder), top, bottom, leftBorder, rightBorder, portrait };
}

// The configured scanlines nominate a boundary. Check its shape before
// moving the sampling map. A shadow can look black along both subtitle
// probes without forming a straight, dark strip across the picture.
BlackBorder BlackBorderDetector::confirmEdges(const Image<ColorRgb>& image, const BlackBorder& scan,
	const BlackBorder& previous, bool& full) const
{
	full = false;
	if (scan.unknown || image.width() < 16 || image.height() < 16) return scan;
	const int width = int(image.width()), height = int(image.height());
	constexpr int probes = 17;
	constexpr int tolerance = 2;
	constexpr int minBar = 3;
	const bool noBars = scan.topSize == 0 && scan.bottomSize == 0 && scan.leftSize == 0 && scan.rightSize == 0;
	if (noBars && (previous.unknown || previous == scan)) return scan;

	bool open = noBars;
	auto verify = [&](bool horizontal, bool far, int depth, int opposite, int locked) {
		if (depth == 0 && locked == 0) return 0;
		const int length = horizontal ? height : width;
		const int first = horizontal ? scan.leftSize : scan.topSize;
		const int last = (horizontal ? width - scan.rightSize : height - scan.bottomSize) - 1;
		const int boundary = depth < minBar ? 0 : depth;
		int hits = 0, early = 0, firstHit = probes, lastHit = -1;
		for (int i = 0; i < probes; ++i)
		{
			const int along = first + (2 * i + 1) * (last - first) / (2 * probes);
			auto peak = [&](int offset) {
				const int at = far ? length - 1 - offset : offset;
				const auto& pixel = horizontal ? image(along, at) : image(at, along);
				return int(std::max({pixel.red, pixel.green, pixel.blue}));
			};
			// Check the outside, middle and inner lip of a candidate bar.
			// Permit isolated logos, but never crop across a band of detail.
			const int lip = boundary ? peak(boundary - tolerance - 1) : 0;
			if (boundary && std::max({lip, peak(0), peak(boundary / 2)}) >= _blackborderThreshold)
			{
				++early;
				continue;
			}
			for (int j = std::max(0, boundary - tolerance); j <= boundary + tolerance; ++j)
			{
				if (peak(j) < _blackborderThreshold) continue;
				const int inside = peak(j + 1);
				// A slow fade through the threshold has no distinct step.
				if (inside < _blackborderThreshold) continue;
				if (boundary && inside - peak(std::max(0, j - 2)) < std::min(6, _blackborderThreshold / 2)) break;
				++hits;
				firstHit = std::min(firstHit, i);
				lastHit = i;
				break;
			}
		}
		// Reopening a confirmed bar in three frames requires at least 12/17
		// bright lines. A single unpaired new bar also needs wider support.
		if (hits < 12) open = false;
		const bool unpaired = boundary && opposite < minBar;
		if (early > 2 || hits < (unpaired ? 9 : 5) || lastHit - firstHit < probes / 2)
			return locked;
		if (boundary && locked && std::abs(locked - boundary) <= tolerance) return locked;
		return boundary;
	};

	// Acquire opposing bars together. A dark half of a new 4:3 picture
	// should not shift the whole map towards the brighter side.
	auto pair = [&](bool horizontal, int a, int b, int oldA, int oldB) {
		if (previous.unknown) oldA = oldB = 0;
		const int first = verify(horizontal, false, a, b, oldA);
		const int second = verify(horizontal, true, b, a, oldB);
		if (!oldA && !oldB && a >= minBar && b >= minBar && (!first || !second))
			return std::pair{0, 0};
		return std::pair{first, second};
	};
	const auto [top, bottom] = pair(true, scan.topSize, scan.bottomSize, previous.effectiveTop(), previous.effectiveBottom());
	const auto [left, right] = pair(false, scan.leftSize, scan.rightSize, previous.effectiveLeft(), previous.effectiveRight());
	full = open;
	return {false, std::min(top, bottom), std::min(left, right), top, bottom, left, right,
		left && right && (scan.portrait || (previous.portrait && left == previous.leftSize && right == previous.rightSize))};
}

///
/// Two completely dark rows between an isolated bright band and the locked
/// picture distinguish overlaid text from a genuine one-sided expansion.
bool BlackBorderDetector::detachedBand(const Image<ColorRgb>& image, bool bottom, int start, int limit, const BlackBorder& bounds) const
{
	const auto mask = bottom ? _subtitleBottomScanlines : _subtitleTopScanlines;
	const unsigned span = image.width() - 1 - bounds.leftSize - bounds.rightSize;
	unsigned darkRows = 0;
	for (int y = start + 1; y < std::min(limit, int(image.height())); ++y)
	{
		bool dark = true;
		for (unsigned i = 0; i < SCANLINE_COUNT && dark; ++i)
			if (mask & (1u << i))
				dark = isBlack(image(bounds.leftSize + uint64_t(span) * ((i+1)*SCANLINE_SPACING) / 100, bottom ? image.height()-1-y : y));
		darkRows = dark ? darkRows + 1 : 0;
		if (darkRows >= 2) return true;
	}
	return false;
}

/// osd detection mode (find x then y at detected x to avoid changes by osd overlays)
BlackBorder BlackBorderDetector::process_osd(const Image<ColorRgb>& image) const
{
	// find X position at height33 and height66 we check from the left side, Ycenter will check from right side
	// then we try to find a pixel at this X position from top and bottom and right side from top
	int width = image.width();
	int height = image.height();
	int width33percent = width / 3;
	int height33percent = height / 3;
	int height66percent = height33percent * 2;
	int yCenter = height / 2;


	int firstNonBlackXPixelIndex = -1;
	int firstNonBlackYPixelIndex = -1;

	width--; // remove 1 pixel to get end pixel index
	height--;

	// find first X pixel of the image
	int x;
	for (x = 0; x < width33percent; ++x)
	{
		if (!isBlack(image((width - x), yCenter))
			|| !isBlack(image(x, height33percent))
			|| !isBlack(image(x, height66percent)))
		{
			firstNonBlackXPixelIndex = x;
			break;
		}
	}

	// find first Y pixel of the image
	for (int y = 0; y < height33percent; ++y)
	{
		// left side top + left side bottom + right side top  +  right side bottom
		if (!isBlack(image(x, y))
			|| !isBlack(image(x, (height - y)))
			|| !isBlack(image((width - x), y))
			|| !isBlack(image((width - x), (height - y))))
		{
			//					std::cout << "y " << y << " lt " << int(isBlack(color1)) << " lb " << int(isBlack(color2)) << " rt " << int(isBlack(color3)) << " rb " << int(isBlack(color4)) << std::endl;
			firstNonBlackYPixelIndex = y;
			break;
		}
	}

	// Construct result
	BlackBorder detectedBorder{};
	detectedBorder.unknown = firstNonBlackXPixelIndex == -1 || firstNonBlackYPixelIndex == -1;
	detectedBorder.horizontalSize = firstNonBlackYPixelIndex;
	detectedBorder.verticalSize = firstNonBlackXPixelIndex;
	return detectedBorder;
}
