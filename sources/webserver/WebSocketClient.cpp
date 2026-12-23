#include <utils/AndroidCapture.h>
#include <QTcpSocket>
#include <QThreadPool>
#include <QTimer>
#include <QJsonArray>
#include <atomic>
#include <cstring>
#include <webserver/PreviewPacer.h>
#include <QSslCertificate>
#include <QSslKey>
#include <QSslSocket>
#include <QTcpServer>
#include <QtEndian>
#include <QCryptographicHash>
#include <QJsonObject>

#include <base/HyperHdrInstance.h>
#include <api/HyperAPI.h>
#include <utils/FrameDecoder.h>
#include <utils-image/utils-image.h>

#include <webserver/WebSocketClient.h>
#include <webserver/QtHttpRequest.h>
#include <webserver/QtHttpHeader.h>
#include <webserver/WebSocketUtils.h>


// The worker owns only its input and result. Closing or changing the viewer
// drops the session, so an old completion can never touch a new socket.
struct PreviewWork
{
	PreviewFrame frame;
	std::optional<Image<ColorRgb>> previous;
	std::vector<uint8_t> jpeg;
	size_t jpegSize = 0;
	bool repeat = false;
	std::atomic<bool> done{false};

	void encode()
	{
		auto& image = frame.image;
		repeat = previous && previous->width() == image.width() && previous->height() == image.height()
			&& !std::memcmp(previous->rawMem(), image.rawMem(), size_t(image.width()) * image.height() * sizeof(ColorRgb));
		const auto begin = PreviewFrame::now();
		if (!repeat)
			jpegSize = utils_image::encodeJpeg(jpeg, image, image.width() > 560);
		frame.metadata["jpegUs"] = int(PreviewFrame::now() - begin);
		if (!frame.mapped.empty())
		{
			QJsonArray colors;
			for (const auto& color : std::as_const(frame.mapped))
			{
				colors.append(color.red);
				colors.append(color.green);
				colors.append(color.blue);
			}
			frame.metadata["leds"] = colors;
		}
		done.store(true, std::memory_order_release);
	}
};

struct PreviewSender
{
	explicit PreviewSender(std::shared_ptr<LivePreview> stream) : source(std::move(stream)), pacer(source->rate) {}
	std::shared_ptr<LivePreview> source;
	PreviewPacer pacer;
	std::shared_ptr<PreviewWork> work;
	std::optional<Image<ColorRgb>> last;
	std::vector<uint8_t> storage;
	int64_t lastCongestionFeedback = 0;
	quint32 encoded = 0, repeats = 0, skips = 0;
};

