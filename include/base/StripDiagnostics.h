#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <cmath>
#include <cstdint>

// Keep the diagnostics API independent of WLED's configuration and pixel buffer.
// A malformed optional group must not discard the ordinary timing counters.
namespace StripDiagnostics
{
	inline bool counter(const QJsonValue& value, double max = UINT32_MAX)
	{
		const double n = value.toDouble(-1);
		return n >= 0 && n <= max && std::floor(n) == n;
	}

	inline QJsonObject delivery(const QJsonObject& ddp)
	{
		const auto raw = ddp["delivery"].toObject();
		QJsonObject result;
		for (const auto* key : {"ready", "shown", "coalesced", "cleared"})
		{
			if (!counter(raw[key])) return {};
			result[key] = raw[key];
		}
		if (!raw["pending"].isBool()) return {};
		const bool pending = raw["pending"].toBool();
		if (raw["ready"].toDouble() != raw["shown"].toDouble() + raw["coalesced"].toDouble()
			+ raw["cleared"].toDouble() + int(pending)) return {};
		result["pending"] = pending;
		if (counter(raw["rapidReplacements"]) && raw["rapidReplacements"].toDouble() <= raw["coalesced"].toDouble())
			result["rapidReplacements"] = raw["rapidReplacements"];
		if (counter(raw["heldRepeats"]) && counter(raw["pushAfterHold"])
			&& raw["pushAfterHold"].toDouble() <= raw["heldRepeats"].toDouble())
		{
			result["heldRepeats"] = raw["heldRepeats"];
			result["pushAfterHold"] = raw["pushAfterHold"];
		}

		const auto bounds = ddp["bounds"].toArray();
		const auto counts = raw["ageBins"].toArray();
		if (bounds.isEmpty() || bounds.size() > 32 || counts.size() != bounds.size() + 1) return result;
		int previous = -1;
		for (const auto& value : bounds)
		{
			if (!counter(value, 60000) || value.toInt() <= previous) return result;
			previous = value.toInt();
		}
		double total = 0;
		for (const auto& value : counts)
		{
			if (!counter(value)) return result;
			total += value.toDouble();
		}
		if (total == raw["shown"].toDouble())
		{
			result["bounds"] = bounds;
			result["ageBins"] = counts;
		}
		return result;
	}

	inline QJsonObject outputs(const QJsonObject& info)
	{
		if (!info["supported"].toBool() || !info["buses"].isArray() || !counter(info["ageMs"])
			|| !counter(info["sampleMs"]) || !counter(info["shows"])) return {};
		const auto raw = info["buses"].toArray();
		if (raw.size() > 8) return {};
		QJsonArray buses;
		int lastIndex = -1;
		for (const auto& value : raw)
		{
			const auto b = value.toObject();
			const int type = b["type"].toInt();
			const int phases = b["phases"].toInt();
			const int len = b["length"].toInt();
			if ((type != 30 && type != 32) || (phases != 1 && phases != 4 && phases != 8)
				|| len <= 0 || len > 65535 || !counter(b["start"], 65535) || !counter(b["index"], 31)
				|| b["index"].toInt() <= lastIndex || !counter(b["scale"], 255) || !counter(b["wireUs"])) return {};
			lastIndex = b["index"].toInt();
			QJsonObject row;
			for (const auto* key : {"type", "index", "start", "length", "phases", "scale", "wireUs"})
				row[key] = b[key];
			const auto sums = b["sums"].toArray();
			if (sums.size() == (type == 32 ? 5 : 4))
			{
				QJsonArray means;
				for (const auto& sum : sums)
				{
					if (!counter(sum, len * 255)) return {};
					means.append(std::round(100 * sum.toDouble() / len) / 100);
				}
				row["mean"] = means;
			}
			buses.append(row);
		}
		return {{"at", info["sampleMs"]}, {"age", info["ageMs"]}, {"shows", info["shows"]},
			{"more", info["more"].toBool()}, {"buses", buses}};
	}
}
