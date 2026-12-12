#include <cassert>
#include <iostream>
#include <base/ImageColorAveraging.h>
#include <json-utils/jsonschema/QJsonUtils.h>

// The host fixture only needs map construction, without the daemon log thread.
#undef Info
#define Info(...) ((void)0)
#undef Warning
#define Warning(...) ((void)0)
#include "../../sources/base/ImageColorAveraging.cpp"

static void checkLayoutCorrection()
{
	const QJsonObject first{{"hmin", 0}, {"group", 12}};
	const QJsonObject last{{"hmin", .8}, {"group", 53}};
	QJsonObject config{{"leds", QJsonArray{first, QJsonObject{{"hmin", .4}}, last}}};
	QJsonUtils::modify(config, {"[root]", ".leds", "[1]", ".group"}, 0, "group");
	const QJsonArray expected{first, QJsonObject{{"hmin", .4}, {"group", 0}}, last};
	assert(config["leds"].toArray() == expected);
	QJsonUtils::modify(config, {"[root]", ".leds", "[1]", ".hmin"}, .5);
	const QJsonArray corrected{first, QJsonObject{{"hmin", .5}, {"group", 0}}, last};
	assert(config["leds"].toArray() == corrected);
	QJsonUtils::modify(config, {"[root]", ".leds", "[1]", ".group"});
	const QJsonArray removed{first, QJsonObject{{"hmin", .5}}, last};
	assert(config["leds"].toArray() == removed);

	// Reproduce a brightness save on a layout with legacy missing groups.
	QJsonObject schema = QJsonUtils::readSchema("sources/base/schema/schema-leds.json");
	QJsonSchemaChecker checker;
	checker.setSchema({{"type", "object"}, {"properties", QJsonObject{{"leds", schema}}}});
	QJsonArray leds, correctedLeds;
	for (int i = 0; i < 165; ++i)
	{
		QJsonObject entry{{"hmin", i / 165.}, {"hmax", (i + 1) / 165.}, {"vmin", 0}, {"vmax", .1}};
		if (i % 3 == 0) entry["group"] = 5;
		leds.append(entry);
		if (!entry.contains("group")) entry["group"] = 0;
		correctedLeds.append(entry);
	}
	const auto fixed = checker.getAutoCorrectedConfig({{"leds", leds}});
	assert(fixed["leds"].toArray() == correctedLeds);
	assert(checker.validate(fixed).first);
}

void checkEdgeFocus(int argc, char** argv);

int main(int argc, char** argv)
{
	checkLayoutCorrection();
	checkEdgeFocus(argc, argv);
	const std::vector<LedString::Led> layout{
		{0, .5, 0, .5, false, 7}, {.5, 1, .5, 1, false, 7},
		{0, 1, 0, 1, true, 0}, {0, 0, 0, .5, false, 0}};
	const auto map = [&](int type, bool sparse, float gradient = 0.f) {
		hyperhdr::ImageColorAveraging mapper({}, type, sparse, 28, 16, 1, 3, 2, 6, 0, layout, false, gradient);
		const auto result = mapper.samplingMap();
		assert(result == mapper.samplingMap());
		return result;
	};
	const auto normal = map(0, false);
	assert(normal["width"] == 28 && normal["height"] == 16);
	assert(normal["applied"].toArray() == QJsonArray({1, 3, 2, 6}));
	const auto boxes = normal["boxes"].toArray();
	assert(boxes.size() == 4 && boxes[2].isNull() && boxes[3].isNull());
	assert(boxes[0].toArray() == QJsonArray({2, 1, 10, 6, 60, 7}));
	assert(boxes[1].toArray() == QJsonArray({12, 7, 10, 6, 60, 7}));
	assert(map(0, true)["boxes"].toArray()[0].toArray() == QJsonArray({2, 1, 9, 5, 15, 7}));
	const auto trimmed = map(0, false, 1.f)["boxes"].toArray()[0].toArray();
	assert(trimmed[4].toInt() > 0 && trimmed[4].toInt() < 60);
	const auto whole = map(1, true);
	assert(whole["unicolor"].toBool() && whole["applied"].toArray() == QJsonArray({0, 0, 0, 0}));
	assert(whole["boxes"].toArray()[0].toArray() == QJsonArray({0, 0, 27, 15, 112, 0}));
	std::cout << "Sampling and layout checks passed\n";
}
