/* InfiniteExponentialInterpolator.cpp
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

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <limits>
#include <tuple>
#include <vector>
#endif

#include <infinite-color-engine/InfiniteExponentialInterpolator.h>
#include <infinite-color-engine/ColorSpace.h>

using namespace linalg::aliases;

InfiniteExponentialInterpolator::InfiniteExponentialInterpolator(float motionResponse)
	: _motionResponse(std::clamp(motionResponse, 0.0f, 1.0f))
{
}

void InfiniteExponentialInterpolator::setTransitionDuration(float durationMs)
{
	_initialDuration = std::max(1.0f, durationMs);
	_tau = _initialDuration;
}

void InfiniteExponentialInterpolator::setSceneCutBoost(float boost)
{
	_sceneCutBoost = std::clamp(boost, 0.0f, 1.0f);
}

void InfiniteExponentialInterpolator::setPerceptualSpace(bool enabled)
{
	if (_perceptualSpace != enabled)
	{
		_perceptualSpace = enabled;
		resetState();
	}
}

void InfiniteExponentialInterpolator::resetToColors(std::vector<float3>&& colors, float startTimeMs)
{
	_currentColorsRGB.clear();
	setTargetColors(std::move(colors), startTimeMs);
}

void InfiniteExponentialInterpolator::setTargetColors(std::vector<float3>&& new_rgb_targets, long long startTimeMs, bool debug)
{
	if (new_rgb_targets.empty())
		return;

	if (debug)
	{
		printf(" | time: %.0f | tau: %.0f |\n", _initialDuration, _tau);
	}

	_exactTargetRGB = new_rgb_targets;
	if (_perceptualSpace)
	{
		for (auto& c : new_rgb_targets)
			c = ColorSpaceMath::srgb_to_oklab(c);
	}

	if (_currentColorsRGB.size() != new_rgb_targets.size() || _targetColorsRGB.size() != new_rgb_targets.size())
	{
		_lastUpdate = startTimeMs;
		_motion.assign(new_rgb_targets.size(), 0.0f);
		_currentColorsRGB = new_rgb_targets;
		_targetColorsRGB = std::move(new_rgb_targets);
		_isAnimationComplete = true;
	}
	else
	{
		// Require two consecutive targets on the same side of the current
		// output. A one-frame specular flash, reversal or noise around a
		// stationary color must not get the extra acceleration.
		const bool consecutive = startTimeMs > _startAnimationTimeMs && startTimeMs - _startAnimationTimeMs <= 100;
		if (consecutive && _motionResponse > 0.0f)
		{
			const float low = _perceptualSpace ? 0.08f : 0.12f;
			const float high = _perceptualSpace ? 0.28f : 0.40f;
			const float invSpan = 1.0f / (high * high - low * low);
			for (size_t i = 0; i < _motion.size(); ++i)
			{
				const float3 prev = _targetColorsRGB[i] - _currentColorsRGB[i];
				const float3 next = new_rgb_targets[i] - _currentColorsRGB[i];
				const float evidence = std::min({ linalg::dot(prev, next), linalg::length2(prev), linalg::length2(next) });
				const float t = std::clamp((evidence - low * low) * invSpan, 0.0f, 1.0f);
				_motion[i] = _motionResponse * t * t * (3.0f - 2.0f * t);
			}
		}
		else
			std::fill(_motion.begin(), _motion.end(), 0.0f);

		if (_sceneCutBoost > 0.001f && _targetColorsRGB.size() >= 4)
		{
			const size_t n = _targetColorsRGB.size();
			size_t bigJumpCount = 0;
			float sumJump = 0.0f;
			float oldLumSum = 0.0f;
			float newLumSum = 0.0f;
			const float jumpThresh = _perceptualSpace ? 0.22f : 0.45f;
			const float avgJumpThresh = _perceptualSpace ? 0.20f : 0.40f;
			for (size_t i = 0; i < n; ++i)
			{
				const float3 d = linalg::abs(new_rgb_targets[i] - _targetColorsRGB[i]);
				const float jump = d.x + d.y + d.z;
				if (jump >= jumpThresh)
					++bigJumpCount;
				sumJump += jump;
				if (_perceptualSpace)
				{
					oldLumSum += _targetColorsRGB[i].x;
					newLumSum += new_rgb_targets[i].x;
				}
				else
				{
					oldLumSum += 0.2126f * _targetColorsRGB[i].x + 0.7152f * _targetColorsRGB[i].y + 0.0722f * _targetColorsRGB[i].z;
					newLumSum += 0.2126f * new_rgb_targets[i].x + 0.7152f * new_rgb_targets[i].y + 0.0722f * new_rgb_targets[i].z;
				}
			}
			const float invN = 1.0f / static_cast<float>(n);
			if (static_cast<float>(bigJumpCount) * invN >= 0.45f && sumJump * invN >= avgJumpThresh)
			{
				const bool cutToDark = (oldLumSum * invN > 0.25f) && (newLumSum * invN < 0.06f);
				const float snap = std::clamp((cutToDark ? 0.70f : 0.55f) * _sceneCutBoost, 0.0f, 0.90f);
				for (size_t i = 0; i < n; ++i)
				{
					_currentColorsRGB[i] = linalg::lerp(_currentColorsRGB[i], new_rgb_targets[i], snap);
				}
			}
		}

		_targetColorsRGB = std::move(new_rgb_targets);
		_isAnimationComplete = false;
	}

	_startAnimationTimeMs = startTimeMs;
	_targetTime = startTimeMs + _initialDuration;
	_cachedOutputRGB.reset();
}

void InfiniteExponentialInterpolator::resetState() {
	_isAnimationComplete = true;
	_lastUpdate = 0;
	_currentColorsRGB.clear();
	_motion.clear();
	_targetColorsRGB.clear();
	_exactTargetRGB.clear();
	_cachedOutputRGB.reset();
}

void InfiniteExponentialInterpolator::updateCurrentColors(long long currentTimeMs, float /*minBrightness*/)
{
	if (_isAnimationComplete)
	{
		_lastUpdate = currentTimeMs;
		return;
	}

	float dt = std::clamp(static_cast<float>(currentTimeMs - _lastUpdate), 0.001f, 500.0f);
	float kOrg = std::min(std::max(1.0f - std::exp(-dt / _tau), 0.0001f), 1.0f);
	_lastUpdate = currentTimeMs;

	float4 aspectK = float4{
	std::min(std::pow(kOrg, 1.0f),   1.0f), // aspectK[0] = kMin
	std::min(std::pow(kOrg, 0.9f),   1.0f), // aspectK[1] = kMid
	std::min(std::pow(kOrg, 0.75f),  1.0f), // aspectK[2] = kAbove
	std::min(std::pow(kOrg, 0.6f),   1.0f)  // aspectK[3] = kMax
	};

	float3 limits = float3(16.0f, 32.0f, 60.0f) / 255.0f;
	// limits[0] = 16/255  => stary limitMin
	// limits[1] = 32/255  => stary limitMid
	// limits[2] = 60/255  => stary limitMax

	// Two additional exponential steps at full response. Using elapsed
	// time here keeps acceleration bounded through delayed output ticks.
	const float extra = kOrg * (2.0f - kOrg);
	auto computeChannelVec = [&](float3& cur, const float3& diff, float motion) -> bool {
		constexpr float FINISH_COMPONENT_THRESHOLD = 0.0013732906f / 10.f;

		float val = linalg::maxelem(linalg::abs(diff));

		if (val < FINISH_COMPONENT_THRESHOLD)
		{
			cur += diff; // cur + diff = target
			return false; // kolor już osiągnął target
		}
		else
		{
			int idx = (val < limits[0]) ? 3 :   // limitMin (16)     => używa kMax
				(val < limits[1]) ? 2 :         // limitMid (32)     => używa kAbove
				(val < limits[2]) ? 1 :         // limitMax (60)     => używa kMid
				0;                              // powyżej limitMax  => używa kMin

			const float gain = aspectK[idx] + (1.0f - aspectK[idx]) * extra * motion;
			const float3 minLimits = _perceptualSpace ? float3{ 0.0f, -0.5f, -0.5f } : float3{ 0.0f, 0.0f, 0.0f };
			const float3 maxLimits = _perceptualSpace ? float3{ 1.0f,  0.5f,  0.5f } : float3{ 1.0f, 1.0f, 1.0f };
			for (int i = 0; i < 3; ++i)
			{
				cur[i] = std::clamp(cur[i] + gain * diff[i], minLimits[i], maxLimits[i]);
			}
			return true;
		}
		};

	_isAnimationComplete = true;

	for (size_t i = 0; i < _currentColorsRGB.size(); ++i)
	{
		auto& current = _currentColorsRGB[i];
		if (computeChannelVec(current, _targetColorsRGB[i] - current, _motion[i]))
			_isAnimationComplete = false;
	}

	_cachedOutputRGB.reset();
}


