// Local-HyperHDR includes
#include <utils/AndroidCapture.h>
#include <led-drivers/net/DriverNetWled.h>
#include <led-drivers/IceStudio.h>
#include <led-drivers/net/DdpPacing.h>
#ifdef __linux__
	#include <QUdpSocket>
	#include <sys/ioctl.h>
#endif
#include <infinite-color-engine/ColorSpace.h>
#include <HyperhdrConfig.h>
#include <QString>
#include <cmath>
#ifdef ENABLE_BONJOUR
	#include <bonjour/DiscoveryWrapper.h>
#endif

namespace {
	constexpr int WLED_DDP_PORT = 4048;
	// WLED reports tenths of a second. Its 650 value holds realtime indefinitely.
	int wledHandoffMs(const QJsonObject& config)
	{
		const auto live = config.value("if").toObject().value("live").toObject();
		const int timeout = live.value("timeout").toInt();
		return live.value("en").toBool() && timeout > 0 && timeout < 650 ? timeout * 100 : 0;
	}
}

DriverNetWled::DriverNetWled(const QJsonObject& deviceConfig)
	: ProviderUdp(deviceConfig)
	, _apiPort(80)
	, _warlsStreamPort(21324)
	, _useDdp(false)
	, _ddp16bit(false)
	, _overrideBrightness(true)
	, _brightnessLevel(255)
	, _restoreConfig(false)
	, _enable_ice_rgbw(false)
	, _ice_white_temperatur{ 1.0f, 1.0f, 1.0f }
	, _ice_white_mixer_threshold(0.0f)
	, _ice_white_led_intensity(1.8f)
	, _ddpSequenceNum(0)
{
}

bool DriverNetWled::init(QJsonObject deviceConfig)
{	
	bool isInitOK = false;

	Debug(_log, "Initializing WLED");

	_configBackup = QJsonDocument();

	// Initialise LedDevice sub-class, ProviderUdp::init will be executed later, if connectivity is defined
	if (LedDevice::init(deviceConfig))
	{
		// Initialise LedDevice configuration and execution environment
		int configuredLedCount = this->getLedCount();
		Debug(_log, "DeviceType     : {:s}", (this->getActiveDeviceType()));
		Debug(_log, "LedCount       : {:d}", configuredLedCount);

		_overrideBrightness = deviceConfig["brightnessMax"].toBool(true);
		Debug(_log, "Override brightness : {:s}", (_overrideBrightness) ? "true" : "false");
		
		_brightnessLevel = deviceConfig["brightnessMaxLevel"].toInt(255);
		Debug(_log, "Set brightness level: {:d}", _brightnessLevel);

		_restoreConfig = deviceConfig["restoreOriginalState"].toBool(false);
		Debug(_log, "Restore WLED   : {:s}", (_restoreConfig) ? "true" : "false");

		_maxRetry = deviceConfig["maxRetry"].toInt(60);
		Debug(_log, "Max retry      : {:d}", _maxRetry);

		_useDdp = deviceConfig["useDdp"].toBool(false);
		_useWledTimeout = _useDdp && deviceConfig["useWledTimeout"].toBool(false);
		_wledStreamOnly = _useWledTimeout && deviceConfig["wledStreamOnly"].toBool(false);
		Debug(_log, "Use DDP        : {:s}", (_useDdp) ? "true" : "false");

		_ddp16bit = deviceConfig["ddp16bit"].toBool(false);
		_adaptiveDdp = deviceConfig["adaptiveDdp"].toBool(false);
		Debug(_log, "DDP 16-bit RGB : {:s}", (_ddp16bit) ? "true" : "false");

		_enable_ice_rgbw = deviceConfig["enable_ice_rgbw"].toBool(false);
		_ice_white_mixer_threshold = static_cast<float>(deviceConfig["ice_white_mixer_threshold"].toDouble(0.0));
		_ice_white_led_intensity = static_cast<float>(deviceConfig["ice_white_led_intensity"].toDouble(1.8));
		_ice_white_temperatur.x = static_cast<float>(deviceConfig["ice_white_temperatur_red"].toDouble(1.0));
		_ice_white_temperatur.y = static_cast<float>(deviceConfig["ice_white_temperatur_green"].toDouble(1.0));
		_ice_white_temperatur.z = static_cast<float>(deviceConfig["ice_white_temperatur_blue"].toDouble(1.0));
		Debug(_log, "Infinite Color Engine RGBW is: {:s}, white channel temp: {:s}, mixer threshold: {:f}, white LED intensity: {:f}",
			((_enable_ice_rgbw) ? "enabled" : "disabled"), ColorSpaceMath::vecToString(_ice_white_temperatur), _ice_white_mixer_threshold, _ice_white_led_intensity);

		//Set hostname as per configuration
		QString address = deviceConfig["host"].toString();

		//If host not configured the init fails
		if (address.isEmpty())
		{
			this->setInError("No target hostname nor IP defined");
			return false;
		}
		else
		{
			QStringList addressparts = address.split(':', Qt::SkipEmptyParts);
			_hostname = addressparts[0];
			if (addressparts.size() > 1)
			{
				_apiPort = addressparts[1].toInt();
			}

			if (initRestAPI(_hostname, _apiPort))
			{
				// Update configuration with hostname without port
				_devConfig["host"] = _hostname;
				_devConfig["port"] = _useDdp ? WLED_DDP_PORT : _warlsStreamPort;

				isInitOK = ProviderUdp::init(_devConfig);
				Debug(_log, "Hostname/IP  : {:s}", (_hostname));
				Debug(_log, "Port         : {:d}", _port);
			}
		}
	}
	Debug(_log, "[{:d}]", isInitOK);
	return isInitOK;
}