void WebSocketClient::pumpPreview()
{
	if (!_preview || !_socket || _socket->state() != QAbstractSocket::ConnectedState)
	{
		_previewTimer->stop();
		_preview.reset();
		return;
	}
	auto& session = *_preview;
	const auto& source = session.source;
	const auto now = PreviewFrame::now();
	// Drop before encoding when a slow reader is backing up. Never discard
	// half a frame once its WebSocket header has gone out.
	// Allow enough headroom (~256 KB) to absorb short Wi-Fi TX pauses at 60 FPS
	// without falsely collapsing the pacer, and coalesce rapid congestion strikes
	// from a single burst so one hiccup cannot drop 144 -> 15 FPS at once.
	const bool congested = _socket->bytesToWrite() > 256 * 1024;
	auto recordPressure = [&](bool pressure) {
		if (!pressure)
		{
			session.pacer.feedback(now, false);
			return;
		}
		if (now - session.lastCongestionFeedback >= 250000)
		{
			session.lastCongestionFeedback = now;
			session.pacer.feedback(now, true);
		}
	};
	if (session.work)
	{
		if (!session.work->done.load(std::memory_order_acquire)) return;
		auto work = std::move(session.work);
		auto& meta = work->frame.metadata;
		const auto age = now - work->frame.arrived;
		const bool skip = congested || age > 120000 || (!work->repeat && work->jpegSize == 0);
		recordPressure(skip || meta.value("jpegUs").toInt() > 800000 / session.pacer.rate());
		if (skip) ++session.skips;
		else
		{
			if (source->combined)
			{
				if (work->repeat) ++session.repeats;
				else ++session.encoded;
				meta["generation"] = source->generation;
				meta["overlay"] = source->overlay;
				meta["repeat"] = work->repeat;
				meta["encoded"] = double(session.encoded);
				meta["repeats"] = double(session.repeats);
				meta["skips"] = double(session.skips);
				meta["ageUs"] = double(age);
				meta["clockUs"] = double(now);
				meta["limit"] = session.pacer.rate();
				if (sendMessage({{"command", "ledcolors-preview-update"}, {"success", true}, {"result", meta}}) <= 0)
					return;
				session.last = work->frame.image;
			}
			if (!work->repeat)
			{
				QByteArray header = makeFrameHeader(OPCODE::BINARY, work->jpegSize, true);
				if (sendMessage_Raw(header) != header.size() ||
					sendMessage_Raw(reinterpret_cast<const char*>(work->jpeg.data()), work->jpegSize) != qint64(work->jpegSize))
				{
					_socket->abort();
					return;
				}
#ifdef __ANDROID__
				++AndroidCapture::previewed;
#endif
			}
		}
		session.storage = std::move(work->jpeg);
	}

	if (!session.pacer.due(now)) return;
	std::unique_lock lock(source->mutex, std::try_to_lock);
	if (!lock || !source->latest) return;
	auto frame = std::move(*source->latest);
	source->latest.reset();
	lock.unlock();
	session.pacer.advance(now);
	if (congested || now - frame.arrived > 100000)
	{
		recordPressure(true);
		++session.skips;
		return;
	}

	// At most two concurrent compressed previews per process. tryStart
	// refuses overload instead of queuing images behind another viewer.
	static QThreadPool pool;
	static const bool configured = [] { pool.setMaxThreadCount(2); pool.setExpiryTimeout(3000); return true; }();
	Q_UNUSED(configured);
	auto work = std::make_shared<PreviewWork>();
	work->frame = std::move(frame);
	work->previous = session.last;
	work->jpeg = std::move(session.storage);
	auto* task = QRunnable::create([work] { work->encode(); });
	if (pool.tryStart(task))
		session.work = std::move(work);
	else
	{
		delete task;
		++session.skips;
		recordPressure(true);
	}
}

WebSocketClient::WebSocketClient(	
	QtHttpRequest* request, QTcpSocket* sock, bool localConnection, QObject* parent)
	: QObject(parent)
	, _socket(sock)
	, _log("WEBSOCKET")
{
	// connect socket; disconnect handled from QtHttpServer
	connect(_socket, &QTcpSocket::readyRead, this, &WebSocketClient::handleWebSocketFrame);

	// QtHttpRequest contains all headers for handshake
	QByteArray secWebSocketKey = request->getHeader(QtHttpHeader::SecWebSocketKey);
	const QString client = request->getClientInfo().clientAddress.toString();

	// Json processor
	_hyperAPI = new HyperAPI(client, _log, localConnection, this);
	connect(_hyperAPI, &HyperAPI::SignalCallbackJsonMessage, this, &WebSocketClient::sendMessage);
	_previewTimer = new QTimer(this);
	_previewTimer->setTimerType(Qt::PreciseTimer);
	connect(_previewTimer, &QTimer::timeout, this, &WebSocketClient::pumpPreview);
	connect(_hyperAPI, &HyperAPI::SignalLivePreview, this, [this](std::shared_ptr<LivePreview> stream) {
		_previewTimer->stop();
		_preview.reset();
		if (stream)
		{
			_preview = std::make_shared<PreviewSender>(std::move(stream));
			_previewTimer->start(3);
		}
	});
	connect(_hyperAPI, &HyperAPI::SignalPerformClientDisconnection, this, [this]() { this->sendClose(CLOSECODE::NORMAL); });

	Debug(_log, "New connection from {:s}", (client));

	// do handshake
	secWebSocketKey += "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
	QByteArray hash = QCryptographicHash::hash(secWebSocketKey, QCryptographicHash::Sha1).toBase64();

	QString data = QString("HTTP/1.1 101 Switching Protocols\r\n")
		+ QString("Upgrade: websocket\r\n")
		+ QString("Connection: Upgrade\r\n")
		+ QString("Sec-WebSocket-Accept: ") + QString(hash.data()) + "\r\n\r\n";

	QByteArray payload = data.toUtf8();
	_socket->write(payload);
	_socket->flush();

	// Init JsonAPI
	_hyperAPI->initialize();
}

