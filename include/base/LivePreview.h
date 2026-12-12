#pragma once

#include <QJsonObject>
#include <QVector>
#include <image/Image.h>
#include <image/ColorRgb.h>
#include <chrono>
#include <mutex>
#include <optional>

// Only one reference to an unsent source image per viewer. No socket or
// browser activity can block the capture thread.
struct PreviewFrame
{
	Image<ColorRgb> image;
	QVector<ColorRgb> mapped;
	QJsonObject metadata;
	qint64 arrived;
	static qint64 now()
	{
		using namespace std::chrono;
		return duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count();
	}
};

struct LivePreview
{
	int rate = 0;
	int generation = 0;
	bool combined = false;
	QString overlay;
	std::mutex mutex;
	std::optional<PreviewFrame> latest;
};
