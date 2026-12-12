#include <blackborder/BlackBorderDetector.h>
#include <chrono>
#include <iostream>
#include <limits>
#include <string>

namespace
{
	unsigned checks = 0;
	unsigned failures = 0;

	// Paint rectangular subtitles and picture details into synthetic capture frames.
	void paint(Image<ColorRgb>& image, unsigned left, unsigned top, unsigned right, unsigned bottom, const ColorRgb& color)
	{
		for (unsigned y = top; y < bottom; ++y)
			for (unsigned x = left; x < right; ++x)
				image(x, y) = color;
	}

	// Build a frame with independent top/bottom bars, as asymmetric images must
	// retain picture content when represented by the existing symmetric crop.
	Image<ColorRgb> letterbox(unsigned top = 16, unsigned bottom = 16)
	{
		Image<ColorRgb> image(160, 90);
		image.clear();
		paint(image, 0, top, image.width(), image.height() - bottom, {32, 96, 160});
		return image;
	}

	// Use explicit checks so Release builds exercise assertions too.
	void expect(const std::string& name, const hyperhdr::BlackBorder& actual, int horizontal, bool unknown = false)
	{
		++checks;
		if (actual.unknown != unknown || actual.horizontalSize != horizontal || actual.verticalSize != 0)
		{
			++failures;
			std::cerr << name << ": got (" << actual.unknown << ", " << actual.horizontalSize << ", " << actual.verticalSize
				<< "), expected (" << unknown << ", " << horizontal << ", 0)\n";
		}
	}
}

namespace hyperhdr
{
	struct BlackBorderProcessor
	{
		struct Clock : std::chrono::steady_clock
		{
			static inline time_point current{};
			static time_point now() { return current; }
		};
		Clock::time_point _holdCropUntil{};
		unsigned _fullFrames = 0;
		unsigned _unknownSwitchCnt = 600, _borderSwitchCnt = 15, _maxInconsistentCnt = 10, _blurRemoveCnt = 2;
		std::string _detectionMode = "subtitle";
		BlackBorderDetector detector{0.05};
		BlackBorderDetector* _borderDetector = &detector;
		BlackBorder _currentBorder{}, _previousDetectedBorder{}, _detected{};
		unsigned _consistentCnt = 0, _inconsistentCnt = 10;
		bool enabled() const { return true; }
		void reset();
		bool updateBorder(const BlackBorder&);
		bool process(const Image<ColorRgb>&);
	};
	#include "transitions.inc"
}

