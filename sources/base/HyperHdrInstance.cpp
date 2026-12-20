/* HyperHdrInstance.cpp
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

#include <utils/AndroidCapture.h>
#ifndef PCH_ENABLED
	#include <QString>
	#include <QStringList>
	#include <QThread>
	#include <QPair>

	#include <exception>
	#include <sstream>	
#endif
#include <QMetaMethod>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QTimer>

#include <HyperhdrConfig.h>
#include <base/HyperHdrInstance.h>
#include <base/TwinklyTree.h>
#include <base/LivePreview.h>
#include <base/StripDiagnostics.h>
#include <base/ImageToLedManager.h>
#include <utils/GlobalSignals.h>
#include <led-drivers/LedDeviceWrapper.h>
#include <infinite-color-engine/InfiniteSmoothing.h>
#include <effects/EffectEngine.h>
#include <base/InstanceConfig.h>
#include <base/VideoControl.h>
#include <base/SystemControl.h>
#include <base/GrabberWrapper.h>
#include <base/RawUdpServer.h>
#include <base/ComponentController.h>
#include <base/Muxer.h>
#include <base/SoundCapture.h>
#include <base/SystemWrapper.h>
#include <base/GrabberHelper.h>
#include <utils/Logger.h>
#include <infinite-color-engine/InfiniteProcessing.h>
#include <infinite-color-engine/CoreInfiniteEngine.h>
#include <infinite-color-engine/ColorSpace.h>

std::atomic<bool> HyperHdrInstance::_signalTerminate(false);
std::atomic<int>  HyperHdrInstance::_totalRunningCount(0);

HyperHdrInstance::HyperHdrInstance(quint8 instance, bool disableOnStartup, QString name, QString rootPath)
	: QObject()
	, _instIndex(instance)
	, _icePath(rootPath + QString("/ice-profiles-%1.json").arg(instance))
	, _bootEffect(QTime::currentTime().addSecs(5))
	, _ledString()
	, _instanceConfig(nullptr)
	, _componentController(nullptr)
	, _imageProcessor(nullptr)
	, _muxer(nullptr)
	, _ledDeviceWrapper(nullptr)
	, _infinite(nullptr)
	, _effectEngine(nullptr)
	, _videoControl(nullptr)
	, _systemControl(nullptr)
	, _rawUdpServer(nullptr)
	, _log("")
	, _hwLedCount()
	, _ledGridSize()
	, _currentLedColors()
	, _name((name.isEmpty()) ? QString("INSTANCE%1").arg(instance) : name)
	, _disableOnStartup(disableOnStartup)
{
	_totalRunningCount++;
}

HyperHdrInstance::~HyperHdrInstance()
{
	Info(_log, "Stopping and releasing components of a HyperHDR instance...");

	disconnect(GlobalSignals::getInstance(), nullptr, this, nullptr);
	_tree.reset();
	disconnect(this, nullptr, nullptr, nullptr);

	if (_muxer != nullptr)
		clear(-1, true);

	Info(_log, "[ 1/9] Releasing HyperHDR{:d}->UdpServer...", _instIndex);
	_rawUdpServer = nullptr;
	Info(_log, "[ 2/9] Releasing HyperHDR{:d}->VideoControl...", _instIndex);
	_videoControl = nullptr;
	Info(_log, "[ 3/9] Releasing HyperHDR{:d}->SystemControl...", _instIndex);
	_systemControl = nullptr;
	Info(_log, "[ 4/9] Releasing HyperHDR{:d}->EffectEngine...", _instIndex);
	_effectEngine = nullptr;
	Info(_log, "[ 5/9] Releasing HyperHDR{:d}->InstanceConfiguration...", _instIndex);
	_instanceConfig = nullptr;
	Info(_log, "[ 6/9] Releasing HyperHDR{:d}->LED driver wrapper...", _instIndex);
	_ledDeviceWrapper = nullptr;
	Info(_log, "[ 7/9] Releasing HyperHDR{:d}->InfiniteColorEngine...", _instIndex);
	_infinite = nullptr;
	Info(_log, "[ 8/9] Releasing HyperHDR{:d}->ComponentController...", _instIndex);
	_componentController = nullptr;
	Info(_log, "[ 9/9] Releasing HyperHDR{:d}->Muxer...", _instIndex);
	_muxer = nullptr;

	_totalRunningCount--;

	Warning(_log, "The instance has been released succesfully [left: {:d}]", (int)_totalRunningCount);
}

void HyperHdrInstance::start()
{
	_log = QString("HYPERHDR%1").arg(_instIndex);

	if (_signalTerminate)
	{
		Warning(_log, "Signal terminate detected. Skipping start of the instance");
		return;
	}

	Info(_log, "Starting the instance");

	_instanceConfig = std::make_unique<InstanceConfig>(false, _instIndex, this);
	_componentController = std::make_unique<ComponentController>(this, _disableOnStartup);
	connect(_componentController.get(), &ComponentController::SignalComponentStateChanged, this, &HyperHdrInstance::SignalComponentStateChanged);
	_ledString = LedString::createLedString(getSetting(settings::type::LEDS).array(), LedString::createColorOrder(getSetting(settings::type::DEVICE).object()));
	_muxer = std::make_unique<Muxer>(_instIndex, static_cast<int>(_ledString.leds().size()), this);
	_imageProcessor = std::make_unique<ImageToLedManager>(_ledString, this);
	connect(_muxer.get(), &Muxer::SignalPrioritiesChanged, this, &HyperHdrInstance::SignalPrioritiesChanged);
	connect(_muxer.get(), &Muxer::SignalVisiblePriorityChanged, this, &HyperHdrInstance::SignalVisiblePriorityChanged);
	connect(_muxer.get(), &Muxer::SignalVisibleComponentChanged, this, &HyperHdrInstance::SignalVisibleComponentChanged);
	_infinite = std::make_unique<CoreInfiniteEngine>(this);
	_infinite->setLedGeometry(_ledString.leds());
	_ledGridSize = LedString::getLedLayoutGridSize(getSetting(settings::type::LEDS).array());
	_currentLedColors = QVector<ColorRgb>(_ledString.leds().size(), ColorRgb::BLACK);
	_lastLinearLedColors.clear();
	_currentLedColorsDirty = false;
	

	connect(_instanceConfig.get(), &InstanceConfig::SignalInstanceSettingsChanged, this, &HyperHdrInstance::SignalInstanceSettingsChanged);

	// handle hwLedCount
	_hwLedCount = qMax(getSetting(settings::type::DEVICE).object()["hardwareLedCount"].toInt(1), getLedCount());

	connect(this, &HyperHdrInstance::SignalVisiblePriorityChanged, this, &HyperHdrInstance::update);
	connect(this, &HyperHdrInstance::SignalVisiblePriorityChanged, this, &HyperHdrInstance::handlePriorityChangedLedDevice);
	connect(this, &HyperHdrInstance::SignalVisibleComponentChanged, this, &HyperHdrInstance::handleVisibleComponentChanged);

	// listen for settings updates of this instance (LEDS & COLOR)
	connect(_instanceConfig.get(), &InstanceConfig::SignalInstanceSettingsChanged, this, &HyperHdrInstance::handleSettingsUpdate);

	// initialize LED-devices
	QJsonObject ledDevice = getSetting(settings::type::DEVICE).object();
	_tree = TwinklyTree::create(TwinklyTree::takeSettings(ledDevice));
	_primaryDevice = ledDevice;
	ledDevice["currentLedCount"] = _hwLedCount; // Inject led count info
	

	_ledDeviceWrapper = std::make_unique<LedDeviceWrapper>(this);
	connect(this, &HyperHdrInstance::SignalRequestComponent, _ledDeviceWrapper.get(), &LedDeviceWrapper::handleComponentState);
	// On Android the controller and web server start before permission to share.
	// The first active muxer source will initialize the LED driver through enable().
#ifdef __ANDROID__
	const bool waitForSource = true;
#else
	const bool waitForSource = _disableOnStartup;
#endif
	_ledDeviceWrapper->createLedDevice(ledDevice, _infinite->getSuggestedInterval(), _infinite->getAntiFlickeringFilterState(), waitForSource);

	// AI: below section was generated by an AI
	connect(this, &HyperHdrInstance::SignalVisiblePriorityChanged, this, [this]() {
		if (_tree) _tree->clear();
	});
	connect(this, &HyperHdrInstance::SignalRequestComponent, this, [this](hyperhdr::Components component, bool enabled) {
		if (_tree && component == hyperhdr::COMP_LEDDEVICE && !enabled) _tree->clear();
	});
	// AI: end

	// create the effect engine; needs to be initialized after smoothing!
	_effectEngine = std::make_unique<EffectEngine>(this);
	connect(this, &HyperHdrInstance::SignalVisiblePriorityChanged, _effectEngine.get(), &EffectEngine::visiblePriorityChanged);

	// create the Daemon capture interface
	_videoControl = std::make_unique<VideoControl>(this);

	_systemControl = std::make_unique<SystemControl>(this);

	connect(this, &HyperHdrInstance::SignalVisiblePriorityChanged, this, &HyperHdrInstance::refreshIceSource);

	// forwards global signals to the corresponding slots
	connect(GlobalSignals::getInstance(), &GlobalSignals::SignalClearGlobalInput, this, &HyperHdrInstance::clear);
	connect(GlobalSignals::getInstance(), &GlobalSignals::SignalSetGlobalColor, this, &HyperHdrInstance::signalSetGlobalColorHandler);
	connect(GlobalSignals::getInstance(), &GlobalSignals::SignalCaptureSample, this, [this](int priority, const QJsonObject& sample) {
		if (sample.isEmpty()) {
			_captureSamples.remove(priority);
			if (_framePriority == priority) _framePriority = -1;
			if (priority == getCurrentPriority()) _ledDeviceWrapper->setIceSource({});
			return;
		}
		auto& entry = _captureSamples[priority];
		entry.data = sample;
		entry.age.start();
		if (priority == getCurrentPriority() && getCurrentPriorityActiveComponent() == hyperhdr::COMP_FLATBUFSERVER)
			_ledDeviceWrapper->setIceSource(sample);
	});
	connect(GlobalSignals::getInstance(), &GlobalSignals::SignalSetGlobalImage, this, &HyperHdrInstance::signalSetGlobalImageHandler);

	// if there is no startup / background effect and no sending capture interface we probably want to push once BLACK (as PrioMuxer won't emit a priority change)
	update();

	_rawUdpServer = std::make_unique<RawUdpServer>(this, getSetting(settings::type::RAWUDPSERVER));
	connect(this, &HyperHdrInstance::SignalInstanceSettingsChanged, _rawUdpServer.get(), &RawUdpServer::handleSettingsUpdate);

	// handle background effect
	QUEUE_CALL_2(this, handleSettingsUpdate,
		settings::type, settings::type::BGEFFECT,
		QJsonDocument, getSetting(settings::type::BGEFFECT));

	emit GlobalSignals::getInstance()->SignalRequestComponent(hyperhdr::Components::COMP_HDR, _instIndex, true);

	// instance initiated, enter thread event loop
	emit SignalInstanceJustStarted();

	if (_disableOnStartup)
	{
		_componentController->setNewComponentState(hyperhdr::COMP_ALL, false);
		Warning(_log, "The user has disabled LEDs auto-start in the configuration (interface: 'General' tab)");
	}

	// exit
	Info(_log, "The instance is running");
}


void HyperHdrInstance::handleSettingsUpdate(settings::type type, const QJsonDocument& config)
{

	//	std::cout << config.toJson().toStdString() << std::endl;

	if (type == settings::type::LEDS)
	{
		const QJsonArray leds = config.array();

		// ledstring, img processor, muxer, ledGridSize (effect-engine image based effects), _ledBuffer and ByteOrder of ledstring
		_ledString = LedString::createLedString(leds, LedString::createColorOrder(getSetting(settings::type::DEVICE).object()));
		_imageProcessor->setLedString(_ledString);
		_infinite->setLedGeometry(_ledString.leds());
		_ledGridSize = LedString::getLedLayoutGridSize(leds);

		QVector<ColorRgb> color(_ledString.leds().size(), ColorRgb{ 0,0,0 });
		_currentLedColors = color;
		_lastLinearLedColors.clear();
		_currentLedColorsDirty = false;

		// handle hwLedCount update
		_hwLedCount = qMax(getSetting(settings::type::DEVICE).object()["hardwareLedCount"].toInt(1), getLedCount());
	}
	else if (type == settings::type::DEVICE)
	{
		QJsonObject dev = config.object();

		// handle hwLedCount update
		_hwLedCount = qMax(dev["hardwareLedCount"].toInt(1), getLedCount());

		// AI: below section was generated by an AI
		// A tree-only edit must not cycle power or reinitialize the WLED driver.
		// Compare stored fields before injecting the derived count. During a
		// combined save the layout can arrive after the device notification.
		const auto tree = TwinklyTree::takeSettings(dev);
		if (_tree) _tree->configure(tree);
		else _tree = TwinklyTree::create(tree);
		if (dev.value("type")=="wled" && _primaryDevice == dev) return;
		_primaryDevice = dev;
		// AI: end
		dev["currentLedCount"] = _hwLedCount; // Inject led count info
		bool waitForSource = false;
#ifdef __ANDROID__
		waitForSource = getCurrentPriority() == Muxer::LOWEST_PRIORITY;
#endif
		_ledDeviceWrapper->createLedDevice(dev, _infinite->getSuggestedInterval(), _infinite->getAntiFlickeringFilterState(), waitForSource);
		refreshIceSource();
	}
	else if (type == settings::type::BGEFFECT || type == settings::type::FGEFFECT)
	{
		bool isBootEffect = (type == settings::type::FGEFFECT);
		int effectPriority = (isBootEffect) ? 0 : 254;

		if (isBootEffect)
		{
			if (QTime::currentTime() < _bootEffect)
				_bootEffect = QTime::currentTime();
			else
				return;
		}
		else
			clear(effectPriority);

		const QJsonObject& effectObject = config.object();

		if (effectObject["enable"].toBool(true))
		{
			const char* effectDesc = (isBootEffect) ? "Boot effect" : "Background effect";
			const QString effectType = effectObject["type"].toString("effect");
			const QString effectAnimation = effectObject["effect"].toString("Rainbow swirl fast");
			const QJsonValue effectColors = effectObject["color"];
			int effectDuration = (isBootEffect) ? effectObject["duration_ms"].toInt(3000) : -1;

			if (isBootEffect && effectDuration <= 0)
			{
				effectDuration = 3000;
				Warning(_log, "Boot effect duration 'infinity' is forbidden, set to default value {:d} ms", effectDuration);
			}

			if (effectType.contains("color"))
			{
				const QJsonArray& COLORS = effectColors.toArray();

				if (COLORS.size() < 3)
					return;

				QVector<ColorRgb> colors = {
					ColorRgb { (uint8_t)(COLORS[0].toInt(0)), (uint8_t)(COLORS[1].toInt(0)), (uint8_t)(COLORS[2].toInt(0))}
				};

				setColor(effectPriority, colors, effectDuration);
				Info(_log, "{:s}: color set to [{:d}, {:d}, {:d}]", effectDesc, colors[0].red, colors[0].green, colors[0].blue);
			}
			else
			{
				int result = setEffect(effectAnimation, effectPriority, effectDuration);
				Info(_log, "{:s}: animation set to '{:s}' [{:s}]", effectDesc, (effectAnimation), ((result == 0) ? "started" : "failed"));
			}
		}
	}

	if (type == settings::type::DEVICE || type == settings::type::LEDS)
		update();
}

void HyperHdrInstance::signalTerminateTriggered()
{
	_signalTerminate = true;
	LedDevice::signalTerminateTriggered();
}

bool HyperHdrInstance::isTerminated()
{
	return _signalTerminate;
}

int HyperHdrInstance::getTotalRunningCount()
{
	return _totalRunningCount;
}

QJsonDocument HyperHdrInstance::getSetting(settings::type type) const
{
	return _instanceConfig->getSetting(type);
}

void HyperHdrInstance::setSetting(settings::type type, QString config)
{
	return _instanceConfig->saveSetting(type, config);
}

bool HyperHdrInstance::saveSettings(const QJsonObject& config, bool correct)
{
	return _instanceConfig->saveSettings(config, correct);
}

void HyperHdrInstance::saveCalibration(QString saveData)
{
	_instanceConfig->saveSetting(settings::type::VIDEODETECTION, saveData);
}

void HyperHdrInstance::setSmoothing(int time)
{
	QJsonDocument tempDoc = getSetting(settings::type::SMOOTHING);
	if (tempDoc.isObject())
	{
		QJsonObject tempSettings = tempDoc.object();
		if (time >= 25)
		{
			tempSettings["time_ms"] = QJsonValue(time);
			if (tempSettings["type"].toString() == "HybridInterpolator" && time <= 45)
			{
				tempSettings["stiffness"] = 350;
				tempSettings["damping"] = 38;
				tempSettings["y_limit"] = 0.06;
			}
		}
		tempDoc.setObject(tempSettings);
		emit SignalInstanceSettingsChanged(settings::type::SMOOTHING, tempDoc);
	}
}

// A snapshot never waits for the controller. Multiple dashboards share a
// single bounded request to the configured REST endpoint for this instance.
void HyperHdrInstance::pollController(const QString& host, const QString& poll)
{
	if (host != _controllerHost) {
		_controllerHost = host;
		_controllerPoll.invalidate();
		_controllerLegacy.invalidate();
		_stripLegacy.invalidate();
		_pollPending = false;
		_controllerAge.invalidate();
		_controllerSample = {};
	}
	if (poll == "off" || host.isEmpty()) {
		_pollPending = false;
		return;
	}
	if (_controllerBusy) return;
	// The browser's one-second timer can arrive a little early. Coalesce
	// near-deadline requests instead of leaving the next sample one poll old.
	const qint64 remaining = _controllerPoll.isValid() ? 950 - _controllerPoll.elapsed() : 0;
	if (remaining > 0) {
		if (!_pollPending && remaining <= 250) {
			_pollPending = true;
			QTimer::singleShot(int(remaining) + 1, Qt::PreciseTimer, this, [this, host, poll]() {
				if (!_pollPending || _controllerHost != host) return;
				_pollPending = false;
				pollController(host, poll);
			});
		}
		return;
	}
	_pollPending = false;
	const auto parts = host.split(':');
	const int port = parts.size() == 2 ? parts[1].toInt() : 80;
	if (parts.size() > 2 || port < 1 || port > 65535) return;
	QUrl url;
	url.setScheme("http");
	url.setHost(parts.first());
	url.setPort(port);
	// Older controllers reject /json/ddp. Use the next scheduled poll for
	// fallback so multiple clients cannot exceed the same request limit.
	const bool compact = poll != "info" && (!_controllerLegacy.isValid() || _controllerLegacy.elapsed() >= 60000);
	// An explicit strip request replaces the normal poll. Legacy receivers
	// can still provide DDP delivery counters without per-output snapshots.
	const bool detail = compact && poll == "strips";
	const bool strips = detail && (!_stripLegacy.isValid() || _stripLegacy.elapsed() >= 60000);
	url.setPath(strips ? "/json/strips" : compact ? "/json/ddp" : "/json/info");
	if (detail && !strips) url.setQuery("bins=1");
	if (!url.isValid() || url.host().isEmpty()) return;
	if (!_diagnosticsNetwork) _diagnosticsNetwork = new QNetworkAccessManager(this);
	QNetworkRequest request(url);
	request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
	_controllerPoll.start();
	_controllerBusy = true;
	auto* reply = _diagnosticsNetwork->get(request);
	reply->setReadBufferSize(32769);
	QTimer::singleShot(800, reply, [reply]() { if (reply->isRunning()) reply->abort(); });
	connect(reply, &QNetworkReply::finished, this, [this, reply, host, compact, detail, strips]() {
		_controllerBusy = false;
		reply->deleteLater();
		if (_controllerHost != host) return;
		const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
		if (compact && (code == 404 || code == 501))
		{
			if (strips) _stripLegacy.start();
			else _controllerLegacy.start();
		}
		if (reply->error() != QNetworkReply::NoError || code != 200 || reply->bytesAvailable() > 32768) return;
		const auto info = QJsonDocument::fromJson(reply->readAll()).object();
		if (strips)
		{
			if (!info["supported"].toBool()) _stripLegacy.start();
			else _stripLegacy.invalidate();
			// The first request arms the sampler. Keep the prior timing snapshot
			// until the renderer has submitted another frame.
			if (!info["buses"].isArray()) return;
		}
		if (!info["leds"].isObject() || !info["uptime"].isDouble() || (compact && !info["cacheAge"].isDouble())) {
			if (strips) _stripLegacy.start();
			else if (compact) _controllerLegacy.start();
			return;
		}
		if (compact) _controllerLegacy.invalidate();
		const int cacheAge = compact ? info["cacheAge"].toInt(-1) : 0;
		if (cacheAge < 0 || cacheAge > 3000) return;
		_controllerCacheAge = cacheAge;
		const auto ddp = info["ddp"].toObject();
		_controllerSample = {{"compact", compact}, {"uptime", info["uptime"]}, {"active", info["lm"].toString() == "DDP" && info["live"].toBool()}};
		if (detail)
		{
			const auto delivery = StripDiagnostics::delivery(ddp);
			if (!delivery.isEmpty()) _controllerSample["delivery"] = delivery;
			if (strips)
			{
				const auto outputs = StripDiagnostics::outputs(info);
				if (!outputs.isEmpty()) _controllerSample["strips"] = outputs;
			}
		}
		const auto fps = info["leds"].toObject().value("fps");
		if (fps.isDouble()) _controllerSample["fps"] = fps;
		for (const auto* key : {"rx", "drop", "maxgap", "push", "age", "lockMiss", "discard", "gaps", "lastGap",
			"longestGap", "recent50", "recent250", "recent1000", "bursts", "waitMax", "entryMiss"})
			if (ddp[key].isDouble()) _controllerSample[key] = ddp[key];
		for (const auto* stage : {"callback", "locked", "present"}) {
			const auto raw = ddp[stage].toObject();
			QJsonObject timing;
			for (const auto* key : {"n", "p95", "p99", "max", "maxAge", "peak", "peakAge", "over250", "over1000"})
				if (raw[key].isDouble() && raw[key].toDouble() >= 0 && raw[key].toDouble() <= UINT32_MAX)
					timing[key] = raw[key];
			if (!timing.isEmpty()) _controllerSample[stage] = timing;
		}
		if (ddp["fallback"].isBool()) _controllerSample["fallback"] = ddp["fallback"];
		const auto format = ddp["format"].toString();
		if (format == "RGB24" || format == "RGBW32" || format == "RGB48" || format == "RGBW64")
			_controllerSample["format"] = format;
		_controllerAge.start();
	});
}

// Called directly on the instance thread after processFrame and updateResult.
// The sampled ICE submission has its own clock and can precede this input.
void HyperHdrInstance::snapshotPreview(PreviewFrame& frame, const QString& overlay)
{
	auto& meta = frame.metadata;
	meta["capture"] = double(_receivedFrames);
#ifdef __ANDROID__
	// AI: below section was generated by an AI
	// Identify reconstructed edge colors in the live meter even during uninterrupted playback.
	meta["androidCapture"] = getCurrentPriority() == AndroidCapture::PRIORITY ? AndroidCapture::status.load() : 0;
	// AI: end
#endif
	const auto sample = _captureSamples.constFind(_framePriority);
	if (sample != _captureSamples.cend() && sample->age.elapsed() < 2000
		&& getCurrentPriorityActiveComponent() == hyperhdr::COMP_FLATBUFSERVER)
		meta["bufferFps"] = sample->data.value("bufferFps");
	meta["sent"] = _ledDeviceWrapper->outputStats().value("sent");
	if (overlay == "none") return;
	const auto map = samplingMap(overlay == "sampling");
	if (overlay == "sampling")
		meta["sampling"] = map;
	else if (!map.isEmpty())
		meta["crop"] = QJsonObject{{"width", map.value("width")}, {"height", map.value("height")},
			{"applied", map.value("applied")}};
	if (overlay == "output" || overlay == "white")
	{
		const auto mixed = rgbwPreview();
		meta["rgbw"] = true;
		for (auto it = mixed.constBegin(); it != mixed.constEnd(); ++it)
			meta[it.key()] = it.value();
	}
	else
	{
		syncCurrentLedColors();
		frame.mapped = _currentLedColors;
	}
}

void HyperHdrInstance::refreshIceSource()
{
	const auto it = _captureSamples.constFind(getCurrentPriority());
	_ledDeviceWrapper->setIceSource(it != _captureSamples.cend() && it->age.elapsed() < 2000 &&
		getCurrentPriorityActiveComponent() == hyperhdr::COMP_FLATBUFSERVER ? it->data : QJsonObject{});
}

QJsonObject HyperHdrInstance::iceCommand(QJsonObject request)
{
	return _ledDeviceWrapper ? _ledDeviceWrapper->iceCommand(request, getReadOnlyMode()) : QJsonObject{};
}

QJsonObject HyperHdrInstance::rgbwPreview() const
{
	return _ledDeviceWrapper ? _ledDeviceWrapper->rgbwPreview() : QJsonObject{};
}

QJsonObject HyperHdrInstance::samplingMap(bool diagnostics) const
{
	constexpr uint32_t staleMs = 2000;
	if (!_imageProcessor || !_receivedFrames || _framePriority != getCurrentPriority() || _arrivals.age() >= staleMs)
		return {};
	auto map = _imageProcessor->samplingMap();
	// Raw scans vary even when sampling geometry is cached. Attach them
	// on this frame, only for a viewer inspecting the sampling map.
	if (diagnostics && !map.isEmpty() && !map.value("unicolor").toBool())
	{
		const auto crop = _imageProcessor->cropStats();
		map["enabled"] = crop.value("enabled");
		map["detected"] = crop.value("detected");
		map["pending"] = crop.value("pending");
	}
	return map;
}

// AI: below section was generated by an AI
QJsonObject HyperHdrInstance::getTreePreview()
{
	return _tree ? _tree->preview() : QJsonObject{{"state","Disabled"}};
}
// AI: end

QJsonObject HyperHdrInstance::getAmbilight(QString poll)
{
	const int priority = getCurrentPriority();
	QJsonObject result{{"instance", int(_instIndex)}, {"priority", priority}};
#ifdef __ANDROID__
	result["androidCapture"] = AndroidCapture::status.load();
#endif
	if (poll == "strips") result["sampleClockUs"] = double(PreviewFrame::now());
	if (_framePriority == priority && _receivedFrames) {
		QJsonObject input{{"received", double(_receivedFrames)}, {"processed", double(_processedFrames)},
			{"age", double(_arrivals.age())}, {"gaps", double(_arrivals.gaps())},
			{"lastGap", double(_arrivals.lastGap())}, {"longestGap", double(_arrivals.longestGap())}};
		if (const auto peak = _arrivals.recentPeak(); peak.gap) {
			input["peak"] = double(peak.gap);
			input["peakAge"] = double(peak.age);
		}
		result["input"] = input;
		result["crop"] = _imageProcessor->cropStats();
		auto sample = _captureSamples.constFind(priority);
		if (sample != _captureSamples.cend() && getCurrentPriorityActiveComponent() == hyperhdr::COMP_FLATBUFSERVER) {
			QJsonObject capture = sample->data;
			capture["age"] = double(sample->age.elapsed());
			result["capture"] = capture;
		}
	}
	const auto device = getSetting(settings::type::DEVICE).object();
	const bool wled = device["type"].toString().toLower() == "wled";
	const QString host = wled ? device["host"].toString().trimmed() : QString{};
	pollController(host, poll);
	result["configured"] = !host.isEmpty();
	if (_tree) result["twinkly"] = _tree->status();
	if (!host.isEmpty() && device["useDdp"].toBool()) result["output"] = _ledDeviceWrapper->outputStats();
	if (_controllerAge.isValid()) {
		auto controller = _controllerSample;
		const auto elapsed = _controllerAge.elapsed();
		controller["sampleAge"] = double(elapsed + _controllerCacheAge);
		if (poll == "strips")
		{
			if (controller.contains("strips"))
			{
				auto outputs = controller["strips"].toObject();
				outputs["age"] = outputs["age"].toDouble() + double(elapsed);
				controller["strips"] = outputs;
			}
			else if (_stripLegacy.isValid() || _controllerLegacy.isValid()) controller["stripLegacy"] = true;
		}
		else
		{
			controller.remove("strips");
			controller.remove("delivery");
		}
		result["controller"] = controller;
	}
	return result;
}

QJsonObject HyperHdrInstance::getAverageColor()
{
	syncCurrentLedColors();
	QJsonObject ret;

	long red = 0, green = 0, blue = 0, count = 0;

	for (const ColorRgb& c : _currentLedColors)
	{
		red += c.red;
		green += c.green;
		blue += c.blue;

		count++;
	}

	if (!_ledDeviceWrapper->enabled())
	{
		red = green = blue = 0;
	}

	if (count > 0)
	{
		ret["red"] = static_cast<int>(red / count);
		ret["green"] = static_cast<int>(green / count);
		ret["blue"] = static_cast<int>(blue / count);
	}

	return ret;
}

unsigned HyperHdrInstance::addEffectConfig(unsigned id, int settlingTime_ms, double ledUpdateFrequency_hz, bool pause)
{
	return _infinite->addCustomSmoothingConfig(id, settlingTime_ms, ledUpdateFrequency_hz, pause);
}

int HyperHdrInstance::getLedCount() const
{
	return static_cast<int>(_ledString.leds().size());
}

bool HyperHdrInstance::getReadOnlyMode() const
{
	return _instanceConfig->isReadOnlyMode();
}

void HyperHdrInstance::setSourceAutoSelect(bool state)
{
	_muxer->setSourceAutoSelectEnabled(state);
}

bool HyperHdrInstance::setVisiblePriority(int priority)
{
	return _muxer->setPriority(priority);
}

bool HyperHdrInstance::sourceAutoSelectEnabled() const
{
	return _muxer->isSourceAutoSelectEnabled();
}

void HyperHdrInstance::setNewComponentState(hyperhdr::Components component, bool state)
{
	if (_componentController == nullptr || _muxer == nullptr)
		return;

	_componentController->setNewComponentState(component, state);

	if (hyperhdr::Components::COMP_LEDDEVICE == component && state)
	{
		QUEUE_CALL_2(this, handleSettingsUpdate,
			settings::type, settings::type::FGEFFECT,
			QJsonDocument, getSetting(settings::type::FGEFFECT));
	}

	if (hyperhdr::Components::COMP_LEDDEVICE == component)
	{
		emit GlobalSignals::getInstance()->SignalPerformanceStateChanged(state, hyperhdr::PerformanceReportType::LED, getInstanceIndex());

		emit SignalInstancePauseChanged(_instIndex, state);
	}
}

int HyperHdrInstance::isComponentEnabled(hyperhdr::Components comp) const
{
	return _componentController->isComponentEnabled(comp);
}

void HyperHdrInstance::registerInput(int priority, hyperhdr::Components component, const QString& origin, const QString& owner, unsigned smooth_cfg)
{
	_muxer->registerInput(priority, component, origin, ColorRgb::BLACK, smooth_cfg, owner);
}

bool HyperHdrInstance::setInputLeds(int priority, const QVector<ColorRgb>& ledColors, int timeout_ms, bool clearEffect)
{
	if (_muxer->setInput(priority, timeout_ms))
	{
		// clear effect if this call does not come from an effect
		if (clearEffect)
		{
			_effectEngine->channelCleared(priority);
		}

		// if this priority is visible, update immediately
		if (priority == _muxer->getCurrentPriority())
		{
			if (_currentLedColors.size() == ledColors.size())
			{
				_currentLedColors = ledColors;
				_currentLedColorsDirty = false;
			}
			else
				Warning(_log, "Discrepancy between the number of colors in the input ({:d}) and the current ones ({:d})",
					ledColors.size(), _currentLedColors.size());

			update();
		}

		return true;
	}
	return false;
}

void HyperHdrInstance::signalSetGlobalImageHandler(int priority, const Image<ColorRgb>& image, int timeout_ms, hyperhdr::Components origin, QString clientDescription)
{
	if (!_muxer->hasPriority(priority))
	{
		_muxer->registerInput(priority, origin, clientDescription);
	}

	setInputImage(priority, image, timeout_ms);
}

void HyperHdrInstance::setInputImage(int priority, const Image<ColorRgb>& image, int64_t timeout_ms, bool clearEffect)
{
	if (!_muxer->hasPriority(priority))
	{
		return;
	}

	bool isImage = image.width() > 1 && image.height() > 1;

	if (_muxer->setInput(priority, timeout_ms))
	{
		if (clearEffect)
		{
			_effectEngine->channelCleared(priority);
		}

		if (priority == _muxer->getCurrentPriority())
		{
			if (isImage)
			{
				if (_framePriority != priority) {
					_framePriority = priority;
					refreshIceSource();
					_receivedFrames = _processedFrames = 0;
					_arrivals.reset();
					_imageProcessor->resetInput();
				}
				++_receivedFrames;
				_arrivals.record();

				// Skip expensive per-pixel averaging and blackborder detection for
				// disabled instances with no active preview or color stream listeners.
				static const QMetaMethod rawColorsSignal = QMetaMethod::fromSignal(&HyperHdrInstance::SignalRawColorsChanged);
				static const QMetaMethod imageUpdatedSignal = QMetaMethod::fromSignal(&HyperHdrInstance::SignalInstanceImageUpdated);
				const bool hasConsumers = _ledDeviceWrapper->enabled()
					|| isSignalConnected(imageUpdatedSignal)
					|| isSignalConnected(rawColorsSignal);
				if (!hasConsumers)
					return;

				std::vector<linalg::aliases::float3> colors;
				_imageProcessor->processFrame(colors, image);
				if (!colors.empty()) ++_processedFrames;
#ifdef __ANDROID__
				if (!colors.empty() && _instIndex == 0 && priority == AndroidCapture::PRIORITY)
					++AndroidCapture::processed;
#endif

				if (!colors.empty())
				{
					updateResult(std::move(colors));
					emit SignalInstanceImageUpdated(image);
					// AI: below section was generated by an AI
					if (_tree && _ledDeviceWrapper->enabled())
						_tree->submit(image.rawMem(), image.width(), image.height(),
							_imageProcessor->cropStats().value("applied").toArray());
					// AI: end
				}
			}
			else
				update();
		}
	}
}

bool HyperHdrInstance::setInputInactive(quint8 priority)
{
	return _muxer->setInputInactive(priority);
}

void HyperHdrInstance::signalSetGlobalColorHandler(int priority, const QVector<ColorRgb>& ledColor, int timeout_ms, hyperhdr::Components /*origin*/, QString clientDescription)
{
	setColor(priority, ledColor, timeout_ms, clientDescription, true);
}

