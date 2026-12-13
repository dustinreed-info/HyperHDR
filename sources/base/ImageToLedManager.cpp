/* ImageToLedManager.cpp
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

#include <base/HyperHdrInstance.h>
#include <base/ImageToLedManager.h>
#include <QJsonArray>
#include <base/ImageColorAveraging.h>
#include <blackborder/BlackBorderProcessor.h>

using namespace hyperhdr;
using namespace linalg::aliases;

void ImageToLedManager::registerProcessingUnit(
	const unsigned width,
	const unsigned height,
	const unsigned topBorder,
	const unsigned bottomBorder,
	const unsigned leftBorder,
	const unsigned rightBorder)
{
	if (width > 0 && height > 0)
		_colorAveraging = std::make_unique<ImageColorAveraging>(
			_log,
			_mappingType,
			_sparseProcessing,
			width,
			height,
			topBorder,
			bottomBorder,
			leftBorder,
			rightBorder,
			_instanceIndex,
			_ledString.leds(),
			_subtitleFilter,
			_edgeGradient,
			_chromaWeight);
	else
		_colorAveraging = nullptr;
}


// global transform method
int ImageToLedManager::mappingTypeToInt(const QString& mappingType)
{
	if (mappingType == "edge_focus") return ImageColorAveraging::EdgeFocus;
	if (mappingType == "unicolor_mean")
		return 1;

	return 0;
}
// global transform method
QString ImageToLedManager::mappingTypeToStr(int mappingType)
{

	if (mappingType == ImageColorAveraging::EdgeFocus) return "edge_focus";
	if (mappingType == 1)
		return "unicolor_mean";

	return "advanced";
}

ImageToLedManager::ImageToLedManager(const LedString& ledString, HyperHdrInstance* hyperhdr)
	: QObject(hyperhdr)
	, _instanceIndex(hyperhdr->getInstanceIndex())
	, _log(QString("IMAGETOLED_MNG%1").arg(_instanceIndex))
	, _ledString(ledString)
	, _borderProcessor(new BlackBorderProcessor(hyperhdr, this))
	, _colorAveraging(nullptr)
	, _mappingType(0)
	, _sparseProcessing(false)
{
	// init
	handleSettingsUpdate(settings::type::COLOR, hyperhdr->getSetting(settings::type::COLOR));
	// listen for changes in color - ledmapping
	connect(hyperhdr, &HyperHdrInstance::SignalInstanceSettingsChanged, this, &ImageToLedManager::handleSettingsUpdate);
	connect(this, &ImageToLedManager::SignalImageToLedsMappingChanged, hyperhdr, &HyperHdrInstance::SignalImageToLedsMappingChanged);

	Debug(_log, "ImageToLedManager initialized");
}

void ImageToLedManager::handleSettingsUpdate(settings::type type, const QJsonDocument& config)
{
	if (type == settings::type::COLOR)
	{
		const QJsonObject& obj = config.object();
		if (obj.contains("imageToLedMappingType"))
		{
			int newType = mappingTypeToInt(obj["imageToLedMappingType"].toString());
			setLedMappingType(newType);
		}

		if (obj.contains("sparse_processing"))
		{
			bool newSparse = obj["sparse_processing"].toBool(false);
			setSparseProcessing(newSparse);
		}

		bool needRebuild = false;
		if (obj.contains("subtitle_filter"))
		{
			const bool newSubtitleFilter = obj["subtitle_filter"].toBool(false);
			if (newSubtitleFilter != _subtitleFilter)
			{
				_subtitleFilter = newSubtitleFilter;
				Info(_log, "Subtitle filter: {:s}", (_subtitleFilter) ? "enabled" : "disabled");
				needRebuild = true;
			}
		}

		if (obj.contains("edge_gradient"))
		{
			const float newEdgeGradient = std::clamp(static_cast<float>(obj["edge_gradient"].toDouble(0.0)), 0.0f, 1.0f);
			if (std::fabs(newEdgeGradient - _edgeGradient) > 1e-4f)
			{
				_edgeGradient = newEdgeGradient;
				Info(_log, "Edge gradient priority: {:0.2f}", _edgeGradient);
				needRebuild = true;
			}
		}

		if (obj.contains("chroma_weight"))
		{
			const float newChromaWeight = std::clamp(static_cast<float>(obj["chroma_weight"].toDouble(0.0)), 0.0f, 1.0f);
			if (std::fabs(newChromaWeight - _chromaWeight) > 1e-4f)
			{
				_chromaWeight = newChromaWeight;
				Info(_log, "Chroma-weighted vivid sampling: {:0.2f}", _chromaWeight);
				needRebuild = true;
			}
		}

		if (needRebuild && _colorAveraging != nullptr)
			registerProcessingUnit(_colorAveraging->width(), _colorAveraging->height(), _colorAveraging->topBorder(), _colorAveraging->bottomBorder(), _colorAveraging->leftBorder(), _colorAveraging->rightBorder());
	}
}

void ImageToLedManager::setSize(unsigned width, unsigned height)
{
	// Check if the existing buffer-image is already the correct dimensions
	if (_colorAveraging != nullptr && _colorAveraging->width() == width && _colorAveraging->height() == height)
	{
		return;
	}

	_borderProcessor->reset();
	registerProcessingUnit(width, height, 0, 0, 0, 0);
}

void ImageToLedManager::resetInput()
{
	_borderProcessor->reset();
	_colorAveraging.reset();
}

QJsonObject ImageToLedManager::cropStats() const
{
	QJsonObject result{{"enabled", _borderProcessor->enabled()}};
	if (!_colorAveraging || !_borderProcessor->enabled()) return result;
	const auto detected = _borderProcessor->detected();
	if (!detected.unknown)
		result["detected"] = QJsonArray{detected.effectiveTop(), detected.effectiveBottom(), detected.effectiveLeft(), detected.effectiveRight()};
	result["applied"] = QJsonArray{int(_colorAveraging->topBorder()), int(_colorAveraging->bottomBorder()), int(_colorAveraging->leftBorder()), int(_colorAveraging->rightBorder())};
	result["pending"] = int(_borderProcessor->pendingFrames());
	return result;
}

void ImageToLedManager::setLedString(const LedString& ledString)
{
	// AI: below section was generated by an AI
	// A layout can arrive before the first image or between sources. The next
	// processing unit must use it even when there is no current map to rebuild.
	_ledString = ledString;
	// AI: end
	if (_colorAveraging != nullptr)
	{
		// get current width/height
		unsigned width = _colorAveraging->width();
		unsigned height = _colorAveraging->height();

		// Construct a new buffer and mapping
		registerProcessingUnit(width, height, _colorAveraging->topBorder(), _colorAveraging->bottomBorder(), _colorAveraging->leftBorder(), _colorAveraging->rightBorder());
	}
}

void ImageToLedManager::setBlackbarDetectDisable(bool enable)
{
	_borderProcessor->setHardDisable(enable);
}

bool ImageToLedManager::blackBorderDetectorEnabled() const
{
	return _borderProcessor->enabled();
}

void ImageToLedManager::processFrame(std::vector<float3>& ledColors, const Image<ColorRgb>& frameBuffer)
{
	setSize(frameBuffer);
	verifyBorder(frameBuffer);

	if (_colorAveraging != nullptr && _colorAveraging->width() == frameBuffer.width() && _colorAveraging->height() == frameBuffer.height())
	{
		_colorAveraging->process(ledColors, frameBuffer);
	}
}

void ImageToLedManager::setSparseProcessing(bool sparseProcessing)
{
	bool _orgmappingType = _sparseProcessing;

	_sparseProcessing = sparseProcessing;

	Debug(_log, "setSparseProcessing to {:d}", _sparseProcessing);
	if (_orgmappingType != _sparseProcessing && _colorAveraging != nullptr)
	{
		unsigned width = _colorAveraging->width();
		unsigned height = _colorAveraging->height();

		registerProcessingUnit(width, height, _colorAveraging->topBorder(), _colorAveraging->bottomBorder(), _colorAveraging->leftBorder(), _colorAveraging->rightBorder());
	}
}

void ImageToLedManager::setLedMappingType(int mapType)
{
	int _orgmappingType = _mappingType;

	_mappingType = mapType;

	Debug(_log, "Set LED mapping type to {:s}", (mappingTypeToStr(mapType)));

	if (_orgmappingType != _mappingType && _colorAveraging != nullptr)
	{
		unsigned width = _colorAveraging->width();
		unsigned height = _colorAveraging->height();

		registerProcessingUnit(width, height, _colorAveraging->topBorder(), _colorAveraging->bottomBorder(), _colorAveraging->leftBorder(), _colorAveraging->rightBorder());
	}

	if (_orgmappingType != _mappingType)
	{
		emit SignalImageToLedsMappingChanged(_mappingType);
	}
}

bool ImageToLedManager::getScanParameters(size_t led, double& hscanBegin, double& hscanEnd, double& vscanBegin, double& vscanEnd) const
{
	if (led < _ledString.leds().size())
	{
		const LedString::Led& l = _ledString.leds()[led];
		hscanBegin = l.minX_frac;
		hscanEnd = l.maxX_frac;
		vscanBegin = l.minY_frac;
		vscanEnd = l.maxY_frac;
	}

	return false;
}

void ImageToLedManager::verifyBorder(const Image<ColorRgb>& image)
{
	if (!_borderProcessor->enabled() && (_colorAveraging->topBorder() != 0 || _colorAveraging->bottomBorder() != 0 || _colorAveraging->leftBorder() != 0 || _colorAveraging->rightBorder() != 0))
	{
		Debug(_log, "Reset border");
		_borderProcessor->process(image);

		registerProcessingUnit(image.width(), image.height(), 0, 0, 0, 0);
	}

	if (_borderProcessor->enabled() && _borderProcessor->process(image))
	{
		const hyperhdr::BlackBorder border = _borderProcessor->getCurrentBorder();

		if (border.unknown)
		{
			// Construct a new buffer and mapping
			registerProcessingUnit(image.width(), image.height(), 0, 0, 0, 0);
		}
		else
		{
			// Construct a new buffer and mapping
			registerProcessingUnit(image.width(), image.height(), border.effectiveTop(), border.effectiveBottom(), border.effectiveLeft(), border.effectiveRight());
		}
	}
}

void ImageToLedManager::setSize(const Image<ColorRgb>& image)
{
	setSize(image.width(), image.height());
}

int ImageToLedManager::getLedMappingType() const
{
	return _mappingType;
}
