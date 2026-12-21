// Optional secondary output. Protocol and layouts are based on the community
// xled-docs REST and realtime references listed in tests/twinkly/README.md.
#include <base/TwinklyTree.h>
#include <QEventLoop>
#include <QHostAddress>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QThread>
#include <QTimer>
#include <QUdpSocket>
#include <QVersionNumber>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <vector>

namespace {
using Clock = std::chrono::steady_clock;
using Ms = std::chrono::milliseconds;
using Pixel = std::array<float,3>;
constexpr int Width = 16, Height = 9, Payload = 900;
constexpr auto Expiry = Ms(1500);
// A saved map on the null output permits an offline preview. Never interpret
// this mode as permission to contact either physical controller.
bool offline(const QJsonObject& cfg)
{
	return cfg.value("type")=="file" && cfg.value("output")=="/dev/null" &&
		cfg.value("twinklyPreviewOnly").toBool();
}
struct Grid {
	std::array<Pixel, Width * Height> points{};
	Clock::time_point time{};
	unsigned epoch = 0;
};
struct Position { float x, y; };

QString macId(QString s)
{
	s.remove(':').remove('-');
	static const QRegularExpression pattern("^[0-9A-Fa-f]{12}$");
	return pattern.match(s).hasMatch() ? s.toUpper() : QString{};
}

bool validAddress(const QString& value)
{
	QHostAddress address;
	if (!address.setAddress(value) || address.protocol() != QAbstractSocket::IPv4Protocol ||
		address.toString() != value) return false;
#ifdef TWINKLY_LOOPBACK_TEST
	return address == QHostAddress::LocalHost;
#else
	const quint32 ip = address.toIPv4Address();
	return (ip & 255) != 255 && (ip >> 24 == 10 || ip >> 20 == 0xac1 || ip >> 16 == 0xc0a8);
#endif
}

// The sampled grid is the only picture data copied off the instance thread.
// Sparse samples cost the same at all input sizes. Respect the active picture crop.
Grid sample(const unsigned char* rgb, int width, int height, const QJsonArray& crop)
{
	Grid result;
	int top = 0, left = 0, w = width, h = height;
	if (crop.size() == 4) {
		const int t = crop.at(0).toInt(), b = crop.at(1).toInt();
		const int l = crop.at(2).toInt(), r = crop.at(3).toInt();
		if (t >= 0 && b >= 0 && l >= 0 && r >= 0 && t < height-b && l < width-r) {
			top = t; left = l; w -= l+r; h -= t+b;
		}
	}
	for (int y=0; y<Height*3; ++y) {
		const int row = top + (2*y+1)*h/(Height*6);
		for (int x=0; x<Width*3; ++x) {
			const int col = left + (2*x+1)*w/(Width*6);
			const auto* src = rgb + (size_t(row)*width+col)*3;
			auto& cell = result.points[y/3*Width+x/3];
			for (int k=0; k<3; ++k) cell[k] += src[k]/9.f;
		}
	}
	return result;
}

// Blend adjacent samples for continuous gradients, even on irregularly wrapped strings.
Pixel mix(const Pixel& a, const Pixel& b, float t)
{
	Pixel p{};
	for (int k=0; k<3; ++k) p[k] = a[k]+(b[k]-a[k])*t;
	return p;
}

Pixel at(const Grid& grid, const Position& p)
{
	const float x=p.x*(Width-1), y=p.y*(Height-1);
	const int i=int(x), j=int(y);
	auto row = [&](int v) {
		return mix(grid.points[v*Width+i], grid.points[v*Width+std::min(i+1, Width-1)], x-i);
	};
	return mix(row(j), row(std::min(j+1, Height-1)), y-j);
}

// Project front-facing 3D coordinates onto the picture. Trim extreme coordinate
// outliers so one misplaced point cannot compress the rest of the tree.
std::vector<Position> positions(const QJsonObject& layout, int count, int angle)
{
	const auto source = layout.value("source").toString().toLower();
	const bool volume = source == "3d";
	const auto coordinates = layout.value("coordinates").toArray();
	if ((!volume && source != "2d") || layout.value("synthesized").toBool() ||
		coordinates.size()!=count) return {};
	const float radians = angle * 0.01745329252f;
	std::vector<Position> pts;
	std::vector<float> xs, ys;
	for (const auto& point : coordinates) {
		const auto raw = point.toObject();
		if (!raw["x"].isDouble() || !raw["y"].isDouble() || (volume && !raw["z"].isDouble())) return {};
		const double u=raw["x"].toDouble(), v=raw["y"].toDouble(), z=raw["z"].toDouble();
		if (!(std::abs(u)<1000 && std::abs(v)<1000 && std::abs(z)<1000)) return {};
		const float x = volume ? float(u*std::cos(radians)+z*std::sin(radians)) : float(u);
		pts.push_back({x, float(v)});
		xs.push_back(x); ys.push_back(float(v));
	}
	std::sort(xs.begin(), xs.end());
	std::sort(ys.begin(), ys.end());
	const int low=count/100, high=count-low-1;
	const float w=xs[high]-xs[low], h=ys[high]-ys[low];
	if (h<0.0001f) return {};
	for (auto& p : pts) {
		p.x = w<0.0001f ? .5f : std::clamp((p.x-xs[low])/w,0.f,1.f);
		p.y = 1.f-std::clamp((p.y-ys[low])/h,0.f,1.f);
	}
	return pts;
}

struct Painter {
	std::vector<Position> points;
	std::vector<Pixel> previous;
	QByteArray bytes;
	int stride=3;
	int count=0;
	float level=.25f;
	bool mirrorX=false;
	QString style;
	unsigned long frame=0;

