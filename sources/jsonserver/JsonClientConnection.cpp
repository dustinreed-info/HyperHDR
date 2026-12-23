// project includes
#include <jsonserver/JsonClientConnection.h>
#include <api/HyperAPI.h>

// qt inc
#include <QTcpSocket>
#include <QHostAddress>

JsonClientConnection::JsonClientConnection(QTcpSocket* socket, bool localConnection)
	: QObject()
	, _socket(socket)
	, _receiveBuffer()
	, _log("JSONCLIENTCONNECTION")
{
	_socket->setParent(this);
	connect(_socket, &QTcpSocket::disconnected, this, &JsonClientConnection::disconnected);
	connect(_socket, &QTcpSocket::readyRead, this, &JsonClientConnection::readRequest);
	// create a new instance of JsonAPI
	_hyperAPI = new HyperAPI(socket->peerAddress().toString(), _log, localConnection, this);
	// get the callback messages from JsonAPI and send it to the client
	connect(_hyperAPI, &HyperAPI::SignalCallbackJsonMessage, this, &JsonClientConnection::sendMessage);
	connect(_hyperAPI, &HyperAPI::SignalPerformClientDisconnection, this, [&]() { _socket->close(); });

	_hyperAPI->initialize();
}

void JsonClientConnection::readRequest()
{
	_receiveBuffer += _socket->readAll();
	// raw socket data, handling as usual
	int bytes = _receiveBuffer.indexOf('\n') + 1;
	while (bytes > 0)
	{
		// create message string
		QString message(QByteArray(_receiveBuffer.data(), bytes));

		// remove message data from buffer
		_receiveBuffer = _receiveBuffer.mid(bytes);

		// handle message
		_hyperAPI->handleMessage(message);

		// try too look up '\n' again
		bytes = _receiveBuffer.indexOf('\n') + 1;
	}
}

qint64 JsonClientConnection::sendMessage(QJsonObject message)
{
	if (!_socket || (_socket->state() != QAbstractSocket::ConnectedState))
		return 0;

	// A viewer that sleeps or lost its Wi-Fi keeps the connection open for minutes. Drop its live updates instead of storing them.
	if (_socket->bytesToWrite() > 256 * 1024 && message["command"].toString().endsWith("-ledstream-update"))
		return 0;

	QJsonDocument writer(message);
	QByteArray data = writer.toJson(QJsonDocument::Compact) + "\n";

	return _socket->write(data.data(), data.size());
}

void JsonClientConnection::disconnected()
{
	emit SignalClientConnectionClosed(this);
}