SharedOutputColors InfiniteExponentialInterpolator::getCurrentColors(float minBrightness)
{
	if (!_perceptualSpace)
	{
		return std::make_shared<std::vector<linalg::vec<float, 3>>>(_currentColorsRGB);
	}

	if (!_cachedOutputRGB.has_value())
	{
		if (_isAnimationComplete && _exactTargetRGB.size() == _currentColorsRGB.size())
		{
			_cachedOutputRGB = _exactTargetRGB;
		}
		else
		{
			std::vector<float3> tmp(_currentColorsRGB.size());
			std::transform(
				_currentColorsRGB.begin(),
				_currentColorsRGB.end(),
				tmp.begin(),
				[minBrightness](const float3& lab) {
					return linalg::clamp(ColorSpaceMath::oklab_to_srgb(lab), minBrightness, 1.0f);
				}
			);
			_cachedOutputRGB = std::move(tmp);
		}
	}
	return std::make_shared<std::vector<linalg::vec<float, 3>>>(_cachedOutputRGB.value());
}

void InfiniteExponentialInterpolator::test()
{
	using TestTuple = std::tuple<std::string, float3, float3, float3, float3>;

	auto run_test_lambda = [](InfiniteExponentialInterpolator& interpolator, const TestTuple& test) {
		const auto& name = std::get<0>(test);
		const auto& start_A = std::get<1>(test);
		const auto& interrupt_C = std::get<2>(test);
		const auto& interrupt_D = std::get<3>(test);
		const auto& final_B = std::get<4>(test);

		std::cout << "\n--- TEST: " << name << " ---\n";
		std::cout << "--------------------------------------------------\n";

		float base_duration = 150.0f;
		float time_offset = 0.0f;

		interpolator.resetToColors({ start_A }, 0);
		interpolator.setTransitionDuration(base_duration);
		interpolator.setTargetColors({ interrupt_C }, time_offset);

		bool retargeted_to_D = false;
		bool retargeted_to_B = false;

		for (float time_ms = 0; time_ms <= 300; time_ms += 10)
		{
			if (time_ms >= 80 && !retargeted_to_D)
			{
				std::cout << "--- ZMIANA CELU 1 @ " << time_ms << "ms (-> D) ---\n";
				interpolator.setTargetColors({ interrupt_D }, time_ms);
				retargeted_to_D = true;
			}
			if (time_ms >= 130 && !retargeted_to_B)
			{
				std::cout << "--- ZMIANA CELU 2 @ " << time_ms << "ms (-> B) ---\n";
				interpolator.setTargetColors({ final_B }, time_ms);
				retargeted_to_B = true;
			}

			interpolator.updateCurrentColors(time_ms, 0.f);

			auto temp_color = interpolator.getCurrentColors();
			const auto& current_color = *(temp_color);

			if (current_color.empty()) continue;

			std::cout << std::setw(4) << static_cast<int>(time_ms) << "ms: { R: "
				<< std::fixed << std::setprecision(3) << current_color[0].x
				<< ", G: " << current_color[0].y
				<< ", B: " << current_color[0].z << " }\n";
		}
		std::cout << "--------------------------------------------------\n";
		};

	InfiniteExponentialInterpolator interpolator;

	std::vector<TestTuple> test_cases = {
		{"Czarny -> Ciemny Nieb. -> Jasny Żółty -> Biały", {0,0,0}, {0.1f, 0.1f, 0.4f}, {0.9f, 0.9f, 0.2f}, {1,1,1}},
		{"Czerwony -> Żółty -> Cyjan -> Niebieski", {1,0,0}, {1,1,0}, {0,1,1}, {0,0,1}},
		{"Niebieski -> Zielony -> Czerwony -> Złoty", {0,0,1}, {0,1,0}, {1,0,0}, {1,1,0}},
		{"Magenta -> Cyjan -> Żółty -> Zielony", {1,0,1}, {0,1,1}, {1,1,0}, {0,1,0}},
		{"Cyjan -> Żółty -> Magenta -> Czerwony", {0,1,1}, {1,1,0}, {1,0,1}, {1,0,0}},
		{"Niebieski (50%) -> Czerwony -> Zielony -> Złoty (50%)", {0.25f, 0.25f, 0.75f}, {1,0,0}, {0,1,0}, {0.75f, 0.75f, 0.25f}},
		{"Magenta (50%) -> Niebieski -> Czerwony -> Zielony (50%)", {0.75f, 0.25f, 0.75f}, {0,0,1}, {1,0,0}, {0.25f, 0.75f, 0.25f}},
		{"Niebieski (25%) -> Szary -> Jasny Szary -> Złoty (25%)", {0.0f, 0.0f, 0.25f}, {0.2f,0.2f,0.2f}, {0.8f,0.8f,0.8f}, {0.25f, 0.25f, 0.0f}},
		{"Magenta (25%) -> Ciemny Cyjan -> Jasny Żółty -> Zielony (25%)", {0.25f, 0.0f, 0.25f}, {0.0f,0.2f,0.2f}, {0.8f,0.8f,0.0f}, {0.0f, 0.25f, 0.0f}},
		{"Cyjan (25%) -> Fiolet -> Pomarańcz -> Czerwony (25%)", {0.0f, 0.25f, 0.25f}, {0.5f,0.0f,0.5f}, {1.0f,0.5f,0.0f}, {0.25f, 0.0f, 0.0f}},
		{"Ciemny Nieb. -> Biały -> Czarny -> Jasny Żółty", {0,0,0.5f}, {1,1,1}, {0,0,0}, {1,1,0.8f}},
		{"Jasny Czerw. -> Ciemny Nieb. -> Jasny Zielony -> Ciemny Cyjan", {1,0,0}, {0,0,0.2f}, {0.5f,1.0f,0.5f}, {0.1f, 0.4f, 0.4f}},
		{"Zielony -> Fiolet -> Cyjan -> Czerwony", {0,1,0}, {0.5f,0,1.0f}, {0,1,1}, {1,0,0}},
		{"Zielony -> Żółty -> Niebieski -> Magenta", {0,1,0}, {1,1,0}, {0,0,1}, {1,0,1}},
		{"Biały -> Czerwony -> Zielony -> Niebieski", {1,1,1}, {1,0,0}, {0,1,0}, {0,0,1}},
		{"Zielony -> Cyjan -> Czerwony -> Niebieski", {0,1,0}, {0,1,1}, {1,0,0}, {0,0,1}}
	};

	for (size_t i = 0; i < test_cases.size(); ++i)
	{
		run_test_lambda(interpolator, test_cases[i]);
	}
}