	void reset()
	{
		frame=0;
		previous.assign(count, Pixel{});
		bytes.resize(count*stride);
	}

	// Cinematic favors broad horizontal bands. Spatial follows each mapped
	// bulb. Festive adds gentle, staggered highlights only where the scene is lit.
	void render(const Grid& grid, int fps)
	{
		std::array<Pixel, Height> bands{};
		Pixel global{};
		for (int y=0; y<Height; ++y) {
			float total=0;
			for (int x=0; x<Width; ++x) {
				auto p=grid.points[y*Width+x];
				auto range=std::minmax_element(p.begin(), p.end());
				float weight=1.f+(*range.second-*range.first)/100.f;
				for (int k=0; k<3; ++k) bands[y][k]+=weight*p[k];
				total+=weight;
			}
			for (int k=0; k<3; ++k) {
				bands[y][k]/=total;
				global[k]+=bands[y][k]/Height;
			}
		}
		const bool spatial=style=="Spatial", festive=style=="Festive";
		const float blend=1.f-std::exp(-1.f/(fps*(spatial ? .080f : .19f)));
		auto* out=reinterpret_cast<unsigned char*>(bytes.data());
		for (int i=0; i<count; ++i) {
			Pixel target=global;
			if (!points.empty()) {
				Position p=points[i];
				// Reverse sampling only. Keep preview dots at physical bulb positions.
				if (mirrorX) p.x=1.f-p.x;
				const float y=p.y*(Height-1);
				Pixel wide=mix(bands[int(y)],bands[std::min(int(y)+1,Height-1)],y-int(y));
				target=mix(mix(wide,global,.12f),at(grid,p),spatial ? 1.f : .28f);
			}
			if (festive) {
				const float pulse=std::max(0.f, (std::sin(i*47.13f+float(frame)/fps*(1.2f+(i%7)*.19f))-.88f)/.12f);
				const float peak=*std::max_element(target.begin(),target.end());
				target=mix(target,Pixel{peak,peak,peak},.35f*pulse);
				for (auto& c:target) c*=.67f+.33f*pulse;
			}
			// Picture values are gamma encoded, so sending them unchanged gives
			// pale colors on LEDs. Square the channel ratios but keep the
			// strongest channel. A full gamma curve would black out dark scenes.
			const float top=std::max(1.f,*std::max_element(target.begin(),target.end()));
			for (auto& c:target) c=c<2.f ? 0.f : c*c/top*level;
			auto& p=previous[i];
			p=mix(p,target,blend);
			auto quant=[](float c) { return static_cast<unsigned char>(std::clamp(int(c+.5f),0,255)); };
			const float white=stride==4 ? *std::min_element(p.begin(),p.end()) : 0.f;
			if (stride==4) *out++=quant(white);
			for (float c:p) *out++=quant(c-white);
		}
		++frame;
	}
};

// Only consumer firmware with version 3 realtime packets is supported here.
struct Session {
	QNetworkAccessManager http;
	QUdpSocket udp;
	QHostAddress address;
	QByteArray token;
	Clock::time_point renew{};
	QString savedMode;
	QJsonValue savedId, savedUnique;
	bool owned=false, offOnIdle=false;
	int missedReads=0, renewals=0;
	QString identity;
	std::array<Clock::time_point,5> renewalTimes{};
	bool denied=false;
	bool limited=false;
	bool transient=false;
	bool expired=false;
	// Set when leaving realtime mode could not be confirmed. The tree may still
	// be in the realtime session this worker started.
	bool orphaned=false;
	Clock::time_point orphanedAt{};
	QByteArray coordinates;
	QString lastError;
	int fps=14;
	Painter painter;