void WebSocketClient::handleBinaryMessage(QByteArray& data)
{
	unsigned imgSize = data.size() - 4;
	unsigned width = ((data.at(2) << 8) & 0xFF00) | (data.at(3) & 0xFF);
	unsigned height = imgSize / width;

	if (imgSize % width > 0)
	{
		Error(_log, "data size is not multiple of width");
		return;
	}

	Image<ColorRgb> image;
	image.resize(width, height);

	memcpy(image.rawMem(), data.data() + 4, imgSize);
}

void WebSocketClient::handleWebSocketFrame()
{
	while (_socket->bytesAvailable())
	{
		// we are on no continious reading from socket from call before
		if (!_notEnoughData)
		{
			getWsFrameHeader(&_wsh);
		}

		if (_socket->bytesAvailable() < (qint64)_wsh.payloadLength)
		{
			_notEnoughData = true;
			return;
		}
		_notEnoughData = false;

		QByteArray buf = _socket->read(_wsh.payloadLength);

		if (OPCODE::invalid((OPCODE::value)_wsh.opCode))
		{
			sendClose(CLOSECODE::INV_TYPE, "invalid opcode");
			return;
		}

		// check the type of data frame
		bool isContinuation = false;

		switch (_wsh.opCode)
		{
			case OPCODE::CONTINUATION:
				isContinuation = true;
				// no break here, just jump over to opcode text

			case OPCODE::BINARY:
			case OPCODE::TEXT:
				{
					// check for protocol violations
					if (_onContinuation && !isContinuation)
					{
						sendClose(CLOSECODE::VIOLATION, "protocol violation, somebody sends frames in between continued frames");
						return;
					}

					if (!_wsh.masked && _wsh.opCode == OPCODE::TEXT)
					{
						sendClose(CLOSECODE::VIOLATION, "protocol violation, unmasked text frames not allowed");
						return;
					}

					// unmask data
					for (int i = 0; i < buf.size(); i++)
					{
						buf[i] = buf[i] ^ _wsh.key[i % 4];
					}

					_onContinuation = !_wsh.fin || isContinuation;

					// frame contains text, extract it, append data if this is a continuation
					if (_wsh.fin && !isContinuation) // one frame
					{
						_wsReceiveBuffer.clear();
					}
					_wsReceiveBuffer.append(buf);

					// this is the final frame, decode and handle data
					if (_wsh.fin)
					{
						_onContinuation = false;
						if (_wsh.opCode == OPCODE::TEXT)
						{

							_hyperAPI->handleMessage(QString(_wsReceiveBuffer));
						}
						else
						{
							handleBinaryMessage(_wsReceiveBuffer);
						}
						_wsReceiveBuffer.clear();

					}
				}
				break;

			case OPCODE::CLOSE:
				{
					sendClose(CLOSECODE::NORMAL);
				}
				break;

			case OPCODE::PING:
				{
					// ping received, send pong
					quint8 pong[] = { OPCODE::PONG, 0 };
					_socket->write((const char*)pong, 2);
					_socket->flush();
				}
				break;

			case OPCODE::PONG:
				{
					Error(_log, "Pong received, protocol violation!");
				}
				break;

			default:				
					Warning(_log, "Unexpected {:d}\n{:s}\n", _wsh.opCode, (QString(buf)));
		}
	}
}

void WebSocketClient::sendClose(int status, QString reason)
{
	Debug(_log, "send close: {:d} {:s}", status, (reason));
	ErrorIf(!reason.isEmpty(), _log, "{:s}", (reason));
	_receiveBuffer.clear();
	QByteArray sendBuffer;

	sendBuffer.append(136 + (status - 1000));
	int length = reason.size();
	if (length >= 126)
	{
		sendBuffer.append((length > 0xffff) ? 127 : 126);
		int num_bytes = (length > 0xffff) ? 8 : 2;

		for (int c = num_bytes - 1; c != -1; c--)
		{
			sendBuffer.append(quint8((static_cast<unsigned long long>(length) >> (8 * c)) % 256));
		}
	}
	else
	{
		sendBuffer.append(quint8(length));
	}

	sendBuffer.append(reason.toUtf8());

	_socket->write(sendBuffer);
	_socket->flush();
	_socket->close();
}

