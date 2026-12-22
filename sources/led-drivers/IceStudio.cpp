#include <led-drivers/IceStudio.h>
#include <QJsonArray>
#include <QJsonDocument>
#include <QFile>
#include <QSaveFile>
#include <cmath>

namespace {
	const QStringList modes = {"base", "sdr", "hdr10", "dolby", "hlg", "game"};

	bool number(QJsonValue value, double lo, double hi)
	{
		return value.isDouble() && value.toDouble() >= lo && value.toDouble() <= hi;
	}

	IceTuning tuning(const QJsonObject& obj)
	{
		const auto white = obj["white"].toArray();
		return {float(obj["threshold"].toDouble()), float(obj["intensity"].toDouble()),
			{float(white[0].toDouble()), float(white[1].toDouble()), float(white[2].toDouble())},
			float(obj["reserve"].toDouble()), obj["shadows"].toInt(), obj["adaptive"].toBool()};
	}
}

IceStudio::IceStudio(const QJsonObject& device, const QString& path) : _path(path)
{
	QJsonArray white;
	for (auto channel : {"red", "green", "blue"})
		white.append(std::clamp(device[QStringLiteral("ice_white_temperatur_") + channel].toDouble(1), 0., 1.));
	QJsonObject common{{"white", white}, {"intensity", std::clamp(device["ice_white_led_intensity"].toDouble(1.8), .5, 5.)},
		{"threshold", std::clamp(device["ice_white_mixer_threshold"].toDouble(), 0., 1.)}};
	_balance = device["ice_white_balance"].toBool();
	QJsonObject enhanced = common;
	enhanced["reserve"] = 0;
	enhanced["shadows"] = device["stabilizeNearBlack"].toBool() ? 1 : 0;
	QJsonObject profiles;
	for (const auto& key : modes)
		profiles[key] = QJsonObject{{"standard", common}, {"enhanced", enhanced}};
	_defaults = {{"version", 1}, {"engine", "enhanced"}, {"mode", "auto"}, {"profiles", profiles}};
	_saved = _defaults;
	QFile file(path);
	if (file.open(QIODevice::ReadOnly) && file.size() <= 32768)
	{
		auto data = QJsonDocument::fromJson(file.readAll()).object();
		if (valid(data["saved"].toObject())) _saved = data["saved"].toObject();
		if (valid(data["undo"].toObject())) _undo = data["undo"].toObject();
	}
	publish();
	_device = _pending;
}

bool IceStudio::valid(const QJsonObject& bank)
{
	const auto profiles = bank["profiles"].toObject();
	const auto mode = bank["mode"].toString();
	if (bank.size() != 4 || bank["version"].toInt() != 1 || profiles.size() != modes.size() ||
		(mode != "auto" && !modes.contains(mode)) ||
		(bank["engine"] != "standard" && bank["engine"] != "enhanced")) return false;
	for (const auto& key : modes)
	{
		const auto pair = profiles[key].toObject();
		if (pair.size() != 2) return false;
		for (const QString& engine : {QStringLiteral("standard"), QStringLiteral("enhanced")})
		{
			const auto e = pair[engine].toObject();
			const bool enhanced = engine == "enhanced";
			const bool adaptive = enhanced && e.contains("adaptive");
			if (adaptive && !e["adaptive"].isBool()) return false;
			if (e.size() != (enhanced ? 5 + int(adaptive) : 3) || !number(e["threshold"], 0, 1) || !number(e["intensity"], .5, 5)) return false;
			if (enhanced && (!number(e["reserve"], 0, 1) || !number(e["shadows"], 0, 2) || e["shadows"].toInt(-1) < 0)) return false;
			const auto white = e["white"].toArray();
			if (white.size() != 3) return false;
			for (const auto& value : white) if (!number(value, 0, 1)) return false;
		}
	}
	return true;
}

QString IceStudio::profile(const QJsonObject& bank) const
{
	const auto mode = bank["mode"].toString();
	return mode == "auto" ? _source : mode;
}

IceSelection IceStudio::selection(const QJsonObject& bank) const
{
	const auto pair = bank["profiles"].toObject()[profile(bank)].toObject();
	IceSelection result{tuning(pair["standard"].toObject()), tuning(pair["enhanced"].toObject()), bank["engine"] == "standard"};
	result.standard.balance = result.enhanced.balance = _balance;
	return result;
}

void IceStudio::publish()
{
	auto next = _pending;
	next.saved = selection(_saved);
	next.testing = !_trial.isEmpty();
	next.started = _trialStart;
	if (next.testing) next.trial = selection(_trial);
	++next.revision;
	std::lock_guard lock(_mutex);
	_pending = next;
	_sample.serial = 0;
}

void IceStudio::setSource(int range, bool game)
{
	const auto next = modes.at(game ? 5 : (range >= 1 && range <= 4 ? range : 0));
	if (_source == next) return;
	_source = next;
	publish();
}

bool IceStudio::persist(const QJsonObject& bank)
{
	const auto data = QJsonDocument(QJsonObject{{"saved", bank}, {"undo", _saved}}).toJson(QJsonDocument::Compact);
	QSaveFile file(_path);
	if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) return false;
	_undo = _saved;
	_saved = bank;
	return true;
}