	explicit Session(const QString& host) : address(host)
	{
		http.setProxy(QNetworkProxy::NoProxy);
		udp.setProxy(QNetworkProxy::NoProxy);
	}

	// This loop runs only on the output worker. No redirect, proxy or unbounded
	// response may carry the device token outside the configured controller.
	QJsonObject ask(const QString& path, QJsonObject body={}, int timeoutMs=1300)
	{
#ifdef TWINKLY_LOOPBACK_TEST
		const QString port=":17776";
#else
		const QString port;
#endif
		QNetworkRequest req(QUrl("http://"+address.toString()+port+"/xled/v1/"+path));
		req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
		req.setRawHeader("Connection","close");
		req.setHeader(QNetworkRequest::ContentTypeHeader,"application/json");
		if (!token.isEmpty()) req.setRawHeader("X-Auth-Token",token);
		auto* reply=body.isEmpty() ? http.get(req) : http.post(req,QJsonDocument(body).toJson(QJsonDocument::Compact));
		QEventLoop loop;
		QTimer timeout;
		timeout.setSingleShot(true);
		reply->setReadBufferSize(512*1024+1);
		QObject::connect(reply,&QNetworkReply::finished,&loop,&QEventLoop::quit);
		QObject::connect(&timeout,&QTimer::timeout,&loop,&QEventLoop::quit);
		timeout.start(timeoutMs);
		if (!reply->isFinished()) loop.exec();
		QJsonObject data;
		const int status=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
		transient=!reply->isFinished() || !status || (status>=500 && status<=599);
		expired=status==401;
		if (reply->isFinished() && reply->error()==QNetworkReply::NoError && status==200 &&
			reply->bytesAvailable()<=512*1024) {
			data=QJsonDocument::fromJson(reply->readAll()).object();
			if (data["code"].toInt()!=1000) {
				lastError=QString("Device code %1").arg(data["code"].toInt());
				data={};
			}
		} else {
			lastError=!reply->isFinished() ? "Timeout" : status ? QString("HTTP %1").arg(status) :
				QString("Network error %1").arg(int(reply->error()));
			reply->abort();
		}
		delete reply;
		return data;
	}

	// A missed poll is not a mode change. Retry reads only, with a bounded
	// delay. Never replay a write or log a response body or session token.
	QJsonObject readMode(int attempts=3)
	{
		if (denied) return {};
		for (int i=0; i<attempts; ++i) {
			if (i) QThread::msleep(80*i);
			const auto result=ask("led/mode",{},400);
			if (!result.value("mode").toString().isEmpty()) return result;
			if (!result.isEmpty()) lastError="Missing mode";
			++missedReads;
			if (expired) {
				// The tree accepts one login at a time, so another client has
				// just taken over the token. Let its short poll finish first.
				// Logging in at once would make both sides cancel each other.
				if (renewals) QThread::msleep(600);
				if (!renewSession()) return {};
				const auto after=ask("led/mode",{},500);
				if (!after.value("mode").toString().isEmpty()) return after;
				++missedReads;
				if (transient) continue;
				denied=true;
				return {};
			}
			if (lastError=="HTTP 403") { denied=true; return {}; }
		}
		return {};
	}