qint64 WebSocketClient::sendMessage(const QJsonObject& obj)
{
	if (!_socket || (_socket->state() != QAbstractSocket::ConnectedState))
		return 0;

	// A viewer that sleeps or lost its Wi-Fi keeps the connection open for minutes. Drop its live updates instead of storing them.
	if (_socket->bytesToWrite() > 256 * 1024 && obj["command"].toString().endsWith("-ledstream-update"))
		return 0;

	QJsonDocument writer(obj);
	QByteArray data = writer.toJson(QJsonDocument::Compact) + "\n";

	qint64 payloadWritten = 0;
	quint32 payloadSize = data.size();
	const char* payload = data.data();

	qint32 numFrames = payloadSize / FRAME_SIZE_IN_BYTES + ((quint64(payloadSize) % FRAME_SIZE_IN_BYTES) > 0 ? 1 : 0);

	for (int i = 0; i < numFrames; i++)
	{
		const bool isLastFrame = (i == (numFrames - 1));

		quint64 position = i * FRAME_SIZE_IN_BYTES;
		quint32 frameSize = (payloadSize - position >= FRAME_SIZE_IN_BYTES) ? FRAME_SIZE_IN_BYTES : (payloadSize - position);
		quint8 headerType = (i) ? OPCODE::CONTINUATION : OPCODE::TEXT;
		QByteArray buf = makeFrameHeader(headerType, frameSize, isLastFrame);
		sendMessage_Raw(buf);

		qint64 written = sendMessage_Raw(payload + position, frameSize);
		if (written > 0)
		{
			payloadWritten += written;
		}
		else
		{
			_socket->flush();
			Error(_log, "Error writing bytes to socket: {:s}", (_socket->errorString()));
			break;
		}
	}

	if (payloadSize != payloadWritten)
	{
		Error(_log, "Error writing bytes to socket {:d} bytes from {:d} written", payloadWritten, payloadSize);
		return -1;
	}

	return payloadWritten;
}

void WebSocketClient::getWsFrameHeader(WebSocketHeader* header)
{
	char fin_rsv_opcode, mask_length;
	_socket->getChar(&fin_rsv_opcode);
	_socket->getChar(&mask_length);

	header->fin = (fin_rsv_opcode & BHB0_FIN) == BHB0_FIN;
	header->opCode = fin_rsv_opcode & BHB0_OPCODE;
	header->masked = (mask_length & BHB1_MASK) == BHB1_MASK;
	header->payloadLength = mask_length & BHB1_PAYLOAD;

	// get size of payload
	switch (header->payloadLength)
	{
		case payload_size_code_16bit:
		{
			QByteArray buf = _socket->read(2);
			header->payloadLength = ((buf.at(0) << 8) & 0xFF00) | (buf.at(1) & 0xFF);
		}
		break;

		case payload_size_code_64bit:
		{
			QByteArray buf = _socket->read(8);
			header->payloadLength = 0;
			for (uint i = 0; i < 8; i++)
			{
				header->payloadLength |= ((quint64)(buf.at(i) & 0xFF)) << (8 * (7 - i));
			}
		}
		break;
	}

	// if the data is masked we need to get the key for unmasking
	if (header->masked)
	{
		_socket->read(header->key, 4);
	}
}

qint64 WebSocketClient::sendMessage_Raw(const char* data, quint64 size)
{
	return _socket->write(data, size);
}

qint64 WebSocketClient::sendMessage_Raw(QByteArray& data)
{
	return _socket->write(data.data(), data.size());
}


QByteArray WebSocketClient::makeFrameHeader(quint8 opCode, quint64 payloadLength, bool lastFrame)
{
	QByteArray header;

	if (payloadLength <= 0x7FFFFFFFFFFFFFFFULL)
	{
		//FIN, RSV1-3, opcode (RSV-1, RSV-2 and RSV-3 are zero)
		quint8 byte = static_cast<quint8>((opCode & 0x0F) | (lastFrame ? 0x80 : 0x00));
		header.append(static_cast<char>(byte));

		byte = 0x00;
		if (payloadLength <= 125)
		{
			byte |= static_cast<quint8>(payloadLength);
			header.append(static_cast<char>(byte));
		}
		else if (payloadLength <= 0xFFFFU)
		{
			byte |= 126;
			header.append(static_cast<char>(byte));
			quint16 swapped = qToBigEndian<quint16>(static_cast<quint16>(payloadLength));
			header.append(static_cast<const char*>(static_cast<const void*>(&swapped)), 2);
		}
		else
		{
			byte |= 127;
			header.append(static_cast<char>(byte));
			quint64 swapped = qToBigEndian<quint64>(payloadLength);
			header.append(static_cast<const char*>(static_cast<const void*>(&swapped)), 8);
		}
	}
	else
	{
		Error(_log, "Payload too big!");
	}

	return header;
}
