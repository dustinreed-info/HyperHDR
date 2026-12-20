#include <cassert>
#include <random>
#include <infinite-color-engine/InfiniteExponentialInterpolator.h>
#include <infinite-color-engine/ColorSpace.h>
#include <led-drivers/InfiniteColorEngineRgbw.h>
#ifndef R5_BASELINE
#include <infinite-color-engine/WarmColorAdjustment.h>
#include <flatbuffers/server/WarmChart.h>
#endif

using namespace linalg::aliases;
using namespace ColorSpaceMath;
using Order = LedString::ColorOrder;
constexpr float3 neutral{1.f, 1.f, 1.f};

#ifndef R5_BASELINE
static void testWarmColors()
{
	for (float orange : {0.f, .45f, .5f})
		for (float yellow : {0.f, .25f, .5f})
		{
			const WarmColorAdjustment trim(orange, yellow);
			for (int red = 0; red <= 255; red += 5)
				for (int blue = 0; blue <= 255; blue += 5)
				{
					float last = -1.f;
					for (int green = 0; green <= 255; ++green)
					{
						const auto input = float3{ float(red), float(green), float(blue) } / 255.f;
						auto color = input;
						trim.apply(color);
						assert(color.x == input.x && color.z == input.z);
						assert(color.y >= last && color.y <= input.y);
						assert(linalg::minelem(color) == linalg::minelem(input));
						if ((orange == 0.f && yellow == 0.f) || red <= blue || green <= blue || green - blue >= 2 * (red - blue))
							assert(std::abs(color.y - input.y) < 1e-6f);
						last = color.y;
					}
				}
		}

	// Cover both extremes of the green ramp and the current calibration.
	for (const auto settings : {float3{0.f, .5f, .1f}, float3{.5f, 0.f, .1f},
		float3{0.f, 0.f, .1f}, float3{.45f, .30f, .06f}})
	{
		const WarmColorAdjustment base(settings.x, settings.y);
		const WarmColorAdjustment adjusted(settings.x, settings.y, settings.z);
		for (int red = 0; red <= 255; red += 5)
			for (int blue = 0; blue <= 255; blue += 5)
			{
				float last = -1.f;
				for (int green = 0; green <= 255; ++green)
				{
					auto expected = float3{float(red), float(green), float(blue)} / 255.f;
					auto actual = expected;
					base.apply(expected);
					adjusted.apply(actual);
					assert(actual.x == expected.x && actual.z == expected.z);
					assert(actual.y >= last && actual.y >= expected.y && actual.y <= 1.f);
					assert(linalg::minelem(actual) == linalg::minelem(expected));
					const int g = green - blue, r = red - blue;
					if (3*g <= r || 4*g >= 3*r)
						assert(std::abs(actual.y - expected.y) < 1e-6f);
					else if (2*g == r)
						assert(std::abs(actual.y - expected.y - settings.z * g / 255.f) < 1e-6f);
					last = actual.y;
				}
			}
	}
	const WarmColorAdjustment trim(.45f, .25f);
	for (auto input : {float3{118,0,40}, float3{53,0,120}, float3{0,120,104}, float3{115,115,115}})
	{
		auto color = input / 255.f;
		trim.apply(color);
		assert(color == input / 255.f);
	}
	float3 orange{.9f, .3f, 0.f}, yellow{.8f, .8f, 0.f};
	trim.apply(orange);
	trim.apply(yellow);
	assert(std::abs(orange.y - .165f) < 1e-6f && std::abs(yellow.y - .6f) < 1e-6f);
	std::cout << "Warm colors, monotonic green ramps, unchanged white floor and cool colors passed\n";
}