	bool matches(const QJsonObject& info, const QString& mac) const
	{
		return !mac.isEmpty() && macId(info.value("mac").toString())==mac &&
			info.value("product_name").toString().startsWith("Twinkly",Qt::CaseInsensitive);
	}

	QString authorize()
	{
		token.clear();
		QByteArray nonce;
		for (int i=0;i<8;++i) {
			const quint32 random=QRandomGenerator::system()->generate();
			nonce.append(reinterpret_cast<const char*>(&random),4);
		}
		auto login=ask("login",{{"challenge",QString::fromLatin1(nonce.toBase64())}});
		token=login["authentication_token"].toString().toLatin1();
		const auto challenge=login["challenge-response"].toString();
		const auto raw=QByteArray::fromBase64(token);
		if (raw.size()!=8 || raw.toBase64()!=token || challenge.isEmpty() ||
			ask("verify",{{"challenge-response",challenge}}).isEmpty()) return "Twinkly authorization failed";
		const auto ttl=login["authentication_token_expires_in"].toInt(3600);
		renew=Clock::now()+std::chrono::seconds(std::clamp(ttl,60,86400)-30);
		const auto sync=ask("led/movie/config").value("sync").toObject().value("mode").toString();
		if (sync!="none") return "Requires a standalone tree";
		return {};
	}

	// A controller may invalidate a session before its advertised lifetime.
	// Rate limit challenges and recheck identity and standalone mode before
	// reading back ownership. Never repeat a mode POST.
	bool renewSession()
	{
		const auto now=Clock::now();
		auto& oldest=renewalTimes[size_t(renewals)%renewalTimes.size()];
		limited=oldest!=Clock::time_point{} && now-oldest<Ms(15000);
		if (denied || identity.isEmpty() || limited) {
			denied=true;
			return false;
		}
		token.clear();
		const auto info=ask("gestalt");
		if (!matches(info,identity) || info["number_of_led"].toInt()!=painter.count ||
			info["bytes_per_led"].toInt()!=painter.stride || !authorize().isEmpty()) {
			denied=true;
			token.clear();
			return false;
		}
		oldest=now;
		++renewals;
		return true;
	}

	QString setup(const QJsonObject& cfg, const QString& mac)
	{
		token.clear();
		denied=false;
		offOnIdle=cfg.value("twinklyOffOnIdle").toBool();
		painter.mirrorX=cfg.value("twinklyMirrorX").toBool();
		const auto info=ask("gestalt");
		if (info.isEmpty()) return "Controller unreachable";
		if (!matches(info,mac)) return "Controller identity mismatch";
		const auto version=QVersionNumber::fromString(ask("fw/version").value("version").toString());
		if (version.majorVersion()!=2 || version<QVersionNumber(2,4,14) || info["fw_family"].toString()=="D")
			return "Requires Twinkly realtime v3";
		painter.count=info["number_of_led"].toInt();
		painter.stride=info["bytes_per_led"].toInt();
		if (painter.count<1 || painter.count>4096 ||
			!((painter.stride==3 && info["led_profile"].toString()=="RGB") ||
			(painter.stride==4 && info["led_profile"].toString()=="RGBW"))) return "Unsupported LED profile";
		const double reported=info["frame_rate"].toDouble(14);
		if (reported<1 || reported>240) return "Invalid frame rate";
		fps=std::min(std::clamp(cfg["twinklyFps"].toInt(14),1,30),int(reported));
		painter.level=std::clamp(cfg["twinklyBrightness"].toInt(20),1,50)*.01f;
		painter.style=cfg["twinklyStyle"].toString("Cinematic");
		identity=mac;
		const auto issue=authorize();
		if (!issue.isEmpty()) return issue;
		const auto layout=ask("led/layout/full");
		if (layout.isEmpty()) return "No tree layout";
		painter.points=positions(layout,painter.count,std::clamp(cfg["twinklyAngle"].toInt(),-180,180));
		QByteArray geometry;
		geometry.reserve(painter.count*2);
		for (const auto& p:painter.points) {
			geometry.append(char(std::lround(p.x*255)));
			geometry.append(char(std::lround(p.y*255)));
		}
		coordinates=geometry.toBase64();
		return {};
	}

