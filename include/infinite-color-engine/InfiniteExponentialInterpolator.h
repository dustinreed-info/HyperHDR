#pragma once

#ifndef PCH_ENABLED
#include <QJsonDocument>
#include <QMutex>
#include <QVector>

#include <vector>
#endif

#include <infinite-color-engine/InfiniteInterpolator.h>
#include <linalg.h>

class InfiniteExponentialInterpolator : public InfiniteInterpolator
{
public:
	explicit InfiniteExponentialInterpolator(float motionResponse = 0.5f);

	void setTargetColors(std::vector<linalg::aliases::float3>&& new_rgb_targets, long long startTimeMs, bool debug = false) override;
	void updateCurrentColors(long long currentTimeMs, float minBrightness) override;
	SharedOutputColors getCurrentColors(float minBrightness = 0.f) override;
	void resetState() override;

	void setTransitionDuration(float durationMs) override;
	void setSceneCutBoost(float boost) override;
	void setPerceptualSpace(bool enabled) override;

	void resetToColors(std::vector<linalg::aliases::float3>&& colors, float startTimeMs);
	static void test();
private:
	std::vector<linalg::aliases::float3> _currentColorsRGB;
	std::vector<linalg::aliases::float3> _targetColorsRGB;
	std::vector<linalg::aliases::float3> _exactTargetRGB;
	std::optional<std::vector<linalg::aliases::float3>> _cachedOutputRGB;

	std::vector<float> _motion;
	float _motionResponse;
	float _initialDuration = 150.0f;
	float _tau  = 150.0f;
	long long _startAnimationTimeMs = 0;
	long long _targetTime = 0;
	long long _lastUpdate = 0;
	float _sceneCutBoost = 0.5f;
	bool _perceptualSpace = true;
};