bool DriverNetWled::initRestAPI(QString hostname, int port)
{
	Debug(_log, "");
	bool isInitOK = false;

	if (_restApi == nullptr)
	{
		_restApi = std::make_unique<ProviderRestApi>(hostname, port);
		_restApi->setBasePath("/json");

		isInitOK = true;
	}

	Debug(_log, "[{:d}]", isInitOK);
	return isInitOK;
}

QString DriverNetWled::getOnOffRequest(bool isOn) const
{
	if (!isOn && _restoreConfig && !_configBackup.isEmpty())
	{
		// A repeated off during a fade can leave WLED at nonzero brightness.
		// Restore a saved off state immediately, keeping its normal transition for later.
		auto saved = _configBackup.object();
		if (_useWledTimeout && saved.value("on").isBool() && !saved.value("on").toBool())
		{
			saved["tt"] = 0;
			return QString(QJsonDocument(saved).toJson(QJsonDocument::Compact));
		}
		return QString(_configBackup.toJson(QJsonDocument::Compact));
	}
	else
	{
		QString state = isOn ? "true" : "false";
		QString bri = (_overrideBrightness && isOn) ? QString(",\"bri\":%1").arg(_brightnessLevel) : "";
		// live=true puts WLED into indefinite realtime mode even after DDP stops.
		if (isOn && _useWledTimeout)
			return QString("{\"on\":true%1}").arg(bri);
		return QString("{\"on\":%1,\"live\":%1%2}").arg(state).arg(bri);
	}
}

bool DriverNetWled::deferRefresh(const std::vector<linalg::aliases::float3>& colors)
{
#if defined(__linux__) && defined(TIOCOUTQ)
	// Restrict the experiment to complete single-packet RGBW64 updates.
	// Queue occupancy is a socket memory measurement, not a wire timestamp.
	if (_useDdp && _ddp16bit && _enable_ice_rgbw && !colors.empty() && colors.size() <= 180
		&& _currentInterval > 0 && _currentInterval <= 10 && _udpSocket && _sent.load())
	{
		const auto fd = _udpSocket->socketDescriptor();
		int bytes = 0;
		if (fd < 0 || ioctl(int(fd), TIOCOUTQ, &bytes) != 0 || bytes < 0)
		{
			_pressure.record(false, 0);
			return false;
		}
		_pressure.record(bytes > 0, FrameIntervals::now());
		if (bytes > _peakQueued.load()) _peakQueued = bytes;
		if (bytes > 0) ++_queueBusy;
		if (_adaptiveDdp.load() && DdpPacing::defer(bytes, _submissions.age(), _currentInterval))
		{
			if (DdpPacing::priority(_lastPacedFrame, colors))
			{
				++_priorityWrites;
				return false;
			}
			++_paced;
			return true;
		}
	}
#else
	(void)colors;
#endif
	return false;
}