void HyperHdrInstance::setColor(int priority, const QVector<ColorRgb>& ledColors, int timeout_ms, const QString& origin, bool clearEffects)
{
	if (ledColors.empty())
		return;

	// clear effect if this call does not come from an effect
	if (clearEffects)
	{
		_effectEngine->channelCleared(priority);
	}

	if (getComponentForPriority(priority) != hyperhdr::COMP_COLOR)
	{
		clear(priority);
	}
	if (getCurrentPriority() == priority)
	{
		emit SignalColorIsSet(ledColors[0], timeout_ms);
	}
	// register color
	_muxer->registerInput(priority, hyperhdr::COMP_COLOR, origin, ledColors[0]);
	_muxer->setInput(priority, timeout_ms);
	update();
}

void HyperHdrInstance::updateAdjustments(const QJsonObject& config)
{
	auto oldConfig = _infinite->getCurrentProcessingConfig();

	auto newSettings = (oldConfig.size() == 1) ? oldConfig.first().toObject() : QJsonObject();

	if (newSettings.isEmpty())
		return;

	for (auto it = config.constBegin(); it != config.constEnd(); ++it)
	{
		newSettings[it.key()] = it.value();
	}

	// pack it
	QJsonArray newConfig;
	newConfig.append(newSettings);
	QJsonObject newObject;	
	newObject["channelAdjustment"] = newConfig;
	QJsonDocument newDoc(newObject);

	// send it
	emit SignalInstanceSettingsChanged(settings::type::COLOR, newDoc);
	emit SignalAdjustmentUpdated(newConfig);
	update();
}