	// Restore only a mode taken by this session. Respect changes made in the
	// Twinkly app and never save a movie, edit brightness or replace the map.
	bool restore(bool idle=false)
	{
		if (!owned) return true;
		orphaned=!release(idle);
		if (orphaned) orphanedAt=Clock::now();
		return !orphaned;
	}

	// Only a recent unfinished handoff may be resumed. Later realtime sessions
	// are assumed to belong to another sender.
	bool resumable()
	{
		if (orphaned && Clock::now()-orphanedAt>std::chrono::minutes(10)) orphaned=false;
		return orphaned;
	}

	bool release(bool idle)
	{
		owned=false;
		const auto current=readMode();
		const auto mode=current.value("mode").toString();
		if (mode.isEmpty()) return false;
		const bool turnOff=idle && offOnIdle;
		const QString target=turnOff ? QStringLiteral("off") : savedMode;
		auto matchesSaved=[&](const QJsonObject& value) {
			if (turnOff) return value.value("mode")=="off";
			return value.value("mode")==savedMode && (savedId.isUndefined() || value.value("id")==savedId) &&
				(savedUnique.isUndefined() || value.value("unique_id")==savedUnique);
		};
		if (mode!="rt") return mode!=target || matchesSaved(current);
		// A response can precede the movie ID update. Issue one command only,
		// then poll for convergence without overwriting another controller.
		ask("led/mode",{{"mode",target}},600);
		for (unsigned attempt=0; attempt<4; ++attempt) {
			if (attempt) QThread::msleep(120*attempt);
			const auto verify=readMode(1);
			const auto actual=verify.value("mode").toString();
			if (!actual.isEmpty() && actual!="rt" && actual!=target) return true;
			if (matchesSaved(verify)) return true;
			if (verify.isEmpty() && (lastError=="HTTP 401" || lastError=="HTTP 403")) break;
		}
		return false;
	}

	bool send()
	{
		const auto auth=QByteArray::fromBase64(token);
		const auto& frame=painter.bytes;
#ifdef TWINKLY_LOOPBACK_TEST
		constexpr quint16 port=17777;
#else
		constexpr quint16 port=7777;
#endif
		char packet[12+Payload]={3};
		std::copy_n(auth.constData(),8,packet+1);
		for (int i=0; i<frame.size(); i+=Payload) {
			const int length=std::min(Payload,int(frame.size())-i);
			packet[11]=char(i/Payload);
			std::copy_n(frame.constData()+i,length,packet+12);
			if (udp.writeDatagram(packet,12+length,address,port)!=12+length) return false;
		}
		return true;
	}
};
} // namespace

// Latest-only handoff. A slow controller never stalls or queues captured images.
class TwinklyTree::Worker final : public QThread
{
public:
	explicit Worker(const QJsonObject& settings)
	{
		configure(settings);
	}

	// Serialize controller changes behind the previous restore on this worker.
	// WLED and the capture thread never wait for a tree HTTP request on save.
	void configure(const QJsonObject& settings)
	{
		std::lock_guard<std::mutex> lock(guard);
		if (pending==settings) return;
		pending=settings;
		enabled=offline(settings) || (settings.value("type")=="wled" && settings.value("twinklyEnabled").toBool());
		lastSent={};
		latest.time={};
		++latest.epoch;
		lastSample={};
		changed=true;
		wake.notify_one();
	}

	void stop()
	{
		std::lock_guard<std::mutex> lock(guard);
		stopping=true;
		wake.notify_one();
	}