QJsonObject DriverNetWled::outputStats() const
{
	const auto sent = _sent.load();
	QJsonObject stats{{"sent", double(sent)}, {"errors", double(_errors.load())},
		{"tight", double(_submissions.tight())}, {"over16", double(_submissions.over16())},
		{"gaps", double(_submissions.gaps())}, {"lastGap", double(_submissions.lastGap())},
		{"longestGap", double(_submissions.longestGap())}};
	if (const auto peak = _submissions.recentPeak(); peak.gap) {
		stats["peak"] = double(peak.gap);
		stats["peakAge"] = double(peak.age);
	}
	if (const auto tos = _ipv4Tos.load(); tos >= 0) stats["ipv4Tos"] = tos;
	if (const int peak = _peakQueued.load(); peak >= 0)
	{
		stats["queuePeakBytes"] = peak;
		stats["queueBusy"] = double(_queueBusy.load());
		stats["queueRuns50"] = double(_pressure.runs());
		stats["adaptiveDdp"] = _adaptiveDdp.load();
		stats["paced"] = double(_paced.load());
		stats["priorityWrites"] = double(_priorityWrites.load());
	}
	if (sent) stats["age"] = double(_submissions.age());
	if (const int delay = _handoffMs.load(); delay > 0) stats["handoffMs"] = delay;
	return stats;
}

bool DriverNetWled::powerOn()
{
	_lastPacedFrame.clear();
	_pressure.record(false, 0);
	Debug(_log, "");

	_restApi->setPath("");
	httpResponse response = _restApi->get();

	auto wledConfig = response.getBody();
	if (wledConfig.isEmpty())
	{
		response.setError(true);
		response.setErrorReason("Empty WLED config");
	}

	if (!response.error())
	{
		if (wledConfig.isObject())
		{
			QJsonObject mainConfig = wledConfig.object();
			QJsonObject infoConfig = mainConfig["info"].toObject();
			QJsonObject ledsConfig = infoConfig["leds"].toObject();
			QJsonObject stateConfig = mainConfig["state"].toObject();
			QJsonObject wifiConfig = infoConfig["wifi"].toObject();

			if (_restoreConfig && !_wledStreamOnly)
			{
				stateConfig["live"] = false;
				_configBackup.setObject(stateConfig);
			}

			uint ledsNumber = ledsConfig["count"].toInt(0);
			int powerLimiter = ledsConfig["maxpwr"].toInt(0);
			int quality = wifiConfig["signal"].toInt(0);

			_warlsStreamPort = infoConfig["udpport"].toInt(_warlsStreamPort);

			QString infoMessage = QString("WLED info => wifi quality: %1, wifi channel: %2, leds: %3, arch: %4, ver: %5, uptime: %6s, port: %7, power limit: %8mA")
				.arg(QString::number(quality) + ((quality < 80) ?  + "% (LOW)" : "%") ).arg(wifiConfig["channel"].toInt()).arg(ledsNumber)
				.arg(infoConfig["arch"].toString()).arg(infoConfig["ver"].toString())
				.arg(infoConfig["uptime"].toInt()).arg(_warlsStreamPort).arg(powerLimiter);

			if (quality < 80 || _ledCount != ledsNumber)
				Warning(_log, "{:s}", (infoMessage));
			else
				Info(_log, "{:s}", (infoMessage));
			
			// WLED reports a configured budget and a current estimate at connection time.
			const int estimatedCurrent = ledsConfig["pwr"].toInt(-1);
			if (powerLimiter > 0 && estimatedCurrent >= powerLimiter)
				Warning(_log, "WLED estimates {:d} mA against a {:d} mA budget. Brightness may be limited.", estimatedCurrent, powerLimiter);

			if (_ledCount != ledsNumber)
				Warning(_log, "The number of LEDs defined in HyperHDR ({:d}) is different from that defined in WLED ({:d})", _ledCount, ledsNumber);
			
			_customInfo = QString("  %1%").arg(quality);

			ProviderUdp::setPort(_useDdp ? WLED_DDP_PORT : _warlsStreamPort);
		}
		else
			Warning(_log, "Could not read WLED config");

		// DDP temporarily overrides the underlying effect. Leave power, presets and
		// brightness to WLED or the room controller, including changes during a film.
		if (_wledStreamOnly)
		{
			_restApi->setPath("/cfg");
			response = _restApi->get();
			if (!response.error())
			{
				const int delay = wledHandoffMs(response.getBody().object());
				if (!delay)
				{
					response.setError(true);
					response.setErrorReason("Enable WLED realtime reception and a finite timeout for stream-only DDP");
				}
				else
					_handoffMs.store(delay);
			}
		}
		else
		{
			_restApi->setPath("/state");
			response = _restApi->put(getOnOffRequest(true));
		}
	}

	if (response.error())
	{
		this->setInError(response.error() ? response.getErrorReason() : "Empty WLED config");
		setupRetry(1500);
		return false;
	}

	return true;
}