bool HyperHdrInstance::clear(int priority, bool forceClearAll)
{
	bool isCleared = false;
	if (priority < 0)
	{
		_muxer->clearAll(forceClearAll);

		// send clearall signal to the effect engine
		_effectEngine->allChannelsCleared();
		isCleared = true;
	}
	else
	{
		// send clear signal to the effect engine
		// (outside the check so the effect gets cleared even when the effect is not sending colors)
		_effectEngine->channelCleared(priority);

		if (_muxer->clearInput(priority))
		{
			isCleared = true;
		}
	}
	return isCleared;
}

int HyperHdrInstance::getCurrentPriority() const
{
	return _muxer->getCurrentPriority();
}

bool HyperHdrInstance::hasPriority(int priority)
{
	return _muxer->hasPriority(priority);
}

hyperhdr::Components HyperHdrInstance::getComponentForPriority(int priority)
{
	return _muxer->getInputInfo(priority).componentId;
}

hyperhdr::Components HyperHdrInstance::getCurrentPriorityActiveComponent()
{
	return _muxer->getInputInfo(getCurrentPriority()).componentId;
}

std::list<EffectDefinition> HyperHdrInstance::getEffects() const
{
	return _effectEngine->getEffects();
}

QJsonObject HyperHdrInstance::getJsonConfig() const
{
	return _instanceConfig->getSettings();
}

