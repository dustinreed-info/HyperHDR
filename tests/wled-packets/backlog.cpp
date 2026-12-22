// A slow instance must skip old pictures, keep the last one of every source and
// keep the order of other events. The posts below mirror the two connections in
// HyperHdrInstance::start.
#include <base/FrameBacklog.h>
#include <QCoreApplication>
#include <QThread>
#include <cstdio>
#include <cstdlib>
#include <vector>
#define CHECK(x) do { if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

static std::atomic<int> live{0}, peak{0};
struct Picture
{
	int id;
	explicit Picture(int i) : id(i) { int now = ++live, was = peak; while (now > was && !peak.compare_exchange_weak(was, now)); }
	~Picture() { --live; }
};

struct Run { std::vector<int> shown[2]; int peak; };

static Run flood(int frames, int sendUs, int workUs, bool skip, int uncounted = 0)
{
	Run run; QObject target; QThread thread; FrameBacklog backlog;
	target.moveToThread(&thread); thread.start(); peak = 0;
	const auto count = backlog.counter();
	for (int i = 0; i < frames; ++i)
	{
		const int source = i % 10 == 9;   // a second, slower source
		const int priority = source ? 240 : 150;
		auto picture = std::make_shared<Picture>(i);
		QMetaObject::invokeMethod(&target, [&, picture, source, priority] {
			if (backlog.superseded(priority) && skip) return;
			run.shown[source].push_back(picture->id);
			QThread::usleep(workUs);
		}, Qt::QueuedConnection);
		if (i >= uncounted) count(priority);
		picture.reset();
		QThread::usleep(sendUs);
	}
	QMetaObject::invokeMethod(&target, [] {}, Qt::BlockingQueuedConnection);
	thread.quit(); thread.wait(); run.peak = peak;
	CHECK(live == 0);
	return run;
}

int main(int argc, char** argv)
{
	QCoreApplication app(argc, argv);
	const auto old = flood(300, 1000, 5000, false), now = flood(300, 1000, 5000, true);
	std::printf("slow instance, pictures waiting at once: %d without skipping, %d with it\n", old.peak, now.peak);
	CHECK(old.peak > 100 && now.peak < 40);
	CHECK(now.shown[0].back() == 298 && now.shown[1].back() == 299);
	for (const auto& shown : now.shown) CHECK(shown.size() > 5 && std::is_sorted(shown.begin(), shown.end()));

	// A fast instance shows practically every picture.
	const auto fast = flood(300, 1000, 10, true);
	CHECK(fast.shown[0].size() + fast.shown[1].size() > 285);

	// Pictures that arrive before counting starts never block later ones.
	const auto early = flood(300, 1000, 10, true, 3);
	CHECK(early.shown[0].back() == 298 && early.shown[0].size() + early.shown[1].size() > 285);

	// Skipping an old picture must not move one across a clear event.
	FrameBacklog backlog; const auto count = backlog.counter(); std::vector<int> events;
	auto frame = [&](int id) { count(150); return [&, id] { if (!backlog.superseded(150)) events.push_back(id); }; };
	const auto a = frame(1); const auto clear = [&] { events.push_back(0); }; const auto b = frame(2);
	a(); clear(); b();
	CHECK((events == std::vector<int>{0, 2}));

	// The counters may wrap.
	FrameBacklog wrap; const auto tick = wrap.counter();
	for (int i = 0; i < 70000; ++i) { tick(-1); CHECK(!wrap.superseded(255)); }
	std::puts("frame backlog: all checks passed");
}