void testTransitions()
{
	hyperhdr::BlackBorderProcessor processor;
	processor.reset();
	auto run = [&](const char* label, const Image<ColorRgb>& image, int frames, int top, int bottom, int left = 0, int right = 0) {
		for (int i = 0; i < frames; ++i) {
			processor.process(image);
			++checks;
			if (!(processor._currentBorder == hyperhdr::BlackBorder{false, 0, 0, top, bottom, left, right})) {
				++failures;
				std::cerr << label << " failed at " << i << std::endl;
			}
		}
	};
	Image<ColorRgb> bars(384, 216), text(384, 216), dark(384, 216), larger(384, 216), full(384, 216), classic(384, 216);
	for (auto* image : {&bars, &text, &dark, &larger, &full, &classic}) image->clear();
	for (auto* image : {&bars, &text, &larger}) paint(*image, 0, 25, 384, 191, ColorRgb::WHITE);
	paint(text, 70, 202, 370, 207, ColorRgb::WHITE);
	paint(larger, 0, 191, 384, 207, ColorRgb::WHITE);
	paint(full, 0, 0, 384, 216, ColorRgb::WHITE);
	paint(classic, 48, 0, 336, 216, ColorRgb::WHITE);
	run("initial", bars, 60, 27, 27);
	run("right caption", text, 5, 27, 27);
	run("clean again", bars, 80, 27, 27);
	run("long caption", text, 45, 27, 27);
	run("dark scene", dark, 20, 27, 27);
	run("one-edge wait", larger, 14, 27, 27);
	run("one-edge expansion", larger, 1, 27, 11);
	run("IMAX wait", full, 2, 27, 11);
	run("IMAX expansion", full, 1, 0, 0);
	processor.reset();
	run("pillarbox", classic, 40, 0, 0, 50, 50);
	run("pillarbox wait", full, 2, 0, 0, 50, 50);
	run("pillarbox expansion", full, 1, 0, 0);

	Image<ColorRgb> portrait(384, 216), icons(384, 216), detail(384, 216);
	for (auto* image : {&portrait, &icons, &detail}) image->clear();
	for (auto* image : {&portrait, &icons}) paint(*image, 131, 0, 253, 216, ColorRgb::WHITE);
	paint(icons, 259, 102, 270, 114, ColorRgb::WHITE);
	paint(icons, 8, 50, 16, 57, ColorRgb::WHITE);
	paint(detail, 131, 87, 253, 129, ColorRgb::WHITE);
	run("isolated patch", detail, 20, 0, 0);
	run("brief portrait", portrait, 3, 0, 0);
	run("back to full", full, 10, 0, 0);
	processor.reset();
	run("portrait initial", portrait, 24, 0, 0, 133, 133);
	run("overlay buttons", icons, 24, 0, 0, 133, 133);
	run("portrait dark", dark, 20, 0, 0, 133, 133);
	run("portrait wait", full, 2, 0, 0, 133, 133);
	run("portrait expansion", full, 1, 0, 0);
	processor.reset();
	run("classic initial", classic, 25, 0, 0, 50, 50);
	for (int i = 0; i < 40; ++i) processor.process(icons);
	run("classic to portrait", icons, 12, 0, 0, 133, 133);

	using Clock = hyperhdr::BlackBorderProcessor::Clock;
	processor.reset();
	run("before fade", full, 1, 0, 0);
	for (int i = 0; i < 12; ++i) processor.process(classic);
	run("fade resets pending crop", dark, 1, 0, 0);
	Clock::current += std::chrono::milliseconds(700);
	run("continued fade", dark, 1, 0, 0);
	Clock::current += std::chrono::milliseconds(749);
	run("post-fade shadows", classic, 80, 0, 0);
	++checks;
	if (processor._detected.effectiveLeft() != 48) ++failures;
	Clock::current += std::chrono::milliseconds(1);
	run("new bars still need confirmation", classic, 14, 0, 0);
	for (int i = 0; i < 25; ++i) processor.process(classic);
	run("real 4:3 after fade", classic, 1, 0, 0, 50, 50);
	run("new letterbox cannot use fast uncrop", bars, 3, 0, 0, 50, 50);
	run("expand pillarbox first", bars, 4, 0, 0);
	for (int i = 0; i < 35; ++i) processor.process(bars);
	run("confirm letterbox", bars, 1, 27, 27);
	run("second fade", dark, 1, 27, 27);
	processor.reset();
	run("reset clears hold", full, 1, 0, 0);
	for (int i = 0; i < 35; ++i) processor.process(bars);
	run("new stream", bars, 1, 27, 27);

	// At 640x360 a single black column used to become a three-pixel
	// inward crop. Shadows over just the two lower scans could move all
	// 165 zones even while the rest of that edge remained bright.
	Image<ColorRgb> frame(640, 360);
	auto picture = [&](int left, int right, int top = 0, int bottom = 0) {
		frame.clear();
		paint(frame, left, top, 640 - right, 360 - bottom, ColorRgb::WHITE);
	};
	processor.reset();
	picture(0, 0);
	run("full start", frame, 1, 0, 0);
	for (int n : {1, 2, 1, 2}) {
		picture(n, 0);
		run("thin capture margin", frame, 30, 0, 0);
	}
	picture(0, 0);
	for (int x : {63, 575}) paint(frame, x - 3, 292, x + 4, 360, ColorRgb::BLACK);
	run("shadow on bottom probes", frame, 90, 0, 0);
	++checks;
	if (processor._detected.effectiveBottom() != 68) ++failures;
	picture(0, 0);
	for (int y : {90, 180, 270}) paint(frame, 0, y - 1, 55, y + 2, ColorRgb::BLACK);
	run("shadow on side probes", frame, 60, 0, 0);
	picture(0, 0);
	for (uint8_t i = 0; i < 60; ++i) paint(frame, 0, 359-i, 640, 360-i, {i,i,i});
	run("smooth dark ramp", frame, 45, 0, 0);

	for (int i = 0; i < 30; ++i) {
		picture(80, 80);
		run("recurring isolated bar", frame, 1, 0, 0);
		picture(0, 0);
		run("interrupted bar", frame, 4, 0, 0);
	}
	run("clear pending", frame, 12, 0, 0);

	// The two edges must be confirmed together for a new paired crop.
	picture(80, 80);
	paint(frame, 400, 0, 560, 360, ColorRgb::BLACK);
	paint(frame, 400, 88, 560, 93, ColorRgb::WHITE);
	run("uncertain right edge", frame, 40, 0, 0);
	for (int i = 0; i < 14; ++i) {
		picture(80 + i % 2, 80 - i % 2);
		run("wait for 4:3", frame, 1, 0, 0);
	}
	picture(80, 80);
	run("stable 4:3", frame, 1, 0, 0, 82, 82);
	for (int n : {78, 79, 81, 82}) {
		picture(n, n);
		run("locked through edge noise", frame, 32, 0, 0, 82, 82);
	}
	paint(frame, 601, 175, 626, 185, ColorRgb::WHITE);
	run("stationary side logo", frame, 48, 0, 0, 82, 82);
	picture(0, 0);
	run("two-frame flash", frame, 2, 0, 0, 82, 82);
	picture(80, 80);
	run("after flash", frame, 5, 0, 0, 82, 82);
	picture(0, 0);
	run("confirmed expansion wait", frame, 2, 0, 0, 82, 82);
	run("confirmed expansion", frame, 1, 0, 0);

	// An asymmetric initial estimate must be replaceable on the same axis.
	processor.reset();
	picture(80, 13);
	run("asymmetric startup", frame, 20, 0, 0, 82, 15);
	picture(80, 78);
	run("wait for same-axis correction", frame, 14, 0, 0, 82, 15);
	run("correct right edge", frame, 12, 0, 0, 82, 80);
	processor.reset();
	picture(0, 0, 18, 18);
	run("shallow bars", frame, 1, 20, 20);
	picture(0, 0, 42, 42);
	run("deeper letterbox wait", frame, 14, 20, 20);
	run("deeper letterbox", frame, 45, 44, 44);
	picture(0, 0, 42, 0);
	run("single edge wait", frame, 14, 44, 44);
	run("single edge unlock", frame, 1, 44, 0);
	processor.reset();
	processor._blurRemoveCnt = 500;
	picture(80, 80, 42, 42);
	processor.process(frame);
	const auto& applied = processor._currentBorder;
	++checks;
	if (applied.unknown || applied.leftSize + applied.rightSize >= 640 || applied.topSize + applied.bottomSize >= 360)
		++failures;
}