int HyperHdrInstance::setEffect(const QString& effectName, int priority, int timeout, const QString& origin)
{
	if (_effectEngine != nullptr)
		return _effectEngine->runEffect(effectName, priority, timeout, origin);
	else
		return 0;
}

void HyperHdrInstance::setLedMappingType(int mappingType)
{
	_imageProcessor->setLedMappingType(mappingType);
}

void HyperHdrInstance::handleVisibleComponentChanged(hyperhdr::Components comp)
{
	_imageProcessor->setBlackbarDetectDisable((comp == hyperhdr::COMP_EFFECT));
	_infinite->setProcessingEnabled(comp != hyperhdr::COMP_COLOR);
}

void HyperHdrInstance::handlePriorityChangedLedDevice(const quint8& priority)
{
	if (_signalTerminate)
		return;

	int previousPriority = _muxer->getPreviousPriority();

	Info(_log, "New priority[{:d}], previous [{:d}]", priority, previousPriority);
	if (priority == Muxer::LOWEST_PRIORITY)
	{
		Warning(_log, "No source left -> switch LED-Device off");

		emit SignalRequestComponent(hyperhdr::COMP_LEDDEVICE, false);
		emit GlobalSignals::getInstance()->SignalPerformanceStateChanged(false, hyperhdr::PerformanceReportType::INSTANCE, getInstanceIndex());
	}
	else
	{
		if (previousPriority == Muxer::LOWEST_PRIORITY)
		{
			Info(_log, "New source available -> switch LED-Device on");
			if (!isComponentEnabled(hyperhdr::Components::COMP_ALL))
			{
				Warning(_log, "Components are disabled: ignoring switching LED-Device on");
			}
			else
			{
				emit SignalRequestComponent(hyperhdr::COMP_LEDDEVICE, true);
				emit GlobalSignals::getInstance()->SignalPerformanceStateChanged(true, hyperhdr::PerformanceReportType::INSTANCE, getInstanceIndex(), _name);
			}
		}
	}
}