static void testWarmChart()
{
	using namespace FlatBuffersParser;
	FlatbuffersTransientImage image{};
	image.width = 384;
	image.height = 216;
	image.format = NV12;
	constexpr int stride = 400;
	std::vector<uint8_t> y(216 * stride), uv(108 * stride);
	image.firstPlane = {y.data(), int(y.size()), stride};
	image.secondPlane = {uv.data(), int(uv.size()), stride};
	assert(!readWarmChart(image));
	for (int row = 0; row < 216; ++row)
		for (int x = 0; x < 384; ++x)
		{
			const int patch = row < 108 ? x / 64 : 5 - x / 64;
			y[row * stride + x] = 80 + patch * 20;
			uv[(row / 2) * stride + x] = (x & 1 ? 220 : 100) - patch * 16;
		}
	const auto chart = readWarmChart(image);
	assert(chart && (*chart)[0][0] == 80 && (*chart)[5][1] == 20 && (*chart)[2][2] == 188);
	--image.firstPlane.size;
	assert(!readWarmChart(image));
	++image.firstPlane.size;
	--image.secondPlane.size;
	assert(!readWarmChart(image));
	++image.secondPlane.size;
	image.firstPlane.stride = image.secondPlane.stride = 0x7fffffff;
	assert(!readWarmChart(image));
	image.firstPlane.stride = image.secondPlane.stride = stride;
	image.format = RGB;
	assert(!readWarmChart(image));
	image.format = NV12;
	y[202 * stride + 351] = 130;
	assert(!readWarmChart(image));
}

static void testNearBlack()
{
	std::vector<uint16_t> frame{0, 128, 129, 256, 127, 1, 255, 0};
	InfiniteColorEngineRgbw::stabilizeNearBlack(frame);
	assert((frame == std::vector<uint16_t>{0, 0, 257, 257, 0, 0, 257, 0}));
	for (int channel = 0; channel < 4; ++channel)
		for (unsigned level : {257u, 258u, 514u, 65535u})
		{
			frame = {22, 66, 133, 250};
			frame[channel] = level;
			const auto original = frame;
			InfiniteColorEngineRgbw::stabilizeNearBlack(frame);
			assert(frame == original);
		}
}

#endif

static void testMixer()
{
	InfiniteColorEngineRgbw ice;
	std::vector<uint16_t> out;
	std::vector<float3> input;
	for (int i = 0; i <= 65535; ++i)
		input.push_back(float3{ i / 65535.f });
	ice.renderRgbwFrame16(input, .2f, 1.8f, neutral, out, Order::ORDER_RGB);
	int maxStep = 0;
	for (unsigned i = 0; i < input.size(); ++i)
	{
		const unsigned p = i * 4;
		assert(out[p] == out[p + 1] && out[p] == out[p + 2]);
		if (i <= 13107) assert(out[p + 3] == 0);
		if (i > 0)
		{
			const int step = out[p + 3] - out[p - 1];
			assert(step >= 0);
			maxStep = std::max(maxStep, step);
		}
	}
	std::cout << "Neutral ramp, max W step " << maxStep << ", W at 0.21 "
		<< out[13762 * 4 + 3] << ", W change over final 1% "
		<< out.back() - out[64880 * 4 + 3] << '\n';
#ifndef R5_BASELINE
	assert(maxStep <= 2 && out[13762 * 4 + 3] < 25);
	assert(out.back() - out[64880 * 4 + 3] < 500);
#endif

	std::mt19937 rng(7741);
	input.clear();
	for (int i = 0; i < 8192; ++i)
		input.push_back(float3{ float(rng() & 65535), float(rng() & 65535), float(rng() & 65535) } / 65535.f);
	float worst = 0;
	double sum = 0;
	int channels = 0;
	for (const auto& wp : {neutral, float3{.71f, .9f, 1.f}, float3{1.f, .85f, .53f}})
		for (float intensity : {.5f, 1.f, 1.8f, 5.f})
			for (float threshold : {0.f, .2f, .8f})
			{
				ice.renderRgbwFrame16(input, threshold, intensity, wp, out, Order::ORDER_RGB);
				for (unsigned i = 0; i < input.size(); ++i)
					for (int k = 0; k < 3; ++k)
					{
						const float error = std::abs(out[i*4+k] + out[i*4+3]*intensity*wp[k] - input[i][k]*65535.f);
						worst = std::max(worst, error);
						sum += error;
						++channels;
					}
			}
	std::cout << channels << " reconstructed channels, mean/max absolute error in 16-bit codes " << sum/channels << "/" << worst << '\n';
#ifndef R5_BASELINE
	assert(worst <= .51f);
	for (const auto& wp : {neutral, float3{0.f}, float3{0.f, .5f, 1.f}})
	{
		const std::vector<float3> colors{neutral, float3{0.f, .5f, 1.f}, float3{0.f}};
		std::vector<uint8_t> bytes;
		ice.renderRgbwFrame16(colors, 0.f, 1.f, wp, out, Order::ORDER_RGB);
		ice.renderRgbwFrame(colors, 20, 0.f, 1.f, wp, bytes, 0, Order::ORDER_RGB);
		assert((out[3] > 0) == (wp.z > 0) && (bytes[3] > 0) == (wp.z > 0));
		assert((out[7] > 0) == (wp.y == .5f) && (bytes[7] > 0) == (wp.y == .5f));
		assert(out[11] == 0 && bytes[11] == 0);
		ice.renderRgbwFrame16(colors, 1.f, 1.f, wp, out, Order::ORDER_RGB);
		ice.renderRgbwFrame(colors, 20, 1.f, 1.f, wp, bytes, 0, Order::ORDER_RGB);
		assert((out[3] == 65535) == (wp.z > 0) && (bytes[3] == 255) == (wp.z > 0));
		assert(out[0] == (wp.x ? 0 : 65535) && bytes[0] == (wp.x ? 0 : 255));
		ice.renderRgbwFrame(colors, 20, 1.f, 1.f, wp, bytes, 0, Order::ORDER_BGR);
		assert(bytes[4] == (wp.y == .5f ? 0 : 255) && bytes[6] == 0);
	}
#endif
}

