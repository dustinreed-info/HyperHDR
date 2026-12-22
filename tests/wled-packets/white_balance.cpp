// The light of a neutral picture must have the color of the white LED at every
// level, whatever share the mixer hands to W. See IcePair::balance.
#include <led-drivers/IceStudio.h>
#include <led-drivers/RgbwPreview.h>
#include <QJsonArray>
#include <cmath>
#include <cstdio>
#include <cstdlib>
using namespace linalg::aliases;
using Order = LedString::ColorOrder;
#define CHECK(x) do { if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

static const float3 M{1.f, .65f, .55f};
static const struct { Order o; int r, g, b; } orders[] = {
	{Order::ORDER_RGB,0,1,2}, {Order::ORDER_BGR,2,1,0}, {Order::ORDER_RBG,0,2,1},
	{Order::ORDER_GRB,1,0,2}, {Order::ORDER_GBR,2,0,1}, {Order::ORDER_BRG,1,2,0}};

int main()
{
	const std::vector<float3> colors = {{1,1,1}, {.75f,.75f,.75f}, {.5f,.5f,.5f}, {.25f,.25f,.25f}, {.1f,.1f,.1f},
		{.9f,.5f,.3f}, {1,.25f,0}, {.1f,.4f,.9f}, {0,0,1}, {0,0,0}};
	for (const auto& order : orders)
		for (bool standard : {false, true})
			for (float reserve : {0.f, 1.f})
			{
				IceSelection on;
				on.useStandard = standard;
				on.enhanced = {.2f, 1.8f, M, reserve, 0, false, true};
				on.standard = {.2f, 1.8f, M, 0, 0, false, true};
				IcePair pair;
				const auto out = pair.render(colors, on, 8, order.o, false);
				// One 8-bit step of W carries 1.8 steps of light in the standard engine.
				const float tolerance = standard ? 2.f/255 : .0002f;
				for (size_t i = 0; i < colors.size(); ++i)
				{
					const float w = out[i*4+3]/65535.f*1.8f;
					const float3 light{out[i*4+order.r]/65535.f + w*M.x, out[i*4+order.g]/65535.f + w*M.y, out[i*4+order.b]/65535.f + w*M.z};
					for (int c = 0; c < 3; ++c) CHECK(std::fabs(light[c] - colors[i][c]*M[c]) < tolerance);
				}
				CHECK(out[3] > 30000);   // bright white still uses the white LED

				// Off, the setting must not change a single value.
				IceSelection off = on, plain = on;
				off.enhanced.balance = off.standard.balance = false;
				plain.enhanced.white = plain.standard.white = float3{1.f};
				plain.enhanced.balance = plain.standard.balance = true;
				IceSelection neutral = plain;
				neutral.enhanced.balance = neutral.standard.balance = false;
				IcePair a, b, c;
				CHECK(a.render(colors, plain, 8, order.o, false) == b.render(colors, neutral, 8, order.o, false));
				CHECK(c.render(colors, off, 8, order.o, false) != out);
			}

	// The setting reaches the mixer, is off by default, and the saved white applies.
	QJsonObject device{{"ice_white_temperatur_red", 1.0}, {"ice_white_temperatur_green", .65}, {"ice_white_temperatur_blue", .55},
		{"ice_white_led_intensity", 1.8}, {"ice_white_mixer_threshold", .2}};
	IceStudio plain(device, "/nonexistent/ice.json");
	plain.render(colors, 8, Order::ORDER_RGB);
	CHECK(!plain.active().balance);
	device["ice_white_balance"] = true;
	IceStudio studio(device, "/nonexistent/ice.json");
	const auto frame = studio.render(colors, 8, Order::ORDER_RGB);
	CHECK(studio.active().balance);

	// The preview shows the picture color, not the corrected drive.
	RgbwPreview preview;
	preview.sample(1);
	preview.offer(frame, Order::ORDER_RGB, studio.active().white, studio.active().intensity, 2, true);
	const auto leds = preview.sample(3)["leds"].toArray();
	CHECK(leds.size() == int(colors.size())*3);
	for (size_t i = 0; i < colors.size(); ++i)
		for (int c = 0; c < 3; ++c) CHECK(std::abs(leds[int(i*3)+c].toInt() - int(colors[i][c]*255 + .5f)) <= 1);
	std::puts("white balance: all checks passed");
}