void HyperHdrInstance::update()
{
	if (_signalTerminate)
		return;

	const Muxer::InputInfo& priorityInfo = _muxer->getInputInfo(_muxer->getCurrentPriority());
	std::vector<linalg::aliases::float3> linear255Color;
	if (priorityInfo.componentId == hyperhdr::Components::COMP_COLOR)
	{
		std::fill(_currentLedColors.begin(), _currentLedColors.end(), priorityInfo.staticColor);
		_currentLedColorsDirty = false;
		linear255Color.reserve(_currentLedColors.size());
		for (const ColorRgb& c : _currentLedColors)
		{
			linear255Color.push_back(InfiniteProcessing::srgbNonlinearToLinear(linalg::vec<uint8_t, 3>{ c.red, c.green, c.blue }) / 65535.0f);
		}
	}
	else if (_currentLedColorsDirty && !_lastLinearLedColors.empty())
	{
		linear255Color = _lastLinearLedColors;
	}
	else
	{
		linear255Color.reserve(_currentLedColors.size());
		for (const ColorRgb& c : _currentLedColors)
		{
			linear255Color.push_back(InfiniteProcessing::srgbNonlinearToLinear(linalg::vec<uint8_t, 3>{ c.red, c.green, c.blue }) / 65535.0f);
		}
	}

	_infinite->setCurrentSmoothingConfigParams(priorityInfo.smooth_cfg);

	updateResult(std::move(linear255Color));
}

