/* FlatBuffersServerConnection.cpp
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


#include <flatbuffers/server/FlatBuffersServerConnection.h>
#include <flatbuffers/parser/FlatBuffersParser.h>
#include <flatbuffers/server/WarmChart.h>
#include <QJsonArray>
using namespace FlatBuffersParser;

// qt
#include <QByteArray>
#include <QTcpSocket>
#include <QLocalSocket>
#include <QHostAddress>
#include <QTimer>
#include <cstring>

// util includes
#include <utils/FrameDecoder.h>
#include <utils/GlobalSignals.h>

FlatBuffersServerConnection::FlatBuffersServerConnection(QTcpSocket* socket, QLocalSocket* domain, int timeout, QObject* parent)
	: QObject(parent)
	, _log("FLATBUFSERVER")
	, _socket(socket)
	, _domain(domain)
	, _clientAddress("@LocalSocket")
	, _timeoutTimer(new QTimer(this))
	, _timeout(timeout * 1000)
	, _priority(140)
	, _mode(0)
	, _builder(nullptr)
	, _incomingSize(0)
	, _incomingIndex(0)
{
	// Otherwise the server keeps every closed socket until it is destroyed itself.
	if (_socket != nullptr) _socket->setParent(this);
	if (_domain != nullptr) _domain->setParent(this);

	if (!initParserLibrary() || _builder == nullptr)
	{
		_error = "Could not initialize Flatbuffers parser";
		return;
	}

	if (_socket != nullptr)
	{
		_socket->setSocketOption(QAbstractSocket::LowDelayOption, 1);
		_clientAddress = "@" + _socket->peerAddress().toString();
	}

	// timer setup
	_timeoutTimer->setSingleShot(true);
	_timeoutTimer->setInterval(_timeout);
	connect(_timeoutTimer, &QTimer::timeout, this, [&]() {
		Warning(_log, "Timeout ({:d}) has been reached. Disconnecting", _timeoutTimer->interval());
		forceClose();
	});

	// connect socket signals
	if (_socket != nullptr)
	{
		connect(_socket, &QTcpSocket::readyRead, this, &FlatBuffersServerConnection::readyRead);
		connect(_socket, &QTcpSocket::disconnected, this, &FlatBuffersServerConnection::disconnected);
	}
	else if (_domain != nullptr)
	{
		connect(_domain, &QLocalSocket::readyRead, this, &FlatBuffersServerConnection::readyRead);
		connect(_domain, &QLocalSocket::disconnected, this, &FlatBuffersServerConnection::disconnected);
	}
}

FlatBuffersServerConnection::~FlatBuffersServerConnection()
{
	if (_builder != nullptr)
		releaseFlatbuffersBuilder(_builder);
}

QString FlatBuffersServerConnection::getErrorString()
{
	return _error;
}

bool FlatBuffersServerConnection::initParserLibrary()
{
	_builder = createFlatbuffersBuilder();
	return (_builder != nullptr);
}

void FlatBuffersServerConnection::readyRead()
{
	_timeoutTimer->start();

	while ((_socket != nullptr && _socket->bytesAvailable()) || (_domain != nullptr && _domain->bytesAvailable()))
	{

		if (_incomingSize == 0)
		{
			uint8_t sizeArr[4];
			if (_socket != nullptr && _socket->bytesAvailable() >= 4)
				_socket->read(reinterpret_cast<char*>(sizeArr), 4);
			else if (_domain != nullptr && _domain->bytesAvailable() >= 4)
				_domain->read(reinterpret_cast<char*>(sizeArr), 4);
			else
				return;

			_incomingSize =
				(static_cast<uint32_t>(sizeArr[0]) << 24) |
				(static_cast<uint32_t>(sizeArr[1]) << 16) |
				(static_cast<uint32_t>(sizeArr[2]) << 8) |
				static_cast<uint32_t>(sizeArr[3]);

			if (_incomingSize > 10000000 || _incomingSize == 0)
			{
				Error(_log, "The frame is too large (> 10000000) or too small (0), has {:d} byte", _incomingSize);
				_incomingSize = 0;
				_incomingIndex = 0;
				QUEUE_CALL_0(this, disconnected);
				return;
			}

			_incomingIndex = 0;
			_incommingBuffer.resize(_incomingSize);
		}

		if (_socket != nullptr)
			_incomingIndex += _socket->read(reinterpret_cast<char*>(_incommingBuffer.data() + _incomingIndex), static_cast<size_t>(_incomingSize) - _incomingIndex);
		else if (_domain != nullptr)
			_incomingIndex += _domain->read(reinterpret_cast<char*>(_incommingBuffer.data() + _incomingIndex), static_cast<size_t>(_incomingSize) - _incomingIndex);


		// check if we can read a header
		if (_incomingSize == _incomingIndex)
		{
			int priority = _priority, duration = 0;
			std::string clientDescription;
			uint8_t* buffer = nullptr;
			size_t bufferSize = 0;
			FlatbuffersTransientImage flatImage{};
			FlatbuffersColor flatColor{};

			auto result = decodeIncomingFlatbuffersFrame(_builder, _incommingBuffer.data(), _incomingSize,
				&priority, &clientDescription, &duration,
				flatImage,
				flatColor,
				&buffer, &bufferSize);

			if (result == FLATBUFFERS_PACKAGE_TYPE::COLOR)
			{
				emit SignalClearGlobalInput(_priority, false);

				if (duration > 0)
				{
					_timeoutTimer->setInterval(duration);
					_timeoutTimer->start();
				}
				else
					_timeoutTimer->stop();


				_mode = result;
				QVector<ColorRgb> color{ ColorRgb(flatColor.red, flatColor.green, flatColor.blue) };
				if (_clientDescription.isEmpty())
					_clientDescription = QString("Forwarder%1").arg(_clientAddress);
				emit SignalSetGlobalColor(_priority, color, duration, hyperhdr::Components::COMP_FLATBUFSERVER, QString(_clientDescription));

			}
			if (result == FLATBUFFERS_PACKAGE_TYPE::IMAGE)
			{
				if (_mode == FLATBUFFERS_PACKAGE_TYPE::COLOR)
				{
					emit SignalClearGlobalInput(_priority, false);
					_timeoutTimer->setInterval(_timeout);
					_timeoutTimer->start();
				}

				_mode = result;

				if (flatImage.captureSource >= 1 && flatImage.captureSource <= 4)
				{
					static const char* const sources[] = {"", "Video", "UI", "Video + UI", "UI fallback"};
					QJsonObject sample{
						{"source", QString::fromLatin1(sources[flatImage.captureSource])},
						{"format", flatImage.format == FLATBUFFERS_IMAGE_FORMAT::NV12 ? "NV12" : "RGB"},
						{"width", flatImage.width}, {"height", flatImage.height},
						{"fps", flatImage.captureFpsMilli / 1000.0},
						{"restarts", double(flatImage.captureRestarts)}, {"errors", double(flatImage.captureErrors)}};
					if (flatImage.captureSource == 1 && flatImage.captureRange <= 4)
					{
						sample["range"] = int(flatImage.captureRange);
						sample["game"] = flatImage.captureGame;
					}
					if (flatImage.captureBufferFpsMilli && flatImage.captureSource == 1) {
						sample["bufferFps"] = flatImage.captureBufferFpsMilli / 1000.0;
						sample["repeatReads"] = double(flatImage.captureRepeatReads);
					}
					if (flatImage.captureSession) {
						sample["session"] = double(flatImage.captureSession);
						sample["skipped"] = double(flatImage.captureSkipped);
						sample["waits"] = double(flatImage.captureWaits);
						sample["lastWait"] = double(flatImage.captureLastWaitMs);
						sample["gaps"] = double(flatImage.captureGaps);
						sample["lastGap"] = double(flatImage.captureLastGapMs);
						if (flatImage.capturePeakMs) {
							sample["peak"] = double(flatImage.capturePeakMs);
							sample["peakAge"] = double(flatImage.capturePeakAgeMs);
						}
					}
					if (const auto chart = readWarmChart(flatImage))
					{
						QJsonArray patches;
						for (const auto& patch : *chart)
							patches.append(QJsonArray{patch[0], patch[1], patch[2]});
						sample["warmChart"] = patches;
					}
					emit GlobalSignals::getInstance()->SignalCaptureSample(_priority, sample);
				}

				emit SignalDirectImageReceivedInTempBuffer(_priority, &flatImage, duration, hyperhdr::Components::COMP_FLATBUFSERVER, _clientDescription);
			}
			if (result == FLATBUFFERS_PACKAGE_TYPE::PRIORITY)
			{
				if (priority < 50 || priority > 250)
				{
					Error(_log, "Register request from client {:s} contains invalid priority {:d}. Valid priority for Flatbuffer connections is between 50 and 250.", (_clientAddress), priority);
				}
				else
				{
					_priority = priority;
					emit GlobalSignals::getInstance()->SignalCaptureSample(_priority, {});
					_clientDescription = QString("%1%2").arg(QString::fromStdString(clientDescription)).arg(_clientAddress);
				}
			}
			if (result == FLATBUFFERS_PACKAGE_TYPE::CLEAR)
			{
				emit SignalClearGlobalInput(priority, false);
			}
			if (result == FLATBUFFERS_PACKAGE_TYPE::ERROR)
			{
				Error(_log, "An flatbuffers error has occured");
			}

			if (buffer != nullptr && bufferSize > 0)
			{
				sendMessage(buffer, bufferSize);
			}

			clearFlatbuffersBuilder(_builder);

			_incomingSize = _incomingIndex = 0;
		}
	}
}

void FlatBuffersServerConnection::forceClose()
{
	if (_socket != nullptr)
	{
		_socket->close();
		_socket->deleteLater();
		_socket = nullptr;
	}
	if (_domain != nullptr)
	{
		_domain->close();
		_domain->deleteLater();
		_domain = nullptr;
	}
}

void FlatBuffersServerConnection::disconnected()
{
	emit GlobalSignals::getInstance()->SignalCaptureSample(_priority, {});
	Debug(_log, "Socket Closed");

	if (_priority >= 50 && _priority <= 250)
		emit SignalClearGlobalInput(_priority, false);

	emit SignalClientDisconnected(this);
}



void FlatBuffersServerConnection::sendMessage(uint8_t* buffer, size_t size)
{
	uint8_t stackFrame[256];
	QByteArray heapFrame;
	uint8_t* frame = stackFrame;
	const size_t total = 4 + size;
	if (total > sizeof(stackFrame))
	{
		heapFrame.resize(static_cast<qsizetype>(total));
		frame = reinterpret_cast<uint8_t*>(heapFrame.data());
	}

	frame[0] = uint8_t(size >> 24);
	frame[1] = uint8_t(size >> 16);
	frame[2] = uint8_t(size >> 8);
	frame[3] = uint8_t(size);
	if (size > 0)
		std::memcpy(frame + 4, buffer, size);

	if (_socket != nullptr)
	{
		_socket->write(reinterpret_cast<const char*>(frame), static_cast<qint64>(total));
		_socket->flush();
	}
	else if (_domain != nullptr)
	{
		_domain->write(reinterpret_cast<const char*>(frame), static_cast<qint64>(total));
		_domain->flush();
	}
}