QJsonObject IceStudio::command(const QJsonObject& request, bool readOnly)
{
	const auto action = request["action"].toString("read");
	const auto now = FrameIntervals::now();
	if (!_trial.isEmpty() && !_pending.live(now))
	{
		_trial = {};
		publish();
	}
	if (action == "try" || action == "save" || action == "undo")
	{
		const auto text = request["bank"].toString();
		if (text.size() > 16384) return {};
		const auto bank = action == "undo" ? _undo : QJsonDocument::fromJson(text.toUtf8()).object();
		if (!valid(bank) || request["revision"].toInt(-1) != _pending.revision) return {};
		if (action == "try")
		{
			_trial = bank;
			_trialStart = now;
		}
		else
		{
			if (readOnly || !persist(bank)) return {};
			_trial = {};
		}
		publish();
	}
	else if (action == "restore")
	{
		_trial = {};
		publish();
	}
	else if (action != "read" && action != "compare") return {};

	const auto& bank = _trial.isEmpty() ? _saved : _trial;
	QJsonObject result{{"revision", _pending.revision}, {"source", _source}, {"profile", profile(bank)},
		{"engine", bank["engine"]}, {"undo", !_undo.isEmpty()}, {"readOnly", readOnly},
		{"remaining", _trial.isEmpty() ? 0 : int(30000 - (now - _pending.started))}};
	if (action == "compare") result["sample"] = sample();
	else
	{
		result["bank"] = bank;
		result["defaults"] = _defaults;
	}
	return result;
}

const IcePair::Frame& IceStudio::render(const std::vector<linalg::aliases::float3>& colors, int interval, IcePair::Order order)
{
	{
		std::unique_lock lock(_mutex, std::try_to_lock);
		if (lock) _device = _pending;
	}
	const auto now = FrameIntervals::now();
	if (now - _lastRender > 100) _pair.resetAdaptive();
	_lastRender = now;
	_using = _device.live(now) ? _device.trial : _device.saved;
	_order = order;
	++_sequence;
	// Keep the inactive temporal engine warm between adjacent polls. A
	// disconnected viewer can never leave a second render loop running.
	const auto requested = _requested.load(std::memory_order_relaxed);
	_compare = colors.size() <= 1024 && requested && now - requested < 400;
	return _pair.render(colors, _using, interval, order, _compare);
}

void IceStudio::Variation::record(const IcePair::Frame& frame, bool reset)
{
	if (reset)
	{
		whiteSteps.assign(frame.size()/4, 0);
		darkFlips.assign(frame.size()/4, 0);
	}
	else for (size_t i = 0; i < frame.size(); i += 4)
	{
		whiteSteps[i/4] += std::abs(int(frame[i+3]) - int(last[i+3]));
		bool dark = true, flipped = false;
		for (size_t j = i; j < i+4; ++j)
		{
			dark &= std::max(frame[j], last[j]) < 514;
			flipped |= (frame[j] + 128) / 257 != (last[j] + 128) / 257;
		}
		darkFlips[i/4] += dark && flipped;
	}
	last = frame;
}

void IceStudio::submitted()
{
	if (!_compare) return;
	const bool reset = _lastRevision != _device.revision || _sequence != _lastSequence + 1 ||
		_a.last.size() != _pair.standard().size();
	_a.record(_pair.standard(), reset);
	_b.record(_pair.enhanced(), reset);
	_transitions = reset ? 0 : _transitions + 1;
	_lastRevision = _device.revision;
	_lastSequence = _sequence;
	std::unique_lock lock(_mutex, std::try_to_lock);
	const auto now = FrameIntervals::now();
	if (!lock || (_sample.serial && now - _sample.time < 60) || _device.revision != _pending.revision || (_device.testing && !_device.live(now))) return;
	_sample.a = _pair.standard();
	_sample.b = _pair.enhanced();
	_sample.totals[0] = _a.whiteSteps;
	_sample.totals[1] = _a.darkFlips;
	_sample.totals[2] = _b.whiteSteps;
	_sample.totals[3] = _b.darkFlips;
	_sample.transitions = _transitions;
	_sample.order = _order;
	_sample.time = now;
	_sample.serial = _sequence;
	_sample.revision = _device.revision;
}

QJsonObject IceStudio::sample()
{
	std::unique_lock lock(_mutex);
	_requested.store(FrameIntervals::now(), std::memory_order_relaxed);
	const auto age = FrameIntervals::now() - _sample.time;
	if (!_sample.serial || age > 500 || _sample.revision != _pending.revision) return {};
	const auto data = _sample;
	lock.unlock();

	const auto order = LedString::colorOrderToString(data.order);
	const int r = order.indexOf('r'), g = order.indexOf('g'), b = order.indexOf('b');
	if (order.size() != 3 || std::min({r,g,b}) < 0) return {};
	auto channels = [&](const IcePair::Frame& frame) {
		QJsonArray result;
		for (size_t i = 0; i < frame.size(); i += 4)
			for (int c : {r,g,b,3}) result.append(int(frame[i+c]));
		return result;
	};
	QJsonArray totals;
	for (const auto& counters : data.totals)
	{
		QJsonArray values;
		for (uint32_t value : counters) values.append(double(value));
		totals.append(values);
	}
	return {{"totals", totals}, {"transitions", double(data.transitions)}, {"serial", double(data.serial)}, {"timeMs", double(data.time)}, {"ageMs", int(age)},
		{"standard", channels(data.a)}, {"enhanced", channels(data.b)}};
}