void HyperHdrInstance::syncCurrentLedColors()
{
	if (!_currentLedColorsDirty)
		return;
	_currentLedColors.resize(static_cast<qsizetype>(_lastLinearLedColors.size()));
	for (size_t i = 0; i < _lastLinearLedColors.size(); ++i)
	{
		const auto temp = ColorSpaceMath::round_to_0_255<linalg::aliases::byte3>(InfiniteProcessing::srgbLinearToNonlinear(_lastLinearLedColors[i]) * 255.0f);
		_currentLedColors[static_cast<qsizetype>(i)] = ColorRgb(temp.x, temp.y, temp.z);
	}
	_currentLedColorsDirty = false;
}

void HyperHdrInstance::updateResult(std::vector<linalg::aliases::float3>&& _ledBuffer)
{
	// stats
	int64_t now = InternalClock::now();
	int64_t diff = now - _computeStats.statBegin;
	int64_t prevToken = _computeStats.token;

	if (_computeStats.token <= 0 || diff < 0)
	{
		_computeStats.token = PerformanceCounters::currentToken();
		_computeStats.statBegin = now;
		_computeStats.total = 1;
	}
	else if (prevToken != (_computeStats.token = PerformanceCounters::currentToken()))
	{

		if (diff >= 59000 && diff <= 61000)
			emit GlobalSignals::getInstance()->SignalPerformanceNewReport(
				PerformanceReport(hyperhdr::PerformanceReportType::INSTANCE, _computeStats.token, _name, _computeStats.total / qMax(diff / 1000.0, 1.0), _computeStats.total, 0, 0, getInstanceIndex()));

		_computeStats.statBegin = now;
		_computeStats.total = 1;
	}
	else
		_computeStats.total++;

	if (_hwLedCount > static_cast<int>(_ledBuffer.size()))
	{
		_ledBuffer.resize(_hwLedCount, {0.0f, 0.0f, 0.0f});
	}

	_lastLinearLedColors.assign(_ledBuffer.begin(), _ledBuffer.end());
	_currentLedColorsDirty = true;

	if (isSignalConnected(QMetaMethod::fromSignal(&HyperHdrInstance::SignalRawColorsChanged)))
	{
		syncCurrentLedColors();
		emit SignalRawColorsChanged(_currentLedColors);
	}

	if (_ledDeviceWrapper->enabled())
	{		
		_infinite->incomingColors(std::move(_ledBuffer));		
	}
}