// Keep the same active area and subtitle proportions at every capture size.
// The two-pixel blur margin is applied after detection, in capture pixels.
void testCaptureSizes()
{
	for (int w : {384, 512, 640, 768})
	{
		const int h = w * 9 / 16, side = w / 8, bar = h / 8;
		Image<ColorRgb> picture(w, h);
		hyperhdr::BlackBorderProcessor processor;
		auto check = [&](const char* label, int top, int left) {
			for (int i = 0; i < 45; ++i)
			{
				processor.process(picture);
				++checks;
				if (!(processor._currentBorder == hyperhdr::BlackBorder{false, 0, 0, top, top, left, left}))
				{
					++failures;
					std::cerr << label << " at " << w << "x" << h << ", frame " << i << std::endl;
				}
			}
		};
		processor.reset();
		picture.clear();
		paint(picture, side, 0, w - side, h, ColorRgb::WHITE);
		check("4:3", 0, side + 2);

		processor.reset();
		picture.clear();
		paint(picture, 0, bar, w, h - bar, ColorRgb::WHITE);
		check("letterbox", bar + 2, 0);
		paint(picture, w / 5, h - 3 * bar / 4, 4 * w / 5, h - bar / 2, ColorRgb::WHITE);
		paint(picture, w / 4, h - bar / 3, 3 * w / 4, h - bar / 6, ColorRgb::WHITE);
		check("two caption lines", bar + 2, 0);
		picture.clear();
		check("fade retains crop", bar + 2, 0);
	}
}

// Feed identical RGB24 reductions to this revision and a reference build.
// Use a simulated capture clock so the fade hold is independent of host speed.
int trace()
{
	constexpr unsigned width = 640, height = 360;
	Image<ColorRgb> frame(width, height);
	hyperhdr::BlackBorderProcessor processor;
	processor.reset();
	using Clock = hyperhdr::BlackBorderProcessor::Clock;
	std::ios::sync_with_stdio(false);
	std::cin.tie(nullptr);
	auto print = [](const hyperhdr::BlackBorder& b) {
		for (int n : {b.effectiveTop(), b.effectiveBottom(), b.effectiveLeft(), b.effectiveRight()})
			std::cout << ' ' << (b.unknown ? -1 : n);
	};
	unsigned index = 0;
	while (std::cin.read(reinterpret_cast<char*>(frame.rawMem()), width * height * 3))
	{
		Clock::current = Clock::time_point{} + std::chrono::microseconds(index * 1000000ULL / 60);
		processor.process(frame);
		std::cout << index++;
		print(processor._detected);
		print(processor._currentBorder);
		std::cout << '\n';
	}
	return index && std::cin.eof() && !std::cin.gcount() ? 0 : 2;
}