	void submit(const unsigned char* rgb, unsigned w, unsigned h, const QJsonArray& crop)
	{
		const auto now=Clock::now();
		if (!enabled || !rgb || !w || !h || w>16384 || h>16384) return;
		unsigned epoch;
		{
			std::lock_guard<std::mutex> lock(guard);
			if (now-lastSample<Ms(32)) return;
			lastSample=now;
			epoch=latest.epoch;
		}
		auto grid=sample(rgb,int(w),int(h),crop);
		grid.time=now;
		std::lock_guard<std::mutex> lock(guard);
		if (epoch!=latest.epoch) return;
		grid.epoch=epoch;
		latest=grid;
	}

	void clear()
	{
		std::lock_guard<std::mutex> lock(guard);
		lastSent={};
		latest.time={};
		lastSample={};
		++latest.epoch;
	}

	QJsonObject status()
	{
		std::lock_guard<std::mutex> lock(guard);
		return report;
	}

	// One complete submitted frame, never the login token, movie IDs or source pixels.
	QJsonObject preview()
	{
		std::lock_guard<std::mutex> lock(guard);
		auto result=report;
		const auto age=std::chrono::duration_cast<Ms>(Clock::now()-lastSent);
		if (lastSent!=Clock::time_point{} && age<Ms(750) && enabled &&
			(report.value("state")=="Streaming" || report.value("state")=="Preview only")) {
			result["ageMs"]=int(age.count());
			result["xy"]=QString::fromLatin1(geometry);
			result["pixels"]=QString::fromLatin1(colors.toBase64());
		}
		return result;
	}

private:
	QByteArray geometry, colors;
	Clock::time_point lastSent{};
	QJsonObject pending, report{{"state","Waiting for picture"}};
	std::atomic_bool enabled{false}, changed{false}, stopping{false};
	std::condition_variable wake;
	std::mutex guard;
	Grid latest;
	Clock::time_point lastSample{};
	int sent=0, failures=0, calculated=0;

	bool fresh(Grid& output)
	{
		std::lock_guard<std::mutex> lock(guard);
		output=latest;
		return !changed && !stopping && output.time!=Clock::time_point{} && Clock::now()-output.time<Expiry;
	}

	void state(const QString& title, const Session& session, const Grid* submitted=nullptr)
	{
		std::lock_guard<std::mutex> lock(guard);
		if (submitted && submitted->epoch==latest.epoch && !changed && !stopping) {
			geometry=session.coordinates;
			colors.resize(session.painter.bytes.size());
			std::memcpy(colors.data(),session.painter.bytes.constData(),size_t(colors.size()));
			lastSent=Clock::now();
		} else lastSent={};
		report={{"state",title},{"sent",sent},{"calculated",calculated},{"errors",failures},{"fpsLimit",session.fps},
			{"renewals",session.renewals},{"style",session.painter.style},{"stride",session.painter.stride},
			{"brightness",int(std::lround(session.painter.level*100))},
			{"mirrored",session.painter.mirrorX},{"offOnIdle",session.offOnIdle},
			{"missedReads",session.missedReads},{"lastError",session.lastError},
			{"leds",session.painter.count},{"mapped",!session.painter.points.empty()}};
	}

	void run() override
	{
		for (;;) {
			std::unique_lock<std::mutex> lock(guard);
			wake.wait(lock,[this]{return stopping || changed;});
			if (stopping) return;
			changed=false;
			if (!enabled) {
				if (!report.value("state").toString().startsWith("Check tree mode"))
					report={{"state","Disabled"}};
				continue;
			}
			const auto cfg=pending;
			report={{"state","Waiting for picture"}};
			lock.unlock();
			stream(cfg);
		}
	}

