"""Run the production dashboard poll with in-memory Qt replies and no live devices."""
from pathlib import Path
import os
import shlex
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[2]
SOURCE = (ROOT / 'sources/base/HyperHdrInstance.cpp').read_text()
START = SOURCE.index('void HyperHdrInstance::pollController(')
METHOD = SOURCE[START:SOURCE.index('\n}', START) + 2]

PREFIX = r'''
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QTimer>
#include <cassert>
#include <base/StripDiagnostics.h>

class Reply : public QNetworkReply
{
	QByteArray _body;
public:
	Reply(const QNetworkRequest& request, QObject* owner) : QNetworkReply(owner)
	{
		setRequest(request);
		setUrl(request.url());
		open(QIODevice::ReadOnly);
	}
	qint64 bytesAvailable() const override { return _body.size(); }
	qint64 readData(char* dest, qint64 size) override
	{
		if (_body.isEmpty()) return -1;
		const auto n = qMin(size, qint64(_body.size()));
		memcpy(dest, _body.constData(), n);
		_body.remove(0, n);
		return n;
	}
	void abort() override { setError(OperationCanceledError, "Stopped"); finish(0); }
	void finish(int status, QJsonObject json = {})
	{
		_body = QJsonDocument(json).toJson(QJsonDocument::Compact);
		setAttribute(QNetworkRequest::HttpStatusCodeAttribute, status);
		setFinished(true);
		emit finished();
	}
};

class Fixture : public QNetworkAccessManager
{
public:
	Reply* last = nullptr;
	int requests = 0;
	QNetworkReply* createRequest(Operation op, const QNetworkRequest& req, QIODevice*) override
	{
		assert(op == GetOperation);
		++requests;
		return last = new Reply(req, this);
	}
};

class HyperHdrInstance : public QObject
{
public:
	QElapsedTimer _controllerPoll, _controllerAge, _controllerLegacy, _stripLegacy;
	int _controllerCacheAge = 0;
	QNetworkAccessManager* _diagnosticsNetwork = nullptr;
	QString _controllerHost;
	QJsonObject _controllerSample;
	bool _controllerBusy = false, _pollPending = false;
	void pollController(const QString&, const QString&);
};
'''

TESTS = r'''
int main(int argc, char** argv)
{
	QCoreApplication app(argc, argv);
	Fixture replies;
	HyperHdrInstance target;
	target._diagnosticsNetwork = &replies;
	auto next = [&](QString poll, QString host = "controller.invalid:8080") {
		target._controllerPoll.invalidate();
		target.pollController(host, poll);
		assert(target._controllerBusy);
		return replies.last->url().path();
	};
	QJsonObject response{{"leds", QJsonObject{{"fps", 130}}}, {"uptime", 30}, {"cacheAge", 12},
		{"lm", "DDP"}, {"live", true}, {"ddp", QJsonObject{{"format", "RGBW64"}, {"rx", 120},
			{"delivery", QJsonObject{{"shown", 10}, {"coalesced", 5}, {"ready", 15}, {"cleared", 0}, {"pending", false}}}}}};
	target.pollController("controller.invalid:8080", "off");
	assert(!replies.requests);
	assert(next("auto") == "/json/ddp");
	target.pollController(target._controllerHost, "strips");
	assert(replies.requests == 1);
	replies.last->finish(200, response);
	assert(!target._controllerSample.contains("delivery"));
	target.pollController(target._controllerHost, "strips");
	assert(replies.requests == 1);
	assert(next("strips") == "/json/strips");
	replies.last->finish(200, {{"supported", true}});
	assert(!target._stripLegacy.isValid() && !target._controllerLegacy.isValid());
	assert(next("strips") == "/json/strips");
	response["supported"] = true;
	response["ageMs"] = 1004;
	response["sampleMs"] = 30000;
	response["shows"] = 3188;
	response["buses"] = QJsonArray{};
	replies.last->finish(200, response);
	assert(target._controllerSample.contains("delivery") && target._controllerSample.contains("strips"));
	assert(next("strips") == "/json/strips");
	replies.last->finish(501);
	assert(next("strips") == "/json/ddp");
	assert(replies.last->url().query() == "bins=1");
	replies.last->finish(200, response);
	assert(target._controllerSample.contains("delivery") && !target._controllerSample.contains("strips"));
	assert(next("auto") == "/json/ddp");
	assert(replies.last->url().query().isEmpty());
	replies.last->finish(404);
	assert(next("strips") == "/json/info");
	replies.last->finish(200, response);
	assert(!target._controllerSample.contains("delivery"));
	assert(next("strips","other.invalid") == "/json/strips");
	target.pollController("changed.invalid", "off");
	replies.last->finish(200, response);
	assert(target._controllerSample.isEmpty() && !target._controllerAge.isValid());
	assert(next("info") == "/json/info");
	replies.last->finish(200,response);
	assert(target._controllerCacheAge == 0);
}
'''


def main():
    qt = 'Qt6' if subprocess.run(['pkg-config', '--exists', 'Qt6Network']).returncode == 0 else 'Qt5'
    flags = subprocess.check_output(['pkg-config', '--cflags', '--libs', qt+'Network', qt+'Core'], text=True)
    with tempfile.TemporaryDirectory() as tmp:
        source = Path(tmp) / 'poll.cpp'
        exe = Path(tmp) / 'poll'
        source.write_text(PREFIX + METHOD + TESTS)
        subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', '-fPIC', '-Wall', '-Wextra',
                        '-I', ROOT/'include', source, *shlex.split(flags), '-o', exe], check=True)
        subprocess.run([exe], check=True, timeout=10)
    print('Controller polling, coalescing, sampler startup, fallback and host switch passed')


if __name__ == '__main__':
    main()
