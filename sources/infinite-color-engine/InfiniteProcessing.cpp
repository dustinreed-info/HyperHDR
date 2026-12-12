/* InfiniteProcessing.cpp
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

#ifndef PCH_ENABLED
	#include <QTimer>
	#include <QThread>	

	#include <cmath>
	#include <algorithm>
	#include <chrono>
	#include <iomanip>
	#include <iostream>
	#include <limits>
	#include <tuple>
	#include <vector>
	#include <cassert>
	#include <cstdint>
#endif


#include <QMutexLocker>

#include <infinite-color-engine/InfiniteSmoothing.h>
#include <infinite-color-engine/InfiniteProcessing.h>
#include <base/HyperHdrInstance.h>
#include <infinite-color-engine/ColorSpace.h>
#include <image/ColorRgb.h>

using namespace linalg::aliases;

namespace
{	
	float3 to_float3(const ColorRgb& color)
	{
		return {
			color.red / 255.0f,
			color.green / 255.0f,
			color.blue / 255.0f
		};
	}

	ColorRgb toColorRgb(const QJsonArray& array)
	{
		return ColorRgb(
			array[0].toInt(0),
			array[1].toInt(0),
			array[2].toInt(0)
		);
	}

	inline void scalePreserveHue(float3& color, float gain)
	{
		color *= gain;
		const float maxC = linalg::maxelem(color);
		if (maxC > 1.0f)
			color /= maxC;
		color = linalg::max(color, float3{ 0.0f });
	}
}

InfiniteProcessing::InfiniteProcessing() :
	_enabled(true),
	_colorOrder(LedString::ColorOrder::ORDER_RGB),
	_log(""),
	_user_gamma_lut{}
{
}

InfiniteProcessing::InfiniteProcessing(const QJsonDocument& colorConfig, const QJsonDocument& deviceConfig, const LoggerName& log) :
	InfiniteProcessing()
{
	_log = log;
	handleSignalInstanceSettingsChanged(settings::type::DEVICE, deviceConfig);
	handleSignalInstanceSettingsChanged(settings::type::COLOR, colorConfig);
}

void InfiniteProcessing::setProcessingEnabled(bool enabled)
{
	if (_enabled != enabled)
	{
		_enabled = enabled;
		if (_log.size())
		{
			Info(_log, "The InfiniteProcessing is set to: {:s}", ((_enabled) ? "enabled" : "disabled"));
		}
	}
}

void InfiniteProcessing::updateCurrentConfig(const QJsonObject& config)
{
	TemperaturePreset tempPreset = TemperaturePreset::Disabled;
	auto configTemp = config["temperatureSetting"].toString("disabled");
	if (configTemp == "cold")
		tempPreset = TemperaturePreset::Cold;
	else if (configTemp == "neutral")
		tempPreset = TemperaturePreset::Neutral;
	else if (configTemp == "warm")
		tempPreset = TemperaturePreset::Warm;
	else if (configTemp == "custom")
		tempPreset = TemperaturePreset::Custom;
	float redTemp = config["temperatureRed"].toDouble(1.0);
	float greenTemp = config["temperatureGreen"].toDouble(1.0);
	float blueTemp = config["temperatureBlue"].toDouble(1.0);
	setTemperature(tempPreset, { redTemp , greenTemp, blueTemp });

	bool usePrimariesOnly = config["classic_config"].toBool(true);
	auto black = toColorRgb(config["black"].toArray());
	auto red= toColorRgb(config["red"].toArray());
	auto green = toColorRgb(config["green"].toArray());
	auto blue = toColorRgb(config["blue"].toArray());
	auto cyan = toColorRgb(config["cyan"].toArray());
	auto magenta = toColorRgb(config["magenta"].toArray());
	auto yellow = toColorRgb(config["yellow"].toArray());
	auto white = toColorRgb(config["white"].toArray());
	generateColorspace(
		usePrimariesOnly, red, green, blue,
		cyan, magenta, yellow,
		white, black);	


	float scaleOutput = config["scaleOutput"].toDouble(1);
	setScaleOutput(scaleOutput);

	float gamma = config["gamma"].toDouble(1.5);
	generateUserGamma(gamma);

	float brightness = config["luminanceGain"].toDouble(1);
	float saturation = config["saturationGain"].toDouble(1);
	setBrightnessAndSaturation(brightness, saturation);

	_warmColors = WarmColorAdjustment(
		static_cast<float>(config["orangeGreenReduction"].toDouble(0.0)),
		static_cast<float>(config["yellowGreenReduction"].toDouble(0.0)),
		static_cast<float>(config["amberGreenBoost"].toDouble(0.0)));

	float minimalBacklight = config["backlightThreshold"].toDouble(0);
	auto coloredBacklight = config["backlightColored"].toBool(true);
	setMinimalBacklight(minimalBacklight, coloredBacklight);

	float powerLimit = config["powerLimit"].toDouble(1);
	setPowerLimit(powerLimit);

	float spatialBlur = config["spatialBlur"].toDouble(0.0);
	setSpatialBlur(spatialBlur);

	float flashGuard = config["flashGuard"].toDouble(0.0);
	setFlashGuard(flashGuard);

	float vibrance = config["vibrance"].toDouble(0.0);
	setVibrance(vibrance);

	float blackLevel = config["blackLevel"].toDouble(0.0);
	setBlackLevel(blackLevel);

	float noiseDeadband = static_cast<float>(config["noiseDeadband"].toDouble(0.008));
	setNoiseDeadband(noiseDeadband);

	float topGain = static_cast<float>(config["topGain"].toDouble(1.0));
	float bottomGain = static_cast<float>(config["bottomGain"].toDouble(1.0));
	float leftGain = static_cast<float>(config["leftGain"].toDouble(1.0));
	float rightGain = static_cast<float>(config["rightGain"].toDouble(1.0));
	setEdgeGains(topGain, bottomGain, leftGain, rightGain);

	_currentConfig = config;
}

QJsonArray InfiniteProcessing::getCurrentConfig()
{
	QJsonArray array;
	array.push_back(_currentConfig);
	return array;
}

void InfiniteProcessing::handleSignalInstanceSettingsChanged(settings::type type, const QJsonDocument& config)
{
	if (type == settings::type::DEVICE)
	{
		if (config["enable_ice_rgbw"].toBool(false)) {
			_colorOrder = LedString::ColorOrder::ORDER_RGB;
			Info(_log, "RGBW dithering is using own color order - switching internal mixer to default {:s}", LedString::colorOrderToString(_colorOrder) );
		} else {
			_colorOrder = LedString::stringToColorOrder(config["colorOrder"].toString("rgb"));
			Info(_log, "Current active RGB order is: {:s}", LedString::colorOrderToString(_colorOrder));
		}
	}
	else if (type == settings::type::COLOR)
	{
		updateCurrentConfig(config["channelAdjustment"].toArray().first().toObject());
	}
}

void InfiniteProcessing::applyyAllProcessingSteps(std::vector<linalg::vec<float, 3>>& linearRgbColors)
{
	if (_enabled)
	{
		applySpatialBlur(linearRgbColors);
		applyFlashGuard(linearRgbColors);
		applyNoiseDeadband(linearRgbColors);

		auto colorCalibration = getColorspaceCalibrationSnapshot();
		const bool applyEdge = (_hasEdgeGains && !_edgeGains.empty());
		size_t idx = 0;
		for (auto it = linearRgbColors.begin(); it != linearRgbColors.end(); ++it, ++idx)
		{
			auto& color = *it;
			applyTemperature(color);
			calibrateColorInColorspace(colorCalibration, color);
			applyVibrance(color);
			applyScaleOutput(color);
			if (applyEdge && idx < _edgeGains.size())
				scalePreserveHue(color, _edgeGains[idx]);
			applyBlackLevel(color);
			color = srgbLinearToNonlinear(color);			
			applyUserGamma(color);
			applyBrightnessAndSaturation(color);			
			_warmColors.apply(color);
			applyMinimalBacklight(color);
		}

		applyPowerLimit(linearRgbColors);
	}
	else
	{
		for (auto it = linearRgbColors.begin(); it != linearRgbColors.end(); ++it)
		{
			auto& color = *it;
			color = srgbLinearToNonlinear(color);
		}
	}

	if (_colorOrder != LedString::ColorOrder::ORDER_RGB)
	{
		for (auto it = linearRgbColors.begin(); it != linearRgbColors.end(); ++it)
		{
			auto& color = *it;
			switch (_colorOrder)
			{
				case LedString::ColorOrder::ORDER_RGB:
					break;
				case LedString::ColorOrder::ORDER_BGR:
					std::swap(color.x, color.z);
					break;
				case LedString::ColorOrder::ORDER_RBG:
					std::swap(color.y, color.z);
					break;
				case LedString::ColorOrder::ORDER_GRB:
					std::swap(color.x, color.y);
					break;
				case LedString::ColorOrder::ORDER_GBR:
					std::swap(color.x, color.y);
					std::swap(color.y, color.z);
					break;
				case LedString::ColorOrder::ORDER_BRG:
					std::swap(color.x, color.z);
					std::swap(color.y, color.z);
					break;
			}
		}
	}
}

std::optional<float> InfiniteProcessing::getMinimalBacklight()
{
	if (!_minimalBacklight.has_value())
		return std::nullopt;

	if (_scaleOutput.has_value())
	{
		const float s = std::clamp(_scaleOutput.value(), 0.0f, 1.0f);
		if (s <= 0.0001f)
			return std::nullopt;
		return _minimalBacklight.value() * s;
	}

	return _minimalBacklight;
}

void InfiniteProcessing::setMinimalBacklight(float minimalLevel, bool coloreBacklight)
{
	if (minimalLevel >= 1.0f)
	{
		if (_log.size())
		{
			Error(_log, "Minimal backlight level is way to high: {:f}, resetting to 0.0039", minimalLevel);
		}
		minimalLevel = 0.0039f;
	}


	_minimalBacklight = minimalLevel;
	_coloredBacklight = coloreBacklight;

	if (_minimalBacklight == 0.0f)
	{
		_minimalBacklight.reset();
		_coloredBacklight.reset();
	}

	if (_log.size())
	{
		bool enabled = _minimalBacklight.has_value() && _coloredBacklight.has_value();
		Info(_log, "--- MINIMAL BACKLIGHT  (ENABLED: {:s}) ---", ((enabled) ? "true" : "false"));
		if (enabled)
		{
			Info(_log, "MINIMAL LEVEL: {:f}", _minimalBacklight.value());
			Info(_log, "COLORED:       {:s}", ((_coloredBacklight.value()) ? "true" : "false"));
		}
	}
}

void InfiniteProcessing::applyMinimalBacklight(linalg::vec<float, 3>& color) const
{
	if (!_minimalBacklight.has_value() || !_coloredBacklight.has_value())
		return;

	float effectiveMin = _minimalBacklight.value();
	if (_scaleOutput.has_value())
	{
		const float s = std::clamp(_scaleOutput.value(), 0.0f, 1.0f);
		if (s <= 0.0001f)
			return;
		effectiveMin *= s;
	}

	if (_coloredBacklight.value())
	{
		color = linalg::max(color, float3{ effectiveMin });
	}
	else
	{
		float avVal = (color.x + color.y + color.z) / 3.0f;
		if (avVal < effectiveMin)
		{
			color = float3{ effectiveMin };
		}
	}
}

void InfiniteProcessing::generateColorspace(
	bool use_primaries_only,
	ColorRgb target_red, ColorRgb target_green, ColorRgb target_blue,
	ColorRgb target_cyan, ColorRgb target_magenta, ColorRgb target_yellow,
	ColorRgb target_white, ColorRgb target_black)
{
	std::vector<linalg::vec<float, 3>> lut;
	linalg::mat<float, 3, 3> primary_calib_matrix;
	CalibrationMode mode = CalibrationMode::None;

	auto printfInfo = [this](bool is_identity, bool use_primaries_only,
		ColorRgb target_red, ColorRgb target_green, ColorRgb target_blue,
		ColorRgb target_cyan, ColorRgb target_magenta, ColorRgb target_yellow,
		ColorRgb target_white, ColorRgb target_black)
		{
			if (_log.size())
			{
				Info(_log, "--- LED CALIBRATION (ENABLED: {:s}) ---", ((!is_identity) ? "true" : "false"));
				if (!is_identity)
				{
					Info(_log, "CLASSIC: {:s}", ((use_primaries_only) ? "true" : "false"));
					Info(_log, "RED:     {:s}", std::string(target_red).c_str());
					Info(_log, "GREEN:   {:s}", std::string(target_green).c_str());
					Info(_log, "BLUE:    {:s}", std::string(target_blue).c_str());
					if (!use_primaries_only)
					{
						Info(_log, "CYAN:    {:s}", std::string(target_cyan).c_str());
						Info(_log, "MAGENTA: {:s}", std::string(target_magenta).c_str());
						Info(_log, "YELLOW:  {:s}", std::string(target_yellow).c_str());
						Info(_log, "WHITE:   {:s}", std::string(target_white).c_str());
						Info(_log, "BLACK:   {:s}", std::string(target_black).c_str());
					}
				}
			}
		};	
	if (use_primaries_only)
	{
		bool is_identity = (target_red == ColorRgb{ 255,0,0 } &&
			target_green == ColorRgb{ 0,255,0 } &&
			target_blue == ColorRgb{ 0,0,255 });

		if (_log.size())
		{
			printfInfo(is_identity, use_primaries_only, target_red, target_green, target_blue, target_cyan, target_magenta, target_yellow, target_white, target_black);
		}

		if (is_identity)
		{
			_colorCalibrationData.update({}, {}, CalibrationMode::None);
			return;
		}

		mode = CalibrationMode::Matrix;
		primary_calib_matrix = {
			to_float3(target_red),
			to_float3(target_green),
			to_float3(target_blue)
		};
		primary_calib_matrix = linalg::transpose(primary_calib_matrix);
	}
	else
	{
		const std::array<ColorRgb, 8> ideal_colors = {
			ColorRgb{255,0,0}, ColorRgb{0,255,0}, ColorRgb{0,0,255},
			ColorRgb{0,255,255}, ColorRgb{255,0,255}, ColorRgb{255,255,0},
			ColorRgb{255,255,255}, ColorRgb{0,0,0}
		};

		const std::array<ColorRgb, 8> target_colors = {
			target_red, target_green, target_blue,
			target_cyan, target_magenta, target_yellow,
			target_white, target_black
		};

		bool is_identity = true;
		for (size_t i = 0; i < ideal_colors.size(); ++i)
		{
			if (!(target_colors[i] == ideal_colors[i])) {
				is_identity = false;
				break;
			}
		}

		if (_log.size())
		{
			printfInfo(is_identity, use_primaries_only, target_red, target_green, target_blue, target_cyan, target_magenta, target_yellow, target_white, target_black);
		}

		if (is_identity)
		{
			_colorCalibrationData.update({}, {}, CalibrationMode::None);
			return;
		}

		mode = CalibrationMode::Lut;
		lut.resize(LUT_DIMENSION * LUT_DIMENSION * LUT_DIMENSION);

		const auto r = to_float3(target_red);
		const auto g = to_float3(target_green);
		const auto b = to_float3(target_blue);
		const auto c = to_float3(target_cyan);
		const auto m = to_float3(target_magenta);
		const auto y = to_float3(target_yellow);
		const auto w = to_float3(target_white);
		const auto k = to_float3(target_black);

		for (int iz = 0; iz < LUT_DIMENSION; ++iz)
		{
			float tz = static_cast<float>(iz) / (LUT_DIMENSION - 1);
			auto k_r = lerp(k, r, tz);
			auto g_y = lerp(g, y, tz);
			auto b_m = lerp(b, m, tz);
			auto c_w = lerp(c, w, tz);

			for (int iy = 0; iy < LUT_DIMENSION; ++iy)
			{
				float ty = static_cast<float>(iy) / (LUT_DIMENSION - 1);
				auto kr_gy = lerp(k_r, g_y, ty);
				auto bm_cw = lerp(b_m, c_w, ty);

				for (int ix = 0; ix < LUT_DIMENSION; ++ix)
				{
					float tx = static_cast<float>(ix) / (LUT_DIMENSION - 1);
					size_t index = ix + iy * LUT_DIMENSION + iz * LUT_DIMENSION * LUT_DIMENSION;
					lut[index] = lerp(kr_gy, bm_cw, tx);
				}
			}
		}
	}

	_colorCalibrationData.update(std::move(lut), std::move(primary_calib_matrix), mode);
}

void InfiniteProcessing::calibrateColorInColorspace(const std::shared_ptr<const CalibrationSnapshot>& calibrationSnapshot, linalg::vec<float, 3>& color) const
{
	switch (calibrationSnapshot->mode)
	{
		case CalibrationMode::None:
			return;

		case CalibrationMode::Matrix:
		{
			color = clamp(linalg::mul(calibrationSnapshot->primary_calib_matrix, color), 0.0f, 1.0f);
			return;
		}

		case CalibrationMode::Lut:
		{
			float r = color.x * (LUT_DIMENSION - 1);
			float g = color.y * (LUT_DIMENSION - 1);
			float b = color.z * (LUT_DIMENSION - 1);

			int r0 = static_cast<int>(r);
			int g0 = static_cast<int>(g);
			int b0 = static_cast<int>(b);

			int r1 = std::min(r0 + 1, LUT_DIMENSION - 1);
			int g1 = std::min(g0 + 1, LUT_DIMENSION - 1);
			int b1 = std::min(b0 + 1, LUT_DIMENSION - 1);

			float r_frac = r - r0;
			float g_frac = g - g0;
			float b_frac = b - b0;

			const size_t i000 = b0 + g0 * LUT_DIMENSION + r0 * LUT_DIMENSION * LUT_DIMENSION;
			const size_t i100 = b1 + g0 * LUT_DIMENSION + r0 * LUT_DIMENSION * LUT_DIMENSION;
			const size_t i010 = b0 + g1 * LUT_DIMENSION + r0 * LUT_DIMENSION * LUT_DIMENSION;
			const size_t i110 = b1 + g1 * LUT_DIMENSION + r0 * LUT_DIMENSION * LUT_DIMENSION;
			const size_t i001 = b0 + g0 * LUT_DIMENSION + r1 * LUT_DIMENSION * LUT_DIMENSION;
			const size_t i101 = b1 + g0 * LUT_DIMENSION + r1 * LUT_DIMENSION * LUT_DIMENSION;
			const size_t i011 = b0 + g1 * LUT_DIMENSION + r1 * LUT_DIMENSION * LUT_DIMENSION;
			const size_t i111 = b1 + g1 * LUT_DIMENSION + r1 * LUT_DIMENSION * LUT_DIMENSION;

			auto c00 = linalg::lerp(calibrationSnapshot->lut[i000], calibrationSnapshot->lut[i100], b_frac);
			auto c10 = linalg::lerp(calibrationSnapshot->lut[i010], calibrationSnapshot->lut[i110], b_frac);
			auto c01 = linalg::lerp(calibrationSnapshot->lut[i001], calibrationSnapshot->lut[i101], b_frac);
			auto c11 = linalg::lerp(calibrationSnapshot->lut[i011], calibrationSnapshot->lut[i111], b_frac);

			auto c0 = linalg::lerp(c00, c10, g_frac);
			auto c1 = linalg::lerp(c01, c11, g_frac);

			color = clamp(linalg::lerp(c0, c1, r_frac), 0.0f, 1.0f);
			return;
		}
	}
}

void InfiniteProcessing::generateUserGamma(float gamma)
{
	_gamma = gamma;

	if (_gamma == 1.0f)
	{
		_gamma.reset();
	}
	else
	{
		for (int i = 0; i < LUT_SIZE; ++i)
		{
			_user_gamma_lut[i] = std::pow(static_cast<float>(i) / (LUT_SIZE - 1), _gamma.value());
		}
	}

	if (_log.size())
	{
		Info(_log, "--- USER GAMMA (ENABLED: {:s}) ---", ((_gamma.has_value()) ? "true" : "false"));
		if (_gamma.has_value())
		{
			Info(_log, "GAMMA:   {:.2f}", _gamma.value());
		}
	}
}

void InfiniteProcessing::applyUserGamma(linalg::vec<float, 3>& color) const
{
	if (!_gamma.has_value())
		return;

	for (int i = 0; i < 3; ++i)
	{		
		float pos = color[i] * (LUT_SIZE - 1);
		int index0 = static_cast<int>(pos);
		int index1 = std::min(index0 + 1, LUT_SIZE - 1);

		float fraction = pos - index0;

		color[i] = linalg::lerp(_user_gamma_lut[index0], _user_gamma_lut[index1], fraction);
	}
}

void InfiniteProcessing::setTemperature(TemperaturePreset preset, linalg::vec<float, 3>  custom_tint)
{	
	switch (preset)
	{
		case TemperaturePreset::Warm:
			_temperature_tint = { 1.0f, 0.93f, 0.85f };
			break;
		case TemperaturePreset::Neutral:
			_temperature_tint = { 1.0f, 1.0f, 1.0f };
			break;
		case TemperaturePreset::Cold:
			_temperature_tint = { 0.9f, 0.95f, 1.0f };
			break;
		case TemperaturePreset::Custom:
			_temperature_tint = custom_tint;
			break;
		default:
			_temperature_tint.reset();
			break;
	}

	if (_log.size())
	{
		Info(_log, "--- TEMPERATURE (ENABLED: {:s}) ---", ((_temperature_tint.has_value()) ? "true" : "false"));
		if (_temperature_tint.has_value())
		{
			Info(_log, "RED:     {:0.3f}", _temperature_tint.value().x);
			Info(_log, "GREEN:   {:0.3f}", _temperature_tint.value().y);
			Info(_log, "BLUE:    {:0.3f}", _temperature_tint.value().z);
		}
	}
}

void InfiniteProcessing::applyTemperature(linalg::vec<float, 3>& color) const
{
	if (!_temperature_tint.has_value())
	{
		return;
	}
	color = clamp(color * _temperature_tint.value(), 0.0f, 1.0f);
}

void InfiniteProcessing::setBrightnessAndSaturation(float brightness, float saturation)
{
	if (std::abs(brightness - 1.0f) < 1e-5 && std::abs(saturation - 1.0f) < 1e-5)
	{
		_brightness.reset();
		_saturation.reset();
	}
	else
	{
		_brightness = std::max(0.0f, brightness);
		_saturation = std::max(0.0f, saturation);
	}

	if (_log.size())
	{
		bool enabled = _brightness.has_value() && _saturation.has_value();
		Info(_log, "--- HSV CORRECTION (ENABLED: {:s}) ---", ((enabled) ? "true" : "false"));
		if (enabled)
		{
			Info(_log, "BRIGHTNESS: {:0.3f}", _brightness.value());
			Info(_log, "SATURATION: {:0.3f}", _saturation.value());
		}
	}
}

void InfiniteProcessing::applyBrightnessAndSaturation(linalg::vec<float, 3>& color) const
{
	if (!_brightness.has_value() || !_saturation.has_value())
		return;

	linalg::vec<float, 3> hsv = ColorSpaceMath::rgb2hsv(color);

	hsv.z *= _brightness.value();
	hsv.y *= _saturation.value();

	hsv.z = std::min(hsv.z, 1.0f);
	hsv.y = std::min(hsv.y, 1.0f);

	color = linalg::clamp(ColorSpaceMath::hsv2rgb(hsv), 0.0f, 1.0f);
}


void InfiniteProcessing::setScaleOutput(float scaleOutput)
{
	_scaleOutput = std::clamp(scaleOutput, 0.0f, 2.0f);

	if (_scaleOutput.value() == 1.f)
		_scaleOutput.reset();

	if (_log.size())
	{
		Info(_log, "--- SCALE OUTPUT (ENABLED: {:s}) ---", ((_scaleOutput.has_value()) ? "true" : "false"));
		if (_scaleOutput.has_value())
		{
			Info(_log, "SCALE:   {:0.3f}", _scaleOutput.value());
		}
	}
}

void InfiniteProcessing::applyScaleOutput(linalg::vec<float, 3>& color) const
{
	if (!_scaleOutput.has_value())
		return;

	color = linalg::clamp(color * _scaleOutput.value(), 0.0f, 1.0f);
}


void InfiniteProcessing::setPowerLimit(float powerLimit)
{
	_powerLimit = std::clamp(powerLimit, 0.0f, 1.0f);

	if (_powerLimit.value() == 1.f)
		_powerLimit.reset();

	if (_log.size())
	{
		Info(_log, "--- POWER LIMIT (ENABLED: {:s}) ---", ((_powerLimit.has_value()) ? "true" : "false"));
		if (_powerLimit.has_value())
		{
			Info(_log, "LIMIT:   {:0.3f}", _powerLimit.value());
		}
	}
}

void InfiniteProcessing::applyPowerLimit(std::vector<linalg::vec<float, 3>>& nonlinearRgbColors) const
{
	if (!_powerLimit.has_value())
		return;

	float totalPower = 0.0f;
	for (auto it = nonlinearRgbColors.begin(); it != nonlinearRgbColors.end(); ++it)
		totalPower += linalg::sum(*it);

	const float allowedPower = (nonlinearRgbColors.size() * 3.f) * _powerLimit.value();

	if (totalPower > 0.0f && allowedPower < totalPower)
	{
		const float scale = allowedPower / totalPower;
		for (auto it = nonlinearRgbColors.begin(); it != nonlinearRgbColors.end(); ++it)
			*it *= scale;
	}
}

void InfiniteProcessing::setSpatialBlur(float strength)
{
	const float clamped = std::clamp(strength, 0.0f, 1.0f);
	if (clamped <= 0.001f)
		_spatialBlur.reset();
	else
		_spatialBlur = clamped;

	if (_log.size())
	{
		Info(_log, "--- SPATIAL BLUR (ENABLED: {:s}) ---", ((_spatialBlur.has_value()) ? "true" : "false"));
		if (_spatialBlur.has_value())
		{
			Info(_log, "STRENGTH: {:0.3f}", _spatialBlur.value());
		}
	}
}

void InfiniteProcessing::applySpatialBlur(std::vector<linalg::vec<float, 3>>& linearRgbColors)
{
	if (!_spatialBlur.has_value())
		return;

	const size_t n = linearRgbColors.size();
	if (n < 8)
		return;

	const float w = 0.20f * _spatialBlur.value();
	const float c = 1.0f - 2.0f * w;
	const bool hasTopology = (_blurLinkPrev.size() >= n && _blurLinkNext.size() >= n);

	_spatialScratch.resize(n);

	auto blurPass = [this, n, w, c, hasTopology](const std::vector<linalg::vec<float, 3>>& src, std::vector<linalg::vec<float, 3>>& dst) {
		if (!hasTopology)
		{
			dst[0] = src[n - 1] * w + src[0] * c + src[1] * w;
			for (size_t i = 1; i + 1 < n; ++i)
				dst[i] = src[i - 1] * w + src[i] * c + src[i + 1] * w;
			dst[n - 1] = src[n - 2] * w + src[n - 1] * c + src[0] * w;
			return;
		}
		for (size_t i = 0; i < n; ++i)
		{
			const size_t prev = (i == 0) ? (n - 1) : (i - 1);
			const size_t next = (i + 1 == n) ? 0 : (i + 1);
			const float wp = _blurLinkPrev[i] ? w : 0.0f;
			const float wn = _blurLinkNext[i] ? w : 0.0f;
			const float wc = 1.0f - wp - wn;
			dst[i] = src[prev] * wp + src[i] * wc + src[next] * wn;
		}
	};

	blurPass(linearRgbColors, _spatialScratch);
	blurPass(_spatialScratch, linearRgbColors);
}

void InfiniteProcessing::setEdgeGains(float topGain, float bottomGain, float leftGain, float rightGain)
{
	_topGain = std::clamp(topGain, 0.25f, 1.50f);
	_bottomGain = std::clamp(bottomGain, 0.25f, 1.50f);
	_leftGain = std::clamp(leftGain, 0.25f, 1.50f);
	_rightGain = std::clamp(rightGain, 0.25f, 1.50f);
	_hasEdgeGains = (std::fabs(_topGain - 1.0f) > 1e-3f
		|| std::fabs(_bottomGain - 1.0f) > 1e-3f
		|| std::fabs(_leftGain - 1.0f) > 1e-3f
		|| std::fabs(_rightGain - 1.0f) > 1e-3f);
	rebuildEdgeGains();

	if (_log.size())
	{
		Info(_log, "--- PER-EDGE LINEAR GAIN (ENABLED: {:s}) ---", (_hasEdgeGains ? "true" : "false"));
		if (_hasEdgeGains)
		{
			Info(_log, "TOP: {:0.2f}, BOTTOM: {:0.2f}, LEFT: {:0.2f}, RIGHT: {:0.2f}", _topGain, _bottomGain, _leftGain, _rightGain);
		}
	}
}

void InfiniteProcessing::setLedGeometry(const std::vector<LedString::Led>& leds)
{
	const size_t n = leds.size();
	_ledCenters.resize(n);
	for (size_t i = 0; i < n; ++i)
	{
		const float cx = static_cast<float>((leds[i].minX_frac + leds[i].maxX_frac) * 0.5);
		const float cy = static_cast<float>((leds[i].minY_frac + leds[i].maxY_frac) * 0.5);
		_ledCenters[i] = float2{ std::clamp(cx, 0.0f, 1.0f), std::clamp(cy, 0.0f, 1.0f) };
	}

	_blurLinkPrev.assign(n, 0);
	_blurLinkNext.assign(n, 0);
	if (n >= 2)
	{
		constexpr float MAX_ADJACENT_DIST2 = 0.18f * 0.18f;
		for (size_t i = 0; i < n; ++i)
		{
			const size_t prev = (i == 0) ? (n - 1) : (i - 1);
			const size_t next = (i + 1 == n) ? 0 : (i + 1);
			const float2 dp = _ledCenters[i] - _ledCenters[prev];
			const float2 dn = _ledCenters[i] - _ledCenters[next];
			if ((dp.x * dp.x + dp.y * dp.y) <= MAX_ADJACENT_DIST2)
				_blurLinkPrev[i] = 1;
			if ((dn.x * dn.x + dn.y * dn.y) <= MAX_ADJACENT_DIST2)
				_blurLinkNext[i] = 1;
		}
	}

	rebuildEdgeGains();
}

void InfiniteProcessing::rebuildEdgeGains()
{
	const size_t n = _ledCenters.size();
	if (!_hasEdgeGains || n == 0)
	{
		_edgeGains.clear();
		return;
	}

	auto smoothstep01 = [](float x) -> float {
		x = std::clamp(x, 0.0f, 1.0f);
		return x * x * (3.0f - 2.0f * x);
	};

	_edgeGains.resize(n);
	for (size_t i = 0; i < n; ++i)
	{
		const float cx = _ledCenters[i].x;
		const float cy = _ledCenters[i].y;
		const float wTop = smoothstep01(1.0f - cy / 0.25f);
		const float wBot = smoothstep01(1.0f - (1.0f - cy) / 0.25f);
		const float wLeft = smoothstep01(1.0f - cx / 0.25f);
		const float wRight = smoothstep01(1.0f - (1.0f - cx) / 0.25f);
		const float wSum = wTop + wBot + wLeft + wRight;
		if (wSum > 1e-5f)
		{
			_edgeGains[i] = (wTop * _topGain + wBot * _bottomGain + wLeft * _leftGain + wRight * _rightGain) / wSum;
		}
		else
		{
			_edgeGains[i] = 1.0f;
		}
	}
}

void InfiniteProcessing::setFlashGuard(float strength)
{
	const float clamped = std::clamp(strength, 0.0f, 1.0f);
	if (clamped <= 0.001f)
	{
		_flashGuard.reset();
		_flashLastTimestampMs = 0;
	}
	else
	{
		_flashGuard = clamped;
	}

	if (_log.size())
	{
		Info(_log, "--- FLASH GUARD (ENABLED: {:s}) ---", ((_flashGuard.has_value()) ? "true" : "false"));
		if (_flashGuard.has_value())
		{
			Info(_log, "STRENGTH: {:0.3f}", _flashGuard.value());
		}
	}
}

void InfiniteProcessing::applyFlashGuard(std::vector<linalg::vec<float, 3>>& linearRgbColors, int64_t nowMs)
{
	if (!_flashGuard.has_value() || linearRgbColors.empty())
		return;

	if (nowMs < 0)
		nowMs = InternalClock::now();

	float lumSum = 0.0f;
	for (const auto& color : linearRgbColors)
		lumSum += 0.2126f * color.x + 0.7152f * color.y + 0.0722f * color.z;
	const float frameLum = lumSum / static_cast<float>(linearRgbColors.size());

	if (_flashLastTimestampMs == 0 || nowMs < _flashLastTimestampMs || (nowMs - _flashLastTimestampMs) > 2000)
	{
		_adaptedLum = frameLum;
		_flashLastTimestampMs = nowMs;
		return;
	}

	const float dt = std::clamp(static_cast<float>(nowMs - _flashLastTimestampMs) * 0.001f, 0.001f, 0.25f);
	_flashLastTimestampMs = nowMs;

	const float g = _flashGuard.value();
	const float headroom = 0.25f - 0.13f * g;
	const float threshold = _adaptedLum + headroom;

	if (frameLum > threshold && frameLum > 1e-5f)
	{
		const float excess = frameLum - threshold;
		const float targetLum = threshold + excess / (1.0f + 3.0f * g * excess / std::max(0.05f, headroom));
		const float scale = std::clamp(targetLum / frameLum, 0.0f, 1.0f);
		for (auto& color : linearRgbColors)
			color *= scale;
	}

	constexpr float TAU_UP_SEC = 0.55f;
	constexpr float TAU_DOWN_SEC = 2.0f;
	const float tau = (frameLum > _adaptedLum) ? TAU_UP_SEC : TAU_DOWN_SEC;
	const float alpha = 1.0f - std::exp(-dt / tau);
	_adaptedLum += (frameLum - _adaptedLum) * alpha;
}

void InfiniteProcessing::setVibrance(float vibrance)
{
	const float clamped = std::clamp(vibrance, 0.0f, 1.0f);
	if (clamped <= 0.001f)
		_vibrance.reset();
	else
		_vibrance = clamped;

	if (_log.size())
	{
		Info(_log, "--- VIBRANCE (ENABLED: {:s}) ---", ((_vibrance.has_value()) ? "true" : "false"));
		if (_vibrance.has_value())
		{
			Info(_log, "STRENGTH: {:0.3f}", _vibrance.value());
		}
	}
}

void InfiniteProcessing::applyVibrance(linalg::vec<float, 3>& color) const
{
	if (!_vibrance.has_value())
		return;

	const float maxC = std::max({ color.x, color.y, color.z });
	if (maxC <= 1e-6f)
		return;

	const float minC = std::min({ color.x, color.y, color.z });
	const float sat = (maxC - minC) / maxC;
	const float invSat = 1.0f - sat;
	const float gain = 1.0f + _vibrance.value() * invSat * invSat;
	const float y = 0.2126f * color.x + 0.7152f * color.y + 0.0722f * color.z;
	const float3 luma{ y, y, y };
	const float3 delta = color - luma;
	// Hue- and luma-preserving chroma-safe gamut roll-off: cap gain along the constant-luma ray so
	// bright HDR highlights never hard-clip individual channels and skew hue (e.g., orange -> yellow).
	float maxGain = gain;
	for (int c = 0; c < 3; ++c)
	{
		if (delta[c] > 1e-6f)
			maxGain = std::min(maxGain, (1.0f - y) / delta[c]);
		else if (delta[c] < -1e-6f)
			maxGain = std::min(maxGain, y / (-delta[c]));
	}
	const float effectiveGain = std::max(1.0f, maxGain);
	color = linalg::clamp(luma + delta * effectiveGain, 0.0f, 1.0f);
}

void InfiniteProcessing::setBlackLevel(float blackLevel)
{
	const float clamped = std::clamp(blackLevel, 0.0f, 0.15f);
	if (clamped <= 0.0005f)
		_blackLevelLinear.reset();
	else
		_blackLevelLinear = srgbNonlinearToLinear(float3{ clamped, clamped, clamped }).x;

	if (_log.size())
	{
		Info(_log, "--- OLED BLACK GATE (ENABLED: {:s}) ---", ((_blackLevelLinear.has_value()) ? "true" : "false"));
		if (_blackLevelLinear.has_value())
		{
			Info(_log, "THRESHOLD (sRGB): {:0.3f} (linear: {:0.5f})", clamped, _blackLevelLinear.value());
		}
	}
}

void InfiniteProcessing::applyBlackLevel(linalg::vec<float, 3>& color) const
{
	if (!_blackLevelLinear.has_value())
		return;

	const float t = _blackLevelLinear.value();
	const float lo = 0.5f * t;
	const float hi = 1.5f * t;
	const float y = 0.2126f * color.x + 0.7152f * color.y + 0.0722f * color.z;
	const float maxC = std::max({ color.x, color.y, color.z });
	const float level = std::max(y, 0.5f * maxC);

	if (level <= lo)
	{
		color = float3{ 0.0f, 0.0f, 0.0f };
	}
	else if (level < hi)
	{
		const float u = (level - lo) / (hi - lo);
		const float smooth = u * u * (3.0f - 2.0f * u);
		color *= smooth;
	}
}

void InfiniteProcessing::setNoiseDeadband(float deadband)
{
	const float clamped = std::clamp(deadband, 0.0f, 0.05f);
	if (clamped <= 0.0005f)
	{
		_noiseDeadband.reset();
		_noisePrevLinear.clear();
		_noisePrevOklab.clear();
	}
	else
	{
		_noiseDeadband = clamped;
	}

	if (_log.size())
	{
		Info(_log, "--- OKLAB NOISE DEADBAND (ENABLED: {:s}) ---", ((_noiseDeadband.has_value()) ? "true" : "false"));
		if (_noiseDeadband.has_value())
		{
			Info(_log, "THRESHOLD (OKLab): {:0.4f}", _noiseDeadband.value());
		}
	}
}

void InfiniteProcessing::applyNoiseDeadband(std::vector<linalg::vec<float, 3>>& linearRgbColors)
{
	if (!_noiseDeadband.has_value() || linearRgbColors.empty())
		return;

	const size_t n = linearRgbColors.size();
	if (_noisePrevLinear.size() != n)
	{
		_noisePrevLinear = linearRgbColors;
		_noisePrevOklab.resize(n);
		for (size_t i = 0; i < n; ++i)
			_noisePrevOklab[i] = ColorSpaceMath::linear_rgb_to_oklab(linearRgbColors[i]);
		return;
	}

	const float span = 2.0f * _noiseDeadband.value();
	const float invSpan = 1.0f / span;
	for (size_t i = 0; i < n; ++i)
	{
		const float3 inLin = linearRgbColors[i];
		const float3 inLab = ColorSpaceMath::linear_rgb_to_oklab(inLin);
		const float dist = linalg::length(inLab - _noisePrevOklab[i]);
		if (dist >= span)
		{
			_noisePrevLinear[i] = inLin;
			_noisePrevOklab[i] = inLab;
		}
		else
		{
			const float t = dist * invSpan;
			const float alpha = t * t * (3.0f - 2.0f * t);
			const float3 outLin = linalg::lerp(_noisePrevLinear[i], inLin, alpha);
			const float3 outLab = linalg::lerp(_noisePrevOklab[i], inLab, alpha);
			_noisePrevLinear[i] = outLin;
			_noisePrevOklab[i] = outLab;
			linearRgbColors[i] = outLin;
		}
	}
}

std::shared_ptr<const CalibrationSnapshot> InfiniteProcessing::getColorspaceCalibrationSnapshot()
{
	return _colorCalibrationData.getSnapshot();
}

void InfiniteProcessing::test()
{
	// --- Funkcje pomocnicze dla testów ---
	auto print_vec = [](const linalg::vec<float, 3>& vec) -> std::string {
		std::stringstream ss;
		ss << std::fixed << std::setprecision(3)
			<< "{ R:" << vec.x << " G:" << vec.y << " B:" << vec.z << " }";
		return ss.str();
		};

	auto check_equal = [](const linalg::vec<float, 3>& a, const linalg::vec<float, 3>& b) -> bool {
		constexpr float epsilon = 0.008f;
		return (std::abs(a.x - b.x) < epsilon) &&
			(std::abs(a.y - b.y) < epsilon) &&
			(std::abs(a.z - b.z) < epsilon);
		};

	auto run_test = [&](const std::string& test_name,
		const linalg::vec<float, 3>& input,
		const std::function<void(InfiniteProcessing&)>& setup_func,
		const std::function<linalg::vec<float, 3>(InfiniteProcessing&, linalg::vec<float, 3>)>& run_func,
		const linalg::vec<float, 3>& expected)
		{
			std::cout << "--- TEST: " << test_name << " ---\n";
			InfiniteProcessing processor;
			setup_func(processor);
			linalg::vec<float, 3> actual = run_func(processor, input);
			bool passed = check_equal(expected, actual);

			std::cout << "  Wejscie:    " << print_vec(input) << "\n";
			std::cout << "  Oczekiwano: " << print_vec(expected) << "\n";
			std::cout << "  Otrzymano:  " << print_vec(actual) << "\n";
			std::cout << "  Wynik:      " << (passed ? "PASS v" : "FAIL x") << "\n\n";
		};

	std::cout << "========================================\n";
	std::cout << "   Uruchamiam testy InfiniteProcessing \n";
	std::cout << "========================================\n\n";


	// ####################################################################
	// ###                    TESTY JEDNOSTKOWE                         ###
	// ####################################################################
	std::cout << "----------------------------------------\n";
	std::cout << "         TESTY JEDNOSTKOWE\n";
	std::cout << "----------------------------------------\n\n";

	run_test("sRGB -> Linear", { 0.5f, 0.5f, 0.5f },
		[](auto& ) {},
		[](auto& p, auto c) { return p.srgbNonlinearToLinear(c); },
		{ 0.214f, 0.214f, 0.214f }
	);

	run_test("Linear -> sRGB", { 0.214f, 0.214f, 0.214f },
		[](auto& ) {},
		[](auto& p, auto c) { return p.srgbLinearToNonlinear(c); },
		{ 0.5f, 0.5f, 0.5f }
	);

	run_test("User Gamma (1.5)", { 0.708f, 0.332f, 0.1f },
		[](auto& p) { p.generateUserGamma(1.5f); },
		[](auto& p, auto c) { p.applyUserGamma(c); return c; },
		{ 0.596f, 0.191f, 0.032f }
	);

	run_test("Apply Temperature (Cold)", { 0.8f, 0.5f, 0.2f },
		[](auto& p) { p.setTemperature(TemperaturePreset::Cold, {}); },
		[](auto& p, auto c) { p.applyTemperature(c); return c; },
		{ 0.720f, 0.475f, 0.200f }
	);

	run_test("Brightness & Saturation", { 1.0f, 0.5f, 0.0f },
		[](auto& p) { p.setBrightnessAndSaturation(0.8f, 1.2f); },
		[](auto& p, auto c) { p.applyBrightnessAndSaturation(c); return c; },
		{ 0.800f, 0.400f, 0.000f }
	);

	run_test("Calibrate (Matrix)", { 1.0f, 0.5f, 0.0f },
		[](auto& p) { p.generateColorspace(true, { 0,0,255 }, { 0,255,0 }, { 255,0,0 }); },
		[](auto& p, auto c) { p.calibrateColorInColorspace(p.getColorspaceCalibrationSnapshot(), c); return c; },
		{ 0.0f, 0.5f, 1.0f }
	);

	run_test("Calibrate (LUT)", { 1.0f, 0.0f, 0.0f },
		[](auto& p) { p.generateColorspace(false, { 250, 5, 5 }); },
		[](auto& p, auto c) { p.calibrateColorInColorspace(p.getColorspaceCalibrationSnapshot(), c); return c; },
		{ 0.980f, 0.020f, 0.020f }
	);

	// ####################################################################
	// ###                    TESTY INTEGRACYJNE                        ###
	// ####################################################################
	std::cout << "----------------------------------------\n";
	std::cout << "         TESTY INTEGRACYJNE (PIPELINE)\n";
	std::cout << "----------------------------------------\n\n";

	auto run_full_pipeline = [](InfiniteProcessing& p, linalg::vec<float, 3> color) {
		color = InfiniteProcessing::srgbNonlinearToLinear(color);
		p.calibrateColorInColorspace(p.getColorspaceCalibrationSnapshot(), color);
		p.applyTemperature(color);
		p.applyBrightnessAndSaturation(color);
		color = InfiniteProcessing::srgbLinearToNonlinear(color);
		p.applyUserGamma(color);
		return color;
		};

	run_test("Pipeline - Oryginalny", { 0.8f, 0.4f, 0.1f },
		[](auto& p) {
			p.generateColorspace(true, { 240, 10, 10 }, { 10, 240, 10 }, { 10, 10, 240 });
			p.setTemperature(TemperaturePreset::Warm, {});
			p.setBrightnessAndSaturation(0.8f, 1.2f);
			p.generateUserGamma(1.5f);
		},
		run_full_pipeline,
		{ 0.595f, 0.191f, 0.000f }
	);

	run_test("Pipeline - Zimny Obraz", { 0.6f, 0.6f, 0.6f },
		[](auto& p) {
			p.setTemperature(TemperaturePreset::Cold, {});
			p.setBrightnessAndSaturation(0.7f, 1.0f);
			p.generateUserGamma(1.1f);
		},
		run_full_pipeline,
		{ 0.451f, 0.464f, 0.476f }
	);

	run_test("Pipeline - Wysoki Kontrast", { 0.9f, 0.2f, 0.2f },
		[](auto& p) {
			p.generateColorspace(true, { 255, 10, 10 }, { 10, 255, 10 }, { 10, 10, 255 });
			p.setBrightnessAndSaturation(1.1f, 1.4f);
		},
		run_full_pipeline,
		{ 0.940f, 0.000f, 0.000f }
	);

	run_test("Pipeline - Brak Operacji", { 0.7f, 0.5f, 0.3f },
		[](auto& ) {},
		run_full_pipeline,
		{ 0.7f, 0.5f, 0.3f }
	);

	// ####################################################################
	// ###              DODATKOWE TESTY INTEGRACYJNE                    ###
	// ####################################################################
	std::cout << "----------------------------------------\n";
	std::cout << "         DODATKOWE TESTY (PIPELINE)\n";
	std::cout << "----------------------------------------\n\n";

	run_test("Pipeline - Inwersja Matrix", { 0.8f, 0.5f, 0.2f },
		[](auto& p) {
			p.generateColorspace(true, { 0, 255, 0 }, { 0, 0, 255 }, { 255, 0, 0 });
		},
		run_full_pipeline,
		{ 0.500f, 0.200f, 0.800f }
	);

	run_test("Pipeline - Efekt Sepii (LUT)", { 0.7f, 0.7f, 0.7f },
		[](auto& p) {
			p.generateColorspace(false,
				{ 112, 66, 20 }, { 112, 66, 20 }, { 112, 66, 20 }, {}, {}, {},
				{ 255, 240, 192 }
				);
			p.setBrightnessAndSaturation(1.0f, 0.8f);
		},
		run_full_pipeline,
		{ 0.556f, 0.492f, 0.401f }
	);

	run_test("Pipeline - Wzmocnienie Zieleni", { 0.4f, 0.8f, 0.4f },
		[](auto& p) {
			p.generateColorspace(true, { 235, 0, 0 }, { 0, 255, 0 }, { 0, 0, 235 });
			p.setTemperature(TemperaturePreset::Warm, {});
		},
		run_full_pipeline,
		{ 0.385f, 0.775f, 0.356f }
	);

	run_test("Pipeline - Pastelowe Kolory (LUT)", { 1.0f, 0.0f, 1.0f },
		[](auto& p) {
			p.generateColorspace(false,
				{ 255, 128, 128 }, { 128, 255, 128 }, { 128, 128, 255 }, {},
				{ 255, 128, 255 }
				);
			p.generateUserGamma(0.9f);
		},
		run_full_pipeline,
		{ 1.0f, 0.760f, 1.0f }
	);


	ColorRgb target_black = { 10, 20, 15 };
	ColorRgb target_white = { 240, 235, 245 };
	ColorRgb target_red = { 220,  50,  60 };
	ColorRgb target_green = { 60,  210,  50 };
	ColorRgb target_blue = { 50,  60, 220 };
	ColorRgb target_cyan = { 50, 220, 215 };
	ColorRgb target_magenta = { 220,  60, 220 };
	ColorRgb target_yellow = { 220, 210,  60 };

	std::list<std::pair<linalg::vec<float, 3>, linalg::vec<float, 3>>> testPoints = {
		std::make_pair(linalg::vec<float,3>{0.0f, 0.0f, 0.0f}, linalg::vec<float,3>{0.0392156862745098f, 0.0784313725490196f, 0.058823529411764705f}),
		std::make_pair(linalg::vec<float,3>{1.0f, 0.0f, 0.0f}, linalg::vec<float,3>{0.8627450980392157f, 0.19607843137254902f, 0.23529411764705882f}),
		std::make_pair(linalg::vec<float,3>{0.0f, 1.0f, 0.0f}, linalg::vec<float,3>{0.23529411764705882f, 0.8235294117647058f, 0.19607843137254904f}),
		std::make_pair(linalg::vec<float,3>{0.0f, 0.0f, 1.0f}, linalg::vec<float,3>{0.19607843137254902f, 0.23529411764705882f, 0.8627450980392157f}),
		std::make_pair(linalg::vec<float,3>{0.0f, 1.0f, 1.0f}, linalg::vec<float,3>{0.19607843137254902f, 0.8627450980392157f, 0.8431372549019607f}),
		std::make_pair(linalg::vec<float,3>{1.0f, 0.0f, 1.0f}, linalg::vec<float,3>{0.8627450980392157f, 0.23529411764705882f, 0.8627450980392157f}),
		std::make_pair(linalg::vec<float,3>{1.0f, 1.0f, 0.0f}, linalg::vec<float,3>{0.8627450980392157f, 0.8235294117647058f, 0.23529411764705882f}),
		std::make_pair(linalg::vec<float,3>{1.0f, 1.0f, 1.0f}, linalg::vec<float,3>{0.9411764705882353f, 0.9215686274509804f, 0.9607843137254903f}),
		std::make_pair(linalg::vec<float,3>{0.3f, 0.3f, 0.3f}, linalg::vec<float,3>{0.35015686274509805f, 0.3573137254901961f, 0.35864705882352943f}),
		std::make_pair(linalg::vec<float,3>{0.7f, 0.7f, 0.7f}, linalg::vec<float,3>{0.6878823529411764f, 0.6797450980392157f, 0.6980196078431372f}),
		std::make_pair(linalg::vec<float,3>{0.1f, 0.4f, 0.8f}, linalg::vec<float,3>{0.25113725490196076f, 0.4676078431372549f, 0.7128627450980393f}),
		std::make_pair(linalg::vec<float,3>{0.8f, 0.4f, 0.1f}, linalg::vec<float,3>{0.7178039215686275f, 0.44015686274509797f, 0.27913725490196073f}),
		std::make_pair(linalg::vec<float,3>{0.4f, 0.2f, 0.7f}, linalg::vec<float,3>{0.4459607843137255f, 0.33537254901960784f, 0.6515294117647058f}),
		std::make_pair(linalg::vec<float,3>{0.4f, 0.7f, 0.2f}, linalg::vec<float,3>{0.45772549019607844f, 0.6294901960784313f, 0.32603921568627453f}),
		std::make_pair(linalg::vec<float,3>{0.2f, 0.6f, 0.4f}, linalg::vec<float,3>{0.3143529411764706f, 0.5684705882352942f, 0.4420392156862745f}),
		std::make_pair(linalg::vec<float,3>{0.6f, 0.3f, 0.9f}, linalg::vec<float,3>{0.6048627450980392f, 0.42584313725490197f, 0.8083529411764706f})
	};
	
	for(const auto& t : testPoints)
	{
		run_test("Pipeline - Niezalezna Weryfikacja Kalibracji RGBCMYK", t.first,
			[=](auto& p) {
				p.generateColorspace(false,
					target_red, target_green, target_blue,
					target_cyan, target_magenta, target_yellow,
					target_white, target_black);
			},
			[](auto& p, auto c) { p.calibrateColorInColorspace(p.getColorspaceCalibrationSnapshot(), c); return c; },
			t.second
		);
	}

	std::cout << "========================================\n";
	std::cout << "              Koniec testów\n";
	std::cout << "========================================\n";
}

