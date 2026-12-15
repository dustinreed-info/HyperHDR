/* utils-image.cpp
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

#include <iostream>
#include <sstream>
#include <string>
#include <limits>
#include <cmath>
#include <algorithm>

#include <turbojpeg.h>
#include <lunasvg.h>
#ifdef __clang__
	#pragma clang diagnostic push
	#pragma clang diagnostic ignored "-Wdeprecated-declarations"
#endif
#include <stb_image_write.h>
#ifdef __clang__
	#pragma clang diagnostic pop
#endif
#include <stb_image.h>
#include <utils-image/utils-image.h>

#include <utility>	
#include <list>

namespace utils_image
{
	ColorRgb _IMAGE_SHARED_API colorRgbfromString(const std::string& colorName)
	{
		std::list<std::pair<std::string, ColorRgb>> colors = {
			{ "white", ColorRgb(255,255,255)},
			{ "red", ColorRgb(255,0,0)},
			{ "green",ColorRgb(0,255,0)},
			{ "blue", ColorRgb(0,0,255)},
			{ "yellow", ColorRgb(255,255,0)},
			{ "magenta", ColorRgb(255,0,255)},
			{ "cyan", ColorRgb(0,255,255)}
		};

		std::list<std::pair<std::string, ColorRgb>>::iterator findIter = std::find_if(colors.begin(), colors.end(),
			[&colorName](const std::pair<std::string, ColorRgb>& a)
			{
				return a.first == colorName;
			}
		);

		if (findIter != colors.end())
			return (*findIter).second;

		return ColorRgb(255, 255, 255);
	}

	void _IMAGE_SHARED_API svg2png(const std::string& svgFile, int width, int height, std::vector<uint8_t>& buffer)
	{
		const std::uint32_t bgColor = 0x00000000;
		
		auto document = lunasvg::Document::loadFromData(svgFile);

		auto bitmap = document->renderToBitmap(width, height, bgColor);
		if (!bitmap.valid())
			return;
		bitmap.convertToRGBA();

		int len;
		unsigned char* png = stbi_write_png_to_mem(bitmap.data(), 0, bitmap.width(), bitmap.height(), 4, &len);
		if (png == nullptr)
			return;

		buffer.assign(png, png + len);

		STBIW_FREE(png);
	}

	Image<ColorRgb> _IMAGE_SHARED_API load2image(const uint8_t* buffer, size_t size)
	{
		Image<ColorRgb> ret;
		int w, h, comp;

		unsigned char* image = stbi_load_from_memory(reinterpret_cast<const stbi_uc*>(buffer), static_cast<int>(size), &w, &h, &comp, STBI_rgb);

		if (image != nullptr)
		{
			ret.resize(w, h);
			memcpy(ret.rawMem(), image, 3ll * w * h);
		}

		STBIW_FREE(image);

		return ret;
	}

	size_t _IMAGE_SHARED_API encodeJpeg(std::vector<uint8_t>& buffer, Image<ColorRgb>& inputImage, bool scaleDown)
	{
		const int srcW = inputImage.width();
		const int srcH = inputImage.height();
		const bool doScale = scaleDown && srcW >= 4 && srcH >= 4;
		const int width = doScale ? (srcW / 2) : srcW;
		const int height = doScale ? (srcH / 2) : srcH;
		const int pitch = width * int(sizeof(ColorRgb));
		const int subSample = TJSAMP_420;
		const int quality = 72;

		// Each pool thread owns its TurboJPEG handle and reusable downsample scratch.
		// Never let the compressor reallocate a std::vector buffer.
		struct Compressor {
			tjhandle handle = tjInitCompress();
			std::vector<uint8_t> scaled;
			~Compressor() { if (handle) tjDestroy(handle); }
		};
		static thread_local Compressor compressor;
		const auto capacity = tjBufSize(width, height, subSample);
		if (!compressor.handle || capacity == static_cast<unsigned long>(-1)) return 0;

		unsigned char* srcPixels = inputImage.rawMem();
		if (doScale)
		{
			const size_t needed = size_t(width) * size_t(height) * sizeof(ColorRgb);
			if (compressor.scaled.size() < needed) compressor.scaled.resize(needed);
			const size_t srcStride = size_t(srcW) * sizeof(ColorRgb);
			uint8_t* dst = compressor.scaled.data();
			for (int y = 0; y < height; ++y)
			{
				const uint8_t* r0 = srcPixels + size_t(y * 2) * srcStride;
				const uint8_t* r1 = r0 + srcStride;
				for (int x = 0; x < width; ++x)
				{
					const size_t o = size_t(x) * 6;
					dst[0] = uint8_t((unsigned(r0[o + 0]) + r0[o + 3] + r1[o + 0] + r1[o + 3] + 2U) >> 2);
					dst[1] = uint8_t((unsigned(r0[o + 1]) + r0[o + 4] + r1[o + 1] + r1[o + 4] + 2U) >> 2);
					dst[2] = uint8_t((unsigned(r0[o + 2]) + r0[o + 5] + r1[o + 2] + r1[o + 5] + 2U) >> 2);
					dst += 3;
				}
			}
			srcPixels = compressor.scaled.data();
		}

		// Keep the high-water size so resize does not zero megabytes each frame.
		if (buffer.size() < capacity) buffer.resize(capacity);
		unsigned char* compressedImage = buffer.data();
		unsigned long compressedImageSize = capacity;
		if (tjCompress2(compressor.handle, srcPixels, width, pitch, height, TJPF_RGB,
			&compressedImage, &compressedImageSize, subSample, quality, TJFLAG_FASTDCT | TJFLAG_NOREALLOC) != 0)
			compressedImageSize = 0;
		return compressedImageSize;
	}

	bool _IMAGE_SHARED_API savePng(const std::string& filename, const Image<ColorRgb>& image)
	{
		return stbi_write_png(filename.c_str(), image.width(), image.height(), 3, image.rawMem(), 0);
	}

	Image<ColorRgb> _IMAGE_SHARED_API load2image(const std::string& filename)
	{
		Image<ColorRgb> ret;
		int w, h, comp;		

		unsigned char* image = stbi_load(filename.c_str(), &w, &h, &comp, STBI_rgb);

		if (image != nullptr)
		{
			ret.resize(w, h);
			memcpy(ret.rawMem(), image, 3ll * w * h);
		}

		STBIW_FREE(image);

		return ret;
	}
};