void HyperHdrInstance::identifyLed(const QJsonObject& params)
{
	_ledDeviceWrapper->handleComponentState(hyperhdr::Components::COMP_LEDDEVICE, true);
	_ledDeviceWrapper->identifyLed(params);
}

QJsonObject HyperHdrInstance::getJsonInfo(bool full)
{
	QJsonObject info;
	uint64_t now = InternalClock::now();
	int currentPriority = getCurrentPriority();

	////////////////////////////////////
	// collect priorities information //
	////////////////////////////////////

	QJsonArray priorities;
	for (const Muxer::InputInfo& priorityInfo : _muxer->getInputInfoTable())
		if (priorityInfo.priority != Muxer::LOWEST_PRIORITY)
		{
			QJsonObject item;
			item["priority"] = priorityInfo.priority;
			if (priorityInfo.timeout > 0)
				item["duration_ms"] = int(priorityInfo.timeout - now);

			// owner has optional informations to the component
			if (!priorityInfo.owner.isEmpty())
				item["owner"] = priorityInfo.owner;

			item["componentId"] = QString(hyperhdr::componentToIdString(priorityInfo.componentId));
			item["origin"] = priorityInfo.origin;
			item["active"] = (priorityInfo.timeout >= -1);
			item["visible"] = (priorityInfo.priority == currentPriority);

			if (priorityInfo.componentId == hyperhdr::COMP_COLOR)
			{
				QJsonObject LEDcolor;

				// add RGB Value to Array
				QJsonArray RGBValue;
				RGBValue.append(priorityInfo.staticColor.red);
				RGBValue.append(priorityInfo.staticColor.green);
				RGBValue.append(priorityInfo.staticColor.blue);
				LEDcolor.insert("RGB", RGBValue);

				uint16_t Hue;
				float Saturation, Luminace;

				// add HSL Value to Array
				QJsonArray HSLValue;
				ColorRgb::rgb2hsl(priorityInfo.staticColor.red,
					priorityInfo.staticColor.green,
					priorityInfo.staticColor.blue,
					Hue, Saturation, Luminace);

				HSLValue.append(Hue);
				HSLValue.append(Saturation);
				HSLValue.append(Luminace);
				LEDcolor.insert("HSL", HSLValue);

				item["value"] = LEDcolor;
			}


			(priorityInfo.priority == currentPriority)
				? priorities.prepend(item)
				: priorities.append(item);
		}

	info["priorities"] = priorities;
	info["priorities_autoselect"] = sourceAutoSelectEnabled();

	if (!full)
		return info;

	////////////////////////////////////
	// collect adjustment information //
	////////////////////////////////////

	QJsonArray adjustmentArray = _infinite->getCurrentProcessingConfig();

	info["adjustment"] = adjustmentArray;

	////////////////////////////////////
	//   collect effect information   //
	////////////////////////////////////

	QJsonArray effects;
	std::list<EffectDefinition> effectsDefinitions = getEffects();

	for (const EffectDefinition& effectDefinition : effectsDefinitions)
	{
		QJsonObject effect;
		effect["name"] = QString::fromStdString(effectDefinition.name);
		effects.append(effect);
	}
	info["effects"] = effects;

	////////////////////////////////////
	//    collect running effects     //
	////////////////////////////////////

	QJsonArray activeEffects;
	std::list<ActiveEffectDefinition> activeEffectDefinitionList = _effectEngine->getActiveEffects();

	for (const ActiveEffectDefinition& activeEffectDefinition : activeEffectDefinitionList)
	{
		if (activeEffectDefinition.priority != Muxer::LOWEST_PRIORITY - 1)
		{
			QJsonObject activeEffect;
			activeEffect["name"] = activeEffectDefinition.name;
			activeEffect["priority"] = activeEffectDefinition.priority;
			activeEffect["timeout"] = activeEffectDefinition.timeout;
			activeEffects.append(activeEffect);
		}
	}
	info["activeEffects"] = activeEffects;

	////////////////////////////////////
	//       collect led colors       //
	////////////////////////////////////

	QJsonArray activeLedColors;
	const Muxer::InputInfo& priorityInfo = _muxer->getInputInfo(_muxer->getCurrentPriority());
	if (priorityInfo.componentId == hyperhdr::COMP_COLOR)
	{
		// check if LED Color not Black (0,0,0)
		if ((priorityInfo.staticColor.red +
			priorityInfo.staticColor.green +
			priorityInfo.staticColor.blue !=
			0))
		{
			QJsonObject LEDcolor;

			// add RGB Value to Array
			QJsonArray RGBValue;
			RGBValue.append(priorityInfo.staticColor.red);
			RGBValue.append(priorityInfo.staticColor.green);
			RGBValue.append(priorityInfo.staticColor.blue);
			LEDcolor.insert("RGB Value", RGBValue);

			uint16_t Hue;
			float Saturation, Luminace;

			// add HSL Value to Array
			QJsonArray HSLValue;
			ColorRgb::rgb2hsl(priorityInfo.staticColor.red,
				priorityInfo.staticColor.green,
				priorityInfo.staticColor.blue,
				Hue, Saturation, Luminace);

			HSLValue.append(Hue);
			HSLValue.append(Saturation);
			HSLValue.append(Luminace);
			LEDcolor.insert("HSL Value", HSLValue);

			activeLedColors.append(LEDcolor);
		}
	}
	info["activeLedColor"] = activeLedColors;

	///////////////////////////////////////
	//    collect vailable components    //
	///////////////////////////////////////

	QJsonArray component;
	for (const auto& comp : _componentController->getComponentsState())
	{
		QJsonObject item;
		item["name"] = QString::fromStdString(hyperhdr::componentToIdString(comp.first));
		item["enabled"] = comp.second;

		component.append(item);
	}
	info["components"] = component;

	////////////////
	//    MISC    //
	////////////////

	info["videomodehdr"] = (_componentController->isComponentEnabled(hyperhdr::Components::COMP_HDR)) ? 1 : 0;
	info["leds"] = getSetting(settings::type::LEDS).array();
	info["imageToLedMappingType"] = ImageToLedManager::mappingTypeToStr(_imageProcessor->getLedMappingType());

	return info;
}

void HyperHdrInstance::setSignalStateByCEC(bool enable)
{
	if (_systemControl != nullptr && _systemControl->isCEC())
	{
		_systemControl->setSysCaptureEnable(enable);
	}
	if (_videoControl != nullptr && _videoControl->isCEC())
	{
		_videoControl->setUsbCaptureEnable(enable);
	}
}

int HyperHdrInstance::hasLedClock()
{
	return _ledDeviceWrapper->hasLedClock();
}

bool HyperHdrInstance::getScanParameters(size_t led, double& hscanBegin, double& hscanEnd, double& vscanBegin, double& vscanEnd) const
{
	return _imageProcessor->getScanParameters(led, hscanBegin, hscanEnd, vscanBegin, vscanEnd);
}


void HyperHdrInstance::turnGrabbers(bool active, bool includingSystemGrabber, bool includingVideoGrabber)
{
	_componentController->turnGrabbers(active, includingSystemGrabber, includingVideoGrabber);
}