static void testGamut()
{
	const float3 blue = srgb_to_oklab({0.f, 0.f, 1.f});
	const float3 green = srgb_to_oklab({0.f, 1.f, 0.f});
	float maxLightness = 0, maxHue = 0;
	for (int i = 0; i <= 1024; ++i)
	{
		const float3 target = lerp(blue, green, i / 1024.f);
		const float3 rgb = oklab_to_srgb(target);
		assert(minelem(rgb) >= 0 && maxelem(rgb) <= 1);
		const float3 actual = srgb_to_oklab(rgb);
		maxLightness = std::max(maxLightness, std::abs(actual.x - target.x));
		const float angle = std::atan2(actual.y*target.z - actual.z*target.y, actual.y*target.y + actual.z*target.z);
		maxHue = std::max(maxHue, std::abs(angle)*57.29578f);
	}
	std::cout << "Blue to green, maximum lightness error " << maxLightness << ", hue error (degrees) " << maxHue << '\n';
#ifndef R5_BASELINE
	assert(maxLightness < .002f && maxHue < .6f);
	// Every sRGB primary and secondary must round-trip without false gamut-clamp green injection.
	for (const float3& corner : {
		float3{1.f, 0.f, 0.f}, float3{.9f, 0.f, 0.f}, float3{0.f, 1.f, 0.f}, float3{0.f, 0.f, 1.f},
		float3{1.f, 1.f, 0.f}, float3{0.f, 1.f, 1.f}, float3{1.f, 0.f, 1.f}, float3{1.f, 1.f, 1.f}
	})
	{
		const float3 rt = oklab_to_srgb(srgb_to_oklab(corner));
		assert(maxelem(linalg::abs(rt - corner)) < 1e-4f);
	}
#endif
}