bool DriverNetWled::powerOff()
{
	Debug(_log, "");
	bool off = true;

	_customInfo = "";

	// Don't renew the realtime timeout with black packets or replay a stale snapshot.
	if (_wledStreamOnly)
	{
		_handoffMs.store(0);
		return true;
	}

	if (_isDeviceReady)
	{
		// Write a final "Black" to have a defined outcome
		writeBlack();

		//Power-off the WLED device physically
		_restApi->setPath("/state");
		httpResponse response = _restApi->put(getOnOffRequest(false));
		if (response.error())
		{
			this->setInError(response.getErrorReason());
			off = false;
		}
	}
	return off;
}

QJsonObject DriverNetWled::discover(const QJsonObject& /*params*/)
{
	QJsonObject devicesDiscovered;
	QJsonArray deviceList;
	devicesDiscovered.insert("ledDeviceType", _activeDeviceType);
	
#ifdef ENABLE_BONJOUR
	std::shared_ptr<DiscoveryWrapper> bonInstance = _discoveryWrapper.lock();
	if (bonInstance != nullptr)
	{
		QList<DiscoveryRecord> recs;

		SAFE_CALL_0_RET(bonInstance.get(), getWLED, QList<DiscoveryRecord>, recs);

		for (DiscoveryRecord& r : recs)
		{
			QJsonObject newIp;
			newIp["value"] = QString("%1").arg(r.address);
			newIp["name"] = QString("%1 (%2)").arg(newIp["value"].toString()).arg(r.hostName);
			deviceList.push_back(newIp);
		}
	}
#else
	Error(_log, "The Network Discovery Service was mysteriously disabled while the maintenair was compiling this version of HyperHDR");
#endif	

	devicesDiscovered.insert("devices", deviceList);
	Debug(_log, "devicesDiscovered: [{:s}]", QString(QJsonDocument(devicesDiscovered).toJson(QJsonDocument::Compact)).toUtf8().constData());

	return devicesDiscovered;
}

