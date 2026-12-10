// BlackBorders includes
#include <blackborder/BlackBorderDetector.h>
#include <algorithm>
#include <array>
#include <cmath>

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
// Subtitles are usually drawn inside the bottom bar, so the bar height is measured at the
// top, across the whole width, and assumed to be the same at the bottom. The bottom is only
// sampled near its corners (10% and 90%), outside centered captions, so that video with a
// smaller bottom bar is still not cropped too much. The smaller of both bounds the crop.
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
	int firstNonBlackY = -1;
	for (unsigned y = 0; y < image.height() / 3; ++y)
	{
		bool found = false;
		for (unsigned i = 0; i < TOP_COLUMNS; ++i)
		{
			const uint16_t bit = static_cast<uint16_t>(1u << i);
			if ((_subtitleBottomScanlines & bit) && !isBlack(image(cols[i], lastRow - y)))
			{
				found = true;
				break;
			}
			if ((_subtitleTopScanlines & bit) && !isBlack(image(cols[i], y)))
			{
				found = true;
				break;
			}
		}
		if (found)
		{
			firstNonBlackY = int(y);
			break;
		}
	}
	if (firstNonBlackY == -1)
		return unknownBorder;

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
	if (leftBorder == -1 || rightBorder == -1)
		return unknownBorder;

	return BlackBorder{ false, firstNonBlackY, std::min(leftBorder, rightBorder), firstNonBlackY, firstNonBlackY, leftBorder, rightBorder };
}

///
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
