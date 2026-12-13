#pragma once
#include <atomic>
#include <utils/FrameIntervals.h>
#include <led-drivers/net/DdpPacing.h>

#include <led-drivers/LedDevice.h>
#include <led-drivers/InfiniteColorEngineRgbw.h>
#include <led-drivers/RgbwPreview.h>
#include "ProviderRestApi.h"
#include "ProviderUdp.h"
#include <array>
#include <vector>

class DriverNetWled : public ProviderUdp
{
	Q_OBJECT

public:
	explicit DriverNetWled(const QJsonObject& deviceConfig);
	static LedDevice* construct(const QJsonObject& deviceConfig);

	QJsonObject discover(const QJsonObject& params) override;

protected:
	bool init(QJsonObject deviceConfig) override;
	int writeFiniteColors(const std::vector<ColorRgb>& ledValues) override;
	std::pair<bool, int> writeInfiniteColors(SharedOutputColors nonlinearRgbColors) override;
	bool deferRefresh(const std::vector<linalg::aliases::float3>& colors) override;
	bool powerOn() override;
	bool powerOff() override;

private:
	bool initRestAPI(QString hostname, int port);
	QString getOnOffRequest(bool isOn) const;
	int writeRawChannels(const uint8_t* data, std::size_t ledCount, bool isRgbw);
	int writeDdpRgb48(const std::vector<linalg::aliases::float3>& colors);
	int writeDdpRgbw64(const std::vector<uint16_t>& channels);
	std::unique_ptr<ProviderRestApi> _restApi;

	QString _hostname;
	int		_apiPort;
	int		_warlsStreamPort;
	bool	_useDdp;
	bool _useWledTimeout = false;
	bool _wledStreamOnly = false;
	std::atomic<int> _handoffMs{0};
	FrameIntervals _submissions;
	DdpPacing::QueuePressure _pressure;
	std::atomic<uint32_t> _sent{0}, _errors{0};
	std::atomic<uint32_t> _queueBusy{0}, _paced{0};
	std::vector<linalg::aliases::float3> _lastPacedFrame;
	std::atomic<uint32_t> _priorityWrites{0};
	std::atomic<int> _peakQueued{-1};
	std::atomic<bool> _adaptiveDdp{false};
	QJsonObject outputStats() const override;
	RgbwPreview _preview;
	std::shared_ptr<IceStudio> _studio;
	void setIceStudio(std::shared_ptr<IceStudio> studio) override { _studio = std::move(studio); }
	QJsonObject rgbwPreview() override { return _preview.sample(); }
	bool	_ddp16bit;
	bool	_overrideBrightness;
	int		_brightnessLevel;
	bool	_restoreConfig;
	QJsonDocument _configBackup;

	InfiniteColorEngineRgbw _infiniteColorEngineRgbw;
	bool _enable_ice_rgbw;
	linalg::aliases::float3 _ice_white_temperatur;
	float _ice_white_mixer_threshold;
	float _ice_white_led_intensity;
	std::vector<uint8_t> _rgbwBuffer;
	uint8_t _ddpSequenceNum;

	// ProviderUdp copies each datagram synchronously, so this storage can be reused.
	static constexpr std::size_t MAX_UDP_PACKET_SIZE = 1472;
	std::array<uint8_t, MAX_UDP_PACKET_SIZE> _udpPacket{};

	static bool isRegistered;
};