// Encode RGB or RGBW frames into the reusable datagram buffer (DRGB/DNRGB/DRGBW/DNRGBW or DDP).
int DriverNetWled::writeRawChannels(const uint8_t* data, std::size_t ledCount, bool isRgbw)
{
	const std::size_t bytesPerLed = isRgbw ? 4 : 3;
	const std::size_t totalBytes = ledCount * bytesPerLed;

	if (_useDdp)
	{
		constexpr std::size_t ddpHeader = 10;
		const std::size_t maxChunkBytes = (isRgbw ? 360 : 480) * bytesPerLed;
		const uint8_t* start = data;
		const uint8_t* end = data + totalBytes;
		uint32_t byteOffset = 0;

		_ddpSequenceNum = (_ddpSequenceNum % 0x0F) + 1;

		int lastRc = 0;
		while (start < end)
		{
			const std::size_t chunkBytes = std::min<std::size_t>(static_cast<std::size_t>(end - start), maxChunkBytes);
			const bool isLast = (start + chunkBytes >= end);

			_udpPacket[0] = isLast ? 0x41 : 0x40;
			_udpPacket[1] = _ddpSequenceNum;
			_udpPacket[2] = isRgbw ? 0x1B : 0x0B;
			_udpPacket[3] = 0x01;
			_udpPacket[4] = static_cast<uint8_t>((byteOffset >> 24) & 0xFF);
			_udpPacket[5] = static_cast<uint8_t>((byteOffset >> 16) & 0xFF);
			_udpPacket[6] = static_cast<uint8_t>((byteOffset >> 8) & 0xFF);
			_udpPacket[7] = static_cast<uint8_t>(byteOffset & 0xFF);
			_udpPacket[8] = static_cast<uint8_t>((chunkBytes >> 8) & 0xFF);
			_udpPacket[9] = static_cast<uint8_t>(chunkBytes & 0xFF);
			std::memcpy(_udpPacket.data() + ddpHeader, start, chunkBytes);

			lastRc = writeBytes(static_cast<unsigned>(ddpHeader + chunkBytes), _udpPacket.data());
			if (lastRc < 0) { ++_errors; return lastRc; }
			if (isLast) { _submissions.record(); ++_sent; }
#ifdef __ANDROID__
			if (isLast) ++AndroidCapture::transmitted;
#endif
			start += chunkBytes;
			byteOffset += static_cast<uint32_t>(chunkBytes);
		}
		return (totalBytes <= maxChunkBytes) ? lastRc : static_cast<int>(totalBytes);
	}

	const std::size_t maxSingleLeds = isRgbw ? 367 : 490;
	if (ledCount <= maxSingleLeds)
	{
		_udpPacket[0] = isRgbw ? 3 : 2;
		_udpPacket[1] = 255;
		std::memcpy(_udpPacket.data() + 2, data, totalBytes);
		return writeBytes(static_cast<unsigned>(totalBytes + 2), _udpPacket.data());
	}

	const std::size_t maxChunkLeds = isRgbw ? 367 : 489;
	const std::size_t maxChunkBytes = maxChunkLeds * bytesPerLed;
	std::size_t offset = 0;
	const uint8_t* start = data;
	const uint8_t* end = data + totalBytes;

	while (start < end)
	{
		const std::size_t realSize = std::min<std::size_t>(static_cast<std::size_t>(end - start), maxChunkBytes);
		_udpPacket[0] = isRgbw ? 5 : 4;
		_udpPacket[1] = 255;
		_udpPacket[2] = static_cast<uint8_t>((offset >> 8) & 0xFF);
		_udpPacket[3] = static_cast<uint8_t>(offset & 0xFF);
		std::memcpy(_udpPacket.data() + 4, start, realSize);
		start += realSize;
		offset += realSize / bytesPerLed;
		writeBytes(static_cast<unsigned>(realSize + 4), _udpPacket.data());
	}

	return static_cast<int>(totalBytes);
}

