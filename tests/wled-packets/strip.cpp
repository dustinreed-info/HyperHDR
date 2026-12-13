#include <base/StripDiagnostics.h>
#include <cassert>
#include <iostream>

int main()
{
	QJsonObject timeline{{"ready", 32}, {"shown", 25}, {"coalesced", 5}, {"cleared", 1},
		{"pending", true}, {"ageBins", QJsonArray{0, 12, 12, 1}}, {"other", "unrelated"}};
	QJsonObject raw{{"bounds", QJsonArray{0, 4, 8}}, {"delivery", timeline}};
	auto delivered = StripDiagnostics::delivery(raw);
	assert(delivered["shown"].toInt() == 25 && delivered["ageBins"].toArray().size() == 4);
	assert(!delivered.contains("other"));
	timeline["rapidReplacements"] = 4;
	timeline["heldRepeats"] = 3;
	timeline["pushAfterHold"] = 2;
	raw["delivery"] = timeline;
	auto extra = StripDiagnostics::delivery(raw);
	assert(extra["rapidReplacements"] == 4 && extra["pushAfterHold"] == 2);
	timeline["rapidReplacements"] = 6;
	timeline["pushAfterHold"] = 4;
	raw["delivery"] = timeline;
	extra = StripDiagnostics::delivery(raw);
	assert(!extra.contains("rapidReplacements") && !extra.contains("heldRepeats") && extra["shown"] == 25);
	raw["bounds"] = QJsonArray{0, 8, 8};
	assert(!StripDiagnostics::delivery(raw).contains("ageBins"));
	raw["bounds"] = QJsonArray{0, 4, 8};
	timeline["ageBins"] = QJsonArray{0, 12, 13, 1};
	raw["delivery"] = timeline;
	assert(!StripDiagnostics::delivery(raw).contains("ageBins"));
	timeline["coalesced"] = 7;
	raw["delivery"] = timeline;
	assert(StripDiagnostics::delivery(raw).isEmpty());
	assert(StripDiagnostics::delivery({}).isEmpty());

	QJsonObject rgbw{{"type", 30}, {"index", 0}, {"start", 0}, {"length", 165}, {"wireUs", 6900},
		{"phases", 8}, {"scale", 255}, {"sums", QJsonArray{0, 165, 330, 412}}, {"name", "ignored"}};
	QJsonObject cct{{"type", 32}, {"index", 1}, {"start", 165}, {"length", 20}, {"wireUs", 1340},
		{"phases", 4}, {"scale", 128}, {"sums", QJsonArray{0, 0, 0, 400, 3000}}};
	QJsonObject data{{"supported", true}, {"buses", QJsonArray{rgbw, cct}}, {"shows", 3000},
		{"sampleMs", 21200}, {"ageMs", 708}, {"other", "ignored"}};
	const auto result = StripDiagnostics::outputs(data);
	assert(!result.contains("other"));
	auto buses = result["buses"].toArray();
	assert(buses.size() == 2);
	assert(!buses[0].toObject().contains("name"));
	assert(buses[0].toObject()["mean"].toArray()[3].toDouble() == 2.5);
	assert(buses[1].toObject()["mean"].toArray()[4].toDouble() == 150);
	cct.remove("sums");
	data["buses"] = QJsonArray{cct};
	assert(!StripDiagnostics::outputs(data)["buses"].toArray()[0].toObject().contains("mean"));
	data["buses"] = QJsonArray{rgbw, rgbw};
	assert(StripDiagnostics::outputs(data).isEmpty());
	cct["sums"] = QJsonArray{0, 0, 0, 400, 5101};
	data["buses"] = QJsonArray{cct};
	assert(StripDiagnostics::outputs(data).isEmpty());
	data["buses"] = QJsonArray{rgbw};
	data["shows"] = -1;
	assert(StripDiagnostics::outputs(data).isEmpty());
	assert(StripDiagnostics::outputs({}).isEmpty());
	std::cout << "Strip and delivery diagnostics passed\n";
}