	// Render from an exported projection using the same painter. This path
	// has no session login, mode change, output datagram or restore call.
	void simulate(const QJsonObject& cfg)
	{
		Session local(QStringLiteral("127.0.0.1"));
		const auto encoded=cfg.value("twinklyMap").toString().toLatin1();
		const auto xy=QByteArray::fromBase64(encoded);
		if (xy.isEmpty() || xy.size()>8192 || xy.size()%2 || xy.toBase64()!=encoded) {
			state("Check preview map",local);
			return;
		}
		local.coordinates=encoded;
		auto& painter=local.painter;
		painter.count=int(xy.size()/2);
		for (int i=0;i<painter.count;++i)
			painter.points.push_back({quint8(xy.at(i*2))/255.f, quint8(xy.at(i*2+1))/255.f});
		local.fps=std::clamp(cfg.value("twinklyFps").toInt(14),1,30);
		painter.style=cfg.value("twinklyStyle").toString("Cinematic");
		painter.mirrorX=cfg.value("twinklyMirrorX").toBool();
		painter.level=std::clamp(cfg.value("twinklyBrightness").toInt(20),1,50)*.01f;
		Grid grid;
		bool active=false;
		unsigned epoch=0;
		while (!stopping && !changed) {
			if (fresh(grid)) {
				if (!active || epoch!=grid.epoch) painter.reset();
				epoch=grid.epoch;
				active=true;
				painter.render(grid,local.fps);
				++calculated;
				state("Preview only",local,&grid);
			} else if (active) {
				active=false;
				state("Waiting for picture",local);
			}
			msleep(active ? (1000+local.fps-1)/local.fps : 40);
		}
	}

	// No network activity until an authorized source supplies picture data.
	// Check the selected mode periodically and yield if another client takes over.
	void stream(const QJsonObject& cfg)
	{
		if (offline(cfg)) return simulate(cfg);
		const QString host=cfg["twinklyHost"].toString().trimmed();
		const QString mac=macId(cfg["twinklyMac"].toString().trimmed());
		Session session(host);
		if (!validAddress(host) || mac.isEmpty()) {
			state("Check tree IP and MAC",session);
			return;
		}
		Grid grid;
		bool ready=false, manual=false;
		unsigned recoveries=0, setbacks=0;
		Clock::time_point next{},check{},retry{};
		unsigned epoch=0;
		// Start over with a new login after a growing delay (5 to 60 seconds).
		// A tree that lost power or Wi-Fi comes back without a settings change.
		auto backoff=[&](const QString& title) {
			++failures;
			ready=false;
			recoveries=0;
			retry=Clock::now()+Ms(std::min(5000<<std::min(setbacks++,4u),60000));
			state(title,session);
		};
		while (!stopping && !changed) {
			const auto now=Clock::now();
			if (!fresh(grid) || (session.owned && epoch!=grid.epoch)) {
				if (session.owned) {
					if (session.restore(true)) {
						state("Waiting for picture",session);
						recoveries=setbacks=0;
						retry={};
					} else backoff("Check tree mode after disconnect");
				} else if (now>=retry && session.resumable()) {
					// Finish the earlier handoff so the tree is not left in realtime mode.
					ready=ready || session.setup(cfg,mac).isEmpty();
					const auto mode=ready ? session.readMode().value("mode").toString() : QString{};
					session.owned=mode=="rt";
					if (mode.isEmpty() || !session.restore(true)) backoff("Check tree mode after disconnect");
					else {
						session.orphaned=false;
						setbacks=0;
						retry={};
						state("Waiting for picture",session);
					}
				}
				manual=false;
				msleep(40);
				continue;
			}
			if (manual || now<retry) { msleep(60); continue; }
			if (!ready || now>=session.renew) {
				if (session.owned && !session.restore()) {
					backoff("Check tree mode after disconnect");
					continue;
				}
				state("Connecting to tree",session);
				const auto error=session.setup(cfg,mac);
				ready=error.isEmpty();
				if (!ready) {
					backoff(error);
					// These need different settings or hardware. Trying again cannot help.
					if (QStringList{"Controller identity mismatch","Requires Twinkly realtime v3",
						"Unsupported LED profile","Invalid frame rate"}.contains(error)) return;
				}
				continue;
			}
			if (!session.owned) {
				if (!session.matches(session.ask("gestalt"),mac)) {
					backoff("Tree unavailable or changed");
					continue;
				}
				auto mode=session.readMode();
				const QString before=mode.value("mode").toString();
				if (before.isEmpty()) {
					backoff("Tree unavailable");
					continue;
				}
				if (before=="rt" && session.resumable()) {
					// Still in the session this worker could not close. Carry on with it.
					session.owned=true;
					session.orphaned=false;
					session.painter.reset();
					epoch=grid.epoch;
					check=Clock::now()+Ms(2500);
					next=Clock::now();
					continue;
				}
				session.orphaned=false;
				if (!QStringList{"off","demo","movie","playlist","effect","color"}.contains(before)) {
					// Never take over another sender. Look again in case it finishes.
					state("Tree busy or mode unavailable",session);
					retry=Clock::now()+Ms(10000);
					continue;
				}
				if (!fresh(grid)) continue;
				epoch=grid.epoch;
				session.savedMode=before;
				session.savedId=mode.value("id");
				session.savedUnique=mode.value("unique_id");
				session.painter.reset();
				session.owned=true;
				if (session.ask("led/mode",{{"mode","rt"}}).isEmpty() ||
					session.readMode().value("mode").toString()!="rt") {
					backoff(session.restore() ? "Tree refused realtime" : "Check tree mode");
					continue;
				}
				check=Clock::now()+Ms(2500);
				next=Clock::now();
				continue;
			}
			if (now>=check) {
				// A failed status poll pauses UDP. Retry only reads, with the
				// original identity and ownership, before accepting another frame.
				if (recoveries && session.denied) {
					session.denied=false;
					session.renewSession();
				}
				const auto current=session.readMode().value("mode").toString();
				if (current!="rt") {
					if (current.isEmpty()) {
						if ((session.expired || session.transient) && recoveries<(session.expired ? 4 : 2)) {
							++recoveries;
							retry=Clock::now()+Ms(session.limited ? 8100 : session.denied ? 700 : 1000*recoveries);
							state("Rechecking tree mode",session);
							continue;
						}
						backoff(session.restore() ? "Tree connection lost" : "Check tree mode");
						continue;
					}
					session.owned=false;
					manual=true;
					state("Twinkly mode changed",session);
				}
				recoveries=setbacks=0;
				check=Clock::now()+Ms(session.renewals ? 500 : 2500);
				continue;
			}
			if (now<next) { msleep(3); continue; }
			session.painter.render(grid,session.fps);
			if (!fresh(grid) || epoch!=grid.epoch) continue;
			if (!session.send()) {
				backoff(session.restore() ? "Tree send failed" : "Check tree mode");
				continue;
			}
			++sent;
			state("Streaming",session,&grid);
			next=now+std::chrono::microseconds((1000000+session.fps-1)/session.fps);
		}
		if (!session.restore(true)) {
			++failures;
			state("Check tree mode after disconnect",session);
		}
	}
};

