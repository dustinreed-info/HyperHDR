"""Read WLED limiter estimates only. There is no physical current sensor in this API."""
import argparse
import csv
import json
import math
import time
import urllib.request
from pathlib import Path

from paired_cadence import LocalOnly, private


HEADER = ("elapsed_s", "estimated_mA", "configured_limit_mA", "packets_accepted",
          "lock_misses", "brightness_setting")


def counters(status, player):
    """Reject idle or unrelated output. A retained estimate can survive power-off."""
    state, info = status["state"], status["info"]
    if not (state["on"] and info["live"] and info.get("lm") == "DDP"
            and info.get("lip") == player and not state.get("lor", 0)):
        raise ValueError("Expected the specified player to be active on the receiver")
    led, ddp = info["leds"], info["ddp"]
    if ddp.get("format") != "RGBW64" or ddp.get("fallback"):
        raise ValueError("Expected native RGBW64")
    return led["pwr"], led["maxpwr"], ddp["rx"], ddp["lockMiss"], state["bri"]


def record(receiver, player, duration, output):
    """Use slow, unicast GETs with no redirects. Record no network identities or images."""
    http = urllib.request.build_opener(urllib.request.ProxyHandler({}), LocalOnly())
    if player == receiver or not 3 <= duration <= 3600:
        raise ValueError("Use distinct devices and a 3–3600 second sample")
    with output.open("x", newline="", encoding="ascii") as out:
        writer = csv.writer(out, lineterminator="\n")
        writer.writerow(HEADER)
        start = time.monotonic()
        while True:
            with http.open("http://" + receiver + "/json", timeout=4) as response:
                sample = counters(json.loads(response.read(65536)), player)
            elapsed = time.monotonic() - start
            writer.writerow([round(elapsed, 3), *sample])
            out.flush()
            if elapsed >= duration:
                return
            time.sleep(min(3, duration - elapsed))


def summarize(path):
    """Summarize one stable brightness and limiter configuration, excluding reset counters."""
    values = []
    with path.open(newline="", encoding="ascii") as f:
        rows = csv.reader(f)
        if tuple(next(rows, ())) != HEADER:
            raise ValueError("Unexpected sample header")
        for row in rows:
            if len(row) != len(HEADER):
                raise ValueError("Incomplete sample")
            t = float(row[0])
            ma, limit, rx, missed, brightness = map(int, row[1:])
            if not (math.isfinite(t) and t >= 0 and 0 < ma <= limit and
                    0 < brightness <= 255 and min(rx, missed) >= 0):
                raise ValueError("Unknown or invalid estimate")
            if not values:
                start, initial_rx, initial_misses, budget, level = t, rx, missed, limit, brightness
            elif (t <= last_t or rx < last_rx or missed < last_miss or
                  (limit, brightness) != (budget, level)):
                raise ValueError("Discontinuous sample")
            values.append(ma)
            last_t, last_rx, last_miss = t, rx, missed
    if len(values) < 2 or last_rx == initial_rx:
        raise ValueError("Insufficient live samples")
    return dict(samples=len(values), seconds=round(last_t - start, 3),
                min_estimated_mA=min(values), max_estimated_mA=max(values),
                budget_mA=budget, at_budget_samples=values.count(budget),
                packets=last_rx - initial_rx, lock_misses=last_miss - initial_misses)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("csv", type=Path)
    parser.add_argument("--record", nargs=2, type=private, metavar=("WLED_IP", "PLAYER_IP"))
    parser.add_argument("--seconds", type=int, default=60)
    args = parser.parse_args()
    if args.record:
        record(*args.record, args.seconds, args.csv)
    print(json.dumps(summarize(args.csv), indent=2))