// Encode float3 RGB frames directly as 16-bit big-endian DDP RGB48 (dataType 0x0C) with zero heap allocations.
int DriverNetWled::writeDdpRgb48(const std::vector<linalg::aliases::float3>& colors)
{
	constexpr std::size_t ddpHeader = 10;
	constexpr std::size_t bytesPerLed = 6;
	constexpr std::size_t maxChunkLeds = 240; // 240 * 6 = 1440 bytes + 10-byte header = 1450 bytes
	const std::size_t ledCount = colors.size();
	const std::size_t totalBytes = ledCount * bytesPerLed;

	_ddpSequenceNum = (_ddpSequenceNum % 0x0F) + 1;

	auto toU16 = [](float v) -> uint16_t {
		return static_cast<uint16_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 65535.0f));
	};

	int lastRc = 0;
	std::size_t ledOffset = 0;
	while (ledOffset < ledCount)
	{
		const std::size_t chunkLeds = std::min<std::size_t>(ledCount - ledOffset, maxChunkLeds);
		const std::size_t chunkBytes = chunkLeds * bytesPerLed;
		const uint32_t byteOffset = static_cast<uint32_t>(ledOffset * bytesPerLed);
		const bool isLast = (ledOffset + chunkLeds >= ledCount);

		_udpPacket[0] = isLast ? 0x41 : 0x40;
		_udpPacket[1] = _ddpSequenceNum;
		_udpPacket[2] = 0x0C;
		_udpPacket[3] = 0x01;
		_udpPacket[4] = static_cast<uint8_t>((byteOffset >> 24) & 0xFF);
		_udpPacket[5] = static_cast<uint8_t>((byteOffset >> 16) & 0xFF);
		_udpPacket[6] = static_cast<uint8_t>((byteOffset >> 8) & 0xFF);
		_udpPacket[7] = static_cast<uint8_t>(byteOffset & 0xFF);
		_udpPacket[8] = static_cast<uint8_t>((chunkBytes >> 8) & 0xFF);
		_udpPacket[9] = static_cast<uint8_t>(chunkBytes & 0xFF);

		uint8_t* dst = _udpPacket.data() + ddpHeader;
		for (std::size_t i = 0; i < chunkLeds; ++i)
		{
			const auto& c = colors[ledOffset + i];
			const uint16_t r = toU16(c.x);
			const uint16_t g = toU16(c.y);
			const uint16_t b = toU16(c.z);
			*dst++ = static_cast<uint8_t>(r >> 8);
			*dst++ = static_cast<uint8_t>(r & 0xFF);
			*dst++ = static_cast<uint8_t>(g >> 8);
			*dst++ = static_cast<uint8_t>(g & 0xFF);
			*dst++ = static_cast<uint8_t>(b >> 8);
			*dst++ = static_cast<uint8_t>(b & 0xFF);
		}

		lastRc = writeBytes(static_cast<unsigned>(ddpHeader + chunkBytes), _udpPacket.data());
		if (lastRc < 0) { ++_errors; return lastRc; }
		if (isLast) { _submissions.record(); ++_sent; }
#ifdef __ANDROID__
		if (isLast) ++AndroidCapture::transmitted;
#endif
		ledOffset += chunkLeds;
	}

	return (ledCount <= maxChunkLeds) ? lastRc : static_cast<int>(totalBytes);
}

// Send the selected ICE channels as 16-bit big-endian DDP RGBW64 (dataType 0x1C) with zero per-frame heap allocations.
int DriverNetWled::writeDdpRgbw64(const std::vector<uint16_t>& channels)
{
	constexpr std::size_t ddpHeader = 10;
	constexpr std::size_t bytesPerLed = 8;
	constexpr std::size_t maxChunkLeds = 180; // 180 * 8 = 1440 bytes + 10-byte header = 1450 bytes
	const std::size_t ledCount = channels.size() / 4;
	const std::size_t totalBytes = ledCount * bytesPerLed;

	_ddpSequenceNum = (_ddpSequenceNum % 0x0F) + 1;

	int lastRc = 0;
	std::size_t ledOffset = 0;
	while (ledOffset < ledCount)
	{
		const std::size_t chunkLeds = std::min<std::size_t>(ledCount - ledOffset, maxChunkLeds);
		const std::size_t chunkBytes = chunkLeds * bytesPerLed;
		const uint32_t byteOffset = static_cast<uint32_t>(ledOffset * bytesPerLed);
		const bool isLast = (ledOffset + chunkLeds >= ledCount);

		_udpPacket[0] = isLast ? 0x41 : 0x40;
		_udpPacket[1] = _ddpSequenceNum;
		_udpPacket[2] = 0x1C;
		_udpPacket[3] = 0x01;
		_udpPacket[4] = static_cast<uint8_t>((byteOffset >> 24) & 0xFF);
		_udpPacket[5] = static_cast<uint8_t>((byteOffset >> 16) & 0xFF);
		_udpPacket[6] = static_cast<uint8_t>((byteOffset >> 8) & 0xFF);
		_udpPacket[7] = static_cast<uint8_t>(byteOffset & 0xFF);
		_udpPacket[8] = static_cast<uint8_t>((chunkBytes >> 8) & 0xFF);
		_udpPacket[9] = static_cast<uint8_t>(chunkBytes & 0xFF);

		uint8_t* dst = _udpPacket.data() + ddpHeader;
		const uint16_t* src = channels.data() + ledOffset * 4;
		for (std::size_t i = 0; i < chunkLeds * 4; ++i)
		{
			const uint16_t v = src[i];
			*dst++ = static_cast<uint8_t>(v >> 8);
			*dst++ = static_cast<uint8_t>(v & 0xFF);
		}

		lastRc = writeBytes(static_cast<unsigned>(ddpHeader + chunkBytes), _udpPacket.data());
		if (lastRc < 0) { ++_errors; return lastRc; }
		if (isLast) { _submissions.record(); ++_sent; }
#ifdef __ANDROID__
		if (isLast) ++AndroidCapture::transmitted;
#endif
		ledOffset += chunkLeds;
	}

	return (ledCount <= maxChunkLeds) ? lastRc : static_cast<int>(totalBytes);
}