// Split before comparing or passing settings to the primary device driver.
QJsonObject TwinklyTree::takeSettings(QJsonObject& device)
{
	QJsonObject tree{{"type",device.value("type")},{"output",device.value("output")}};
	for (const char* key:{"twinklyEnabled","twinklyHost","twinklyMac","twinklyBrightness",
		"twinklyStyle","twinklyAngle","twinklyFps","twinklyPreviewOnly","twinklyMap",
		"twinklyOffOnIdle","twinklyMirrorX"})
		if (device.contains(key)) tree.insert(key,device.take(key));
	return tree;
}

std::unique_ptr<TwinklyTree> TwinklyTree::create(const QJsonObject& settings)
{
	if (!offline(settings) && (settings.value("type").toString()!="wled" || !settings.value("twinklyEnabled").toBool())) return {};
	return std::unique_ptr<TwinklyTree>(new TwinklyTree(settings));
}

TwinklyTree::TwinklyTree(const QJsonObject& settings) : _worker(std::make_unique<Worker>(settings))
{
	_worker->start();
}

TwinklyTree::~TwinklyTree()
{
	_worker->stop();
	_worker->wait();
}

void TwinklyTree::submit(const unsigned char* rgb, unsigned width, unsigned height, const QJsonArray& crop)
{
	_worker->submit(rgb,width,height,crop);
}

void TwinklyTree::clear() { _worker->clear(); }
void TwinklyTree::configure(const QJsonObject& settings) { _worker->configure(settings); }
QJsonObject TwinklyTree::preview() const { return _worker->preview(); }
QJsonObject TwinklyTree::status() const { return _worker->status(); }