int main(int argc, char** argv)
{
	if (argc == 2 && std::string(argv[1]) == "--trace") return trace();
	testTransitions();
	testCaptureSizes();
	hyperhdr::BlackBorderDetector detector(0.05);
	auto clean = letterbox();
	expect("clean letterbox", detector.process_subtitle(clean), 16);
	expect("existing letterbox mode", detector.process_letterbox(clean), 16);

	// Reproduce #821: wide captions cross both of Letterbox's 25%/75% scans.
	auto captions = letterbox();
	paint(captions, 30, 79, 130, 82, ColorRgb::WHITE);
	paint(captions, 25, 84, 135, 87, ColorRgb::WHITE);
	expect("legacy scans see captions", detector.process_letterbox(captions), 3);
	expect("wide two-line subtitles", detector.process_subtitle(captions), 16);

	auto inPicture = letterbox();
	paint(inPicture, 30, 68, 130, 73, ColorRgb::WHITE);
	expect("subtitles within the picture", detector.process_subtitle(inPicture), 16);

	detector.setSubtitleScanlines({50}, {50});
	expect("selected bottom center is respected", detector.process_subtitle(captions), 3);
	detector.setSubtitleScanlines({}, {});
	expect("empty selections restore defaults", detector.process_subtitle(captions), 16);
	detector.setSubtitleScanlines({0, -10, 35, 100, std::numeric_limits<int>::max()}, {9, 11, 95});
	expect("invalid selections restore defaults", detector.process_subtitle(captions), 16);

	// A caption can reach the default right sample. Selecting the unobstructed
	// left sample should avoid it without requiring a change to legacy modes.
	auto offCenter = letterbox();
	paint(offCenter, 30, 84, 155, 87, ColorRgb::WHITE);
	expect("caption crossing a default scan", detector.process_subtitle(offCenter), 3);
	detector.setSubtitleScanlines({10, 50, 90}, {10, 10});
	expect("custom scan avoids off-center text", detector.process_subtitle(offCenter), 16);
	expect("legacy mode keeps fixed scanlines", detector.process_letterbox(offCenter), 3);
	detector.setSubtitleScanlines({}, {});

	// Top scans remain configurable as well, for overlays close to the top edge.
	auto topOverlay = letterbox();
	paint(topOverlay, 60, 3, 100, 6, ColorRgb::WHITE);
	expect("default top scan sees overlay", detector.process_subtitle(topOverlay), 3);
	detector.setSubtitleScanlines({10, 90}, {10, 90});
	expect("custom top scans avoid overlay", detector.process_subtitle(topOverlay), 16);
	detector.setSubtitleScanlines({}, {});

	expect("full-screen picture", detector.process_subtitle(letterbox(0, 0)), 0);
	expect("top bar is smaller", detector.process_subtitle(letterbox(8, 16)), 8);
	expect("bottom bar is smaller", detector.process_subtitle(letterbox(16, 8)), 8);
	expect("picture resumes after subtitles", detector.process_subtitle(clean), 16);
	expect("aspect ratio changes", detector.process_subtitle(letterbox(6, 6)), 6);
	expect("one-pixel bars", detector.process_subtitle(letterbox(1, 1)), 1);

	auto brightEdge = letterbox();
	paint(brightEdge, 0, 0, brightEdge.width(), 1, ColorRgb::WHITE);
	expect("white picture content is not filtered", detector.process_subtitle(brightEdge), 0);

	Image<ColorRgb> dark(160, 90);
	dark.clear();
	expect("black frame has unknown borders", detector.process_subtitle(dark), -1, true);
	expect("bars outside the search range", detector.process_subtitle(letterbox(31, 31)), -1, true);

	auto greyBars = letterbox();
	paint(greyBars, 0, 0, 160, 16, {12, 12, 12});
	paint(greyBars, 0, 74, 160, 90, {12, 12, 12});
	expect("black threshold handles grey bars", detector.process_subtitle(greyBars), 16);
	paint(greyBars, 0, 0, 160, 1, {13, 0, 0});
	expect("threshold boundary is non-black", detector.process_subtitle(greyBars), 0);

	// Scan positions may collapse onto the same pixel at reduced resolutions.
	for (unsigned width = 0; width < 18; ++width)
		for (unsigned height = 0; height < 10; ++height)
		{
			Image<ColorRgb> small(width, height);
			small.clear();
			paint(small, 0, 0, width, height, ColorRgb::WHITE);
			const bool unknown = width == 0 || height < 3;
			expect("tiny image " + std::to_string(width) + "x" + std::to_string(height), detector.process_subtitle(small), unknown ? -1 : 0, unknown);
		}

	std::cout << checks << " checks, " << failures << " failures\n";
	return failures ? 1 : 0;
}