static void testMotion()
{
	// One LED moves, the other 164 stay fixed. Set the input every other
	// output tick, with the C1's 90 ms exponential time constant.
	InfiniteExponentialInterpolator filter;
	filter.setTransitionDuration(90);
	const auto run = [&](float start, float target, int width) {
		std::vector<float3> frame(165, float3{.2f});
		frame[0] = float3{start};
		frame[2] = float3{.9f, 0.f, 0.f}; // Stationary pure red must not blip green while LED 0 moves.
		filter.resetToColors(std::vector<float3>(frame), 0);
		int t90 = -1;
		float prev = start, peak = 0;
		for (int t = 8; t <= 800; t += 8)
		{
			if (t % 16 == 8)
			{
				frame[0] = float3{t <= width ? target : start};
				filter.setTargetColors(std::vector<float3>(frame), t);
			}
			filter.updateCurrentColors(t, 0);
			const auto out = filter.getCurrentColors();
			const float v = out->at(0).x;
			assert(std::isfinite(v) && v >= 0 && v <= 1);
			assert(maxelem(linalg::abs(out->at(1) - float3{.2f})) < .00001f);
			assert(maxelem(linalg::abs(out->at(2) - float3{.9f, 0.f, 0.f})) < 1e-4f);
			if (width >= 800)
				assert((v - prev)*(target - start) >= -.00001f);
			peak = std::max(peak, v);
			if (t90 < 0 && std::abs(v - target) <= .1f) t90 = t;
			prev = v;
		}
		assert(prev == (width >= 800 ? target : start));
		return std::pair{t90, peak};
	};
	const int rise = run(0, 1, 800).first;
	const int fall = run(1, 0, 800).first;
	const float flash = run(0, 1, 16).second;
	std::cout << "Local step to 90% (ms) " << rise << ", return to 10% (ms) " << fall << ", single-input pulse peak " << flash << '\n';
#ifndef R5_BASELINE
	assert(rise > 0 && rise <= 136 && fall > 0 && fall <= 80);
	InfiniteExponentialInterpolator legacy(0.f);
	legacy.setTransitionDuration(90);
	legacy.resetToColors({float3{0.f}}, 0);
	legacy.setTargetColors({neutral}, 8);
	legacy.updateCurrentColors(8, 0);
	legacy.updateCurrentColors(16, 0);
	assert(std::abs(flash - legacy.getCurrentColors()->at(0).x) < 1e-6f);
	filter.resetState();
	filter.setPerceptualSpace(false);
	filter.resetToColors({neutral}, 1000);
	filter.setTargetColors({float3{0.f}}, 1008);
	filter.updateCurrentColors(1016, 0);
	assert(filter.getCurrentColors()->at(0).x > .8f);
#endif
}

#ifndef R5_BASELINE
#include <led-drivers/RgbwPreview.h>

static void testPreview()
{
	const float3 color{.75f, .6f, .91f};
	const float3 wp{.85f, .90f, 1.f};
	InfiniteColorEngineRgbw ice;
	RgbwPreview preview;
	std::vector<uint16_t> out;
	preview.offer({1, 2, 3, 4}, Order::ORDER_RGB, neutral, 1.f, 1);
	assert(preview.sample(2).isEmpty()); // closed preview retains no frame
	for (auto order : { Order::ORDER_RGB, Order::ORDER_BGR, Order::ORDER_RBG,
			Order::ORDER_GRB, Order::ORDER_BRG, Order::ORDER_GBR })
	{
		ice.renderRgbwFrame16({color, float3{0.f}}, .2f, 1.8f, wp, out, order);
		preview.offer(out, order, wp, 1.8f, UINT32_MAX - 100);
		const auto frame = preview.sample(10);
		const auto rgb = frame["leds"].toArray();
		const auto white = frame["white"].toArray();
		assert(rgb.size() == 6 && white.size() == 2);
		assert(rgb.at(0).toInt() == 191 && rgb.at(1).toInt() == 153 && rgb.at(2).toInt() == 232);
		assert(white.at(0).toInt() == int(out[3] / 257.f + .5f) && white.at(0).toInt() > 0);
		assert(!white.at(1).toInt() && !rgb.at(3).toInt());
		assert(preview.sample(450).isEmpty());
	}
	preview.offer({10, 20, 30}, Order::ORDER_RGB, neutral, 1.f, 451);
	assert(preview.sample(452).isEmpty());
	std::cout << "RGBW preview, six channel orders, sample on demand, expiry and rollover passed\n";
}
#endif

int main()
{
	std::cout << std::unitbuf;
	testMixer();
	testGamut();
	testMotion();
#ifndef R5_BASELINE
	testWarmChart();
	testNearBlack();
	testWarmColors();
	testPreview();
#endif
}