// Preserve the v22 DRGB/DNRGB packet layout without allocating for each frame.
int DriverNetWled::writeFiniteColors(const std::vector<ColorRgb>& ledValues)
{
	if (ledValues.size() != _ledCount)
	{
		setLedCount(static_cast<int>(ledValues.size()));
		return 0;
	}

	return writeRawChannels(reinterpret_cast<const uint8_t*>(ledValues.data()), ledValues.size(), false);
}

std::pair<bool, int> DriverNetWled::writeInfiniteColors(SharedOutputColors nonlinearRgbColors)
{
	const bool useRgbw64 = (_useDdp && _ddp16bit && _enable_ice_rgbw);
	const bool useRgb48 = (_useDdp && _ddp16bit && !_enable_ice_rgbw);
	if (nonlinearRgbColors->empty() || (!_enable_ice_rgbw && !useRgb48))
	{
		return { _enable_ice_rgbw || useRgb48, 0 };
	}

	if (nonlinearRgbColors->size() != _ledCount)
	{
		setLedCount(static_cast<int>(nonlinearRgbColors->size()));
	}

	if (useRgbw64)
	{
		if (!_studio) return {true, -1};
		const auto& channels = _studio->render(*nonlinearRgbColors, _currentInterval, _colorOrder);
		const int result = writeDdpRgbw64(channels);
		if (_adaptiveDdp.load())
		{
			// Never borrow the upstream buffer. Smoothing can reuse it.
			if (result >= 0 && nonlinearRgbColors->size() <= 180)
				_lastPacedFrame = *nonlinearRgbColors;
			else
				_lastPacedFrame.clear();
		}
		if (result >= 0)
		{
			const auto& tuning = _studio->active();
			_preview.offer(channels, _colorOrder, tuning.white, tuning.intensity, FrameIntervals::now(), tuning.balance);
			_studio->submitted();
		}
		return { true, result };
	}

	if (useRgb48)
	{
		return { true, writeDdpRgb48(*nonlinearRgbColors) };
	}

	const std::size_t rgbwBytes = nonlinearRgbColors->size() * 4;
	if (_rgbwBuffer.size() != rgbwBytes)
	{
		_rgbwBuffer.resize(rgbwBytes);
	}

	_infiniteColorEngineRgbw.renderRgbwFrame(*nonlinearRgbColors, _currentInterval, _ice_white_mixer_threshold, _ice_white_led_intensity, _ice_white_temperatur, _rgbwBuffer, 0, _colorOrder);

	return { true, writeRawChannels(_rgbwBuffer.data(), nonlinearRgbColors->size(), true) };
}

LedDevice* DriverNetWled::construct(const QJsonObject& deviceConfig)
{
	return new DriverNetWled(deviceConfig);
}

bool DriverNetWled::isRegistered = hyperhdr::leds::REGISTER_LED_DEVICE("wled", "leds_group_2_network", DriverNetWled::construct);
