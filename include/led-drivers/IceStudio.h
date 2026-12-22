#pragma once

#include <led-drivers/IcePair.h>
#include <utils/FrameIntervals.h>
#include <QJsonObject>
#include <QString>
#include <mutex>
#include <atomic>

// Profile management runs on the instance thread. The device thread consumes
// fixed-size settings and only copies a successful pair when a viewer asks.
class IceStudio
{
public:
	IceStudio(const QJsonObject& device, const QString& path);
	void setSource(int range, bool game);
	QJsonObject command(const QJsonObject& request, bool readOnly);
	const IcePair::Frame& render(const std::vector<linalg::aliases::float3>& colors, int interval, IcePair::Order order);
	void submitted();
	const IceTuning& active() const { return _using.useStandard ? _using.standard : _using.enhanced; }

private:
	// Count every submitted transition while comparing, even when the
	// browser only requests a small fraction of the underlying samples.
	struct Variation {
		IcePair::Frame last;
		std::vector<uint32_t> whiteSteps, darkFlips;
		void record(const IcePair::Frame& frame, bool reset);
	};
	struct Snapshot {
		IcePair::Frame a, b;
		std::array<std::vector<uint32_t>, 4> totals;
		uint32_t transitions = 0;
		IcePair::Order order;
		uint32_t time = 0, serial = 0;
		int revision = 0;
	};
	struct Controls {
		IceSelection saved, trial;
		int revision = 0;
		bool testing = false;
		uint32_t started = 0;
		bool live(uint32_t now) const { return testing && now - started < 30000; }
	};
	static bool valid(const QJsonObject& bank);
	IceSelection selection(const QJsonObject& bank) const;
	QString profile(const QJsonObject& bank) const;
	bool persist(const QJsonObject& bank);
	void publish();
	QJsonObject sample();

	QString _path, _source = "base";
	QJsonObject _defaults, _saved, _undo, _trial;
	bool _balance = false;
	std::mutex _mutex;
	Controls _pending, _device;
	Snapshot _sample;
	std::atomic<uint32_t> _requested{0};
	uint32_t _trialStart = 0;
	// Only accessed by the driver.
	IceSelection _using;
	IcePair _pair;
	IcePair::Order _order;
	bool _compare = false;
	uint32_t _lastRender = 0;
	uint32_t _sequence = 0, _lastSequence = 0, _transitions = 0;
	int _lastRevision = -1;
	Variation _a, _b;
};
