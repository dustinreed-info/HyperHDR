"""Compare a paired Android sender with interval counters from the RGBW64 WLED fork."""
from contextlib import contextmanager
import argparse
import getpass
import ipaddress
import itertools
import json
import time
import urllib.request
from pathlib import Path


STAGES = ("callback", "locked", "present")
COUNTERS = ("rx", "push", "drop", "discard", "lockMiss", "entryMiss", "bursts")


def private(value):
    addr = ipaddress.IPv4Address(value)
    if not any(addr in ipaddress.IPv4Network(block) for block in
               ("10.0.0.0/8", "172.16.0.0/12", "192.168.0.0/16")):
        raise ValueError("Use a private IPv4 address")
    return str(addr)


class LocalOnly(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, *args, **kwargs):
        raise ValueError("Unexpected WLED redirect")


@contextmanager
def paired_states(tv, player):
    """Open two read-only state clients. Close both if either authentication fails."""
    if tv == player:
        raise ValueError("Use separate TV and player addresses")
    import websocket
    from benchmark import request

    numbers = itertools.count(1)
    sockets = []
    try:
        for host, label in [(tv, "TV"), (player, "Player")]:
            password = getpass.getpass(label + " HyperHDR password: ")
            ws = websocket.create_connection("ws://" + host + ":8090/", timeout=4, suppress_origin=True,
                                             http_no_proxy=[host], redirect_limit=0)
            sockets.append(ws)
            request(ws, numbers, "authorize", "login", password=password)

        def state(ws):
            r = request(ws, numbers, "current-state", "ambilight", instance=0, poll="off")
            return [r["androidCapture"], r["priority"], r.get("input", {}).get("processed"),
                    r["output"]["sent"], r["output"]["errors"]]

        yield lambda: state(sockets[0]), lambda: state(sockets[1])
    finally:
        for ws in sockets:
            ws.close()


def collect(tv, player, receiver, seconds, save):
    """Read only the two authenticated state endpoints and the dedicated receiver statistics."""
    if len({tv, player, receiver}) != 3:
        raise ValueError("Use three distinct devices")
    http = urllib.request.build_opener(urllib.request.ProxyHandler({}), LocalOnly())

    def read(path):
        with http.open("http://" + receiver + path, timeout=4) as response:
            return json.loads(response.read(65536))

    def check_source():
        info = read("/json/info")
        if not info["live"] or info.get("lm") != "DDP" or info.get("lip") != player:
            raise ValueError("Expected the selected player to be the live WLED sender")

    check_source()
    with paired_states(tv, player) as (tv_state, player_state):
        with save.open("x", encoding="utf8") as out:
            start = time.monotonic()
            while True:
                a = tv_state()
                begin = time.monotonic()
                b = player_state()
                before = time.monotonic()
                raw = read("/json/ddp?bins")
                after = time.monotonic()
                stats = raw["ddp"]
                # Store an allowlist only. Do not export addresses, credentials or media.
                ddp = {key: stats[key] for key in (*COUNTERS, "bounds", "format", "fallback")}
                for stage in STAGES:
                    ddp[stage] = {key: stats[stage][key] for key in ("n", "bins")}
                row = dict(tv=a, player=b, mono=round((before+after)/2-start, 4),
                           player_mono=round((begin+before)/2-start, 4),
                           rtt=round(after-before, 4), age=raw["cacheAge"], ddp=ddp)
                print(json.dumps(row, separators=(",", ":")), file=out, flush=True)
                if after-start >= seconds:
                    break
                time.sleep(min(5, seconds-(after-start)))
        check_source()


def analyze(rows):
    """Use histogram differences, never the lifetime percentiles or a reset counter."""
    if len(rows) < 2:
        raise ValueError("At least two samples required")
    first, last = rows[0], rows[-1]
    bounds = first["ddp"]["bounds"]
    if bounds != sorted(set(bounds)) or 50 not in bounds:
        raise ValueError("Unexpected timing buckets")
    previous = None
    for row in rows:
        d = row["ddp"]
        if (row["tv"][:2] != [14, 255] or row["player"][:2] != [1, 150]
                or d["format"] != "RGBW64" or d["fallback"] or d["bounds"] != bounds):
            raise ValueError("Requires one uninterrupted paired RGBW64 interval")
        values = [row["tv"][3], *row["player"][2:], *(d[k] for k in COUNTERS)]
        if any(type(n) is not int or n < 0 for n in values):
            raise ValueError("Missing sender or receiver counters")
        for stage in STAGES:
            bins = d[stage]["bins"]
            if len(bins) != len(bounds)+1 or sum(bins) != d[stage]["n"]:
                raise ValueError("Inconsistent receiver timing data")
            values.extend(bins)
        if previous is not None:
            if row["mono"] <= prior_time or any(x < y for x, y in zip(values, previous)):
                raise ValueError("Non-monotonic time or counters")
            if values[0] != previous[0]:
                raise ValueError("TV transmitted during player output")
        previous, prior_time = values, row["mono"]
    elapsed = last["mono"] - first["mono"]
    # A failed nonblocking snapshot in WLED can return older counters. Subtract their
    # age from receiver sample times. The player was polled separately.
    receiver_time = elapsed - (last["age"]-first["age"])/1000
    player_time = last.get("player_mono", last["mono"]) - first.get("player_mono", first["mono"])
    if min(receiver_time, player_time) <= 0:
        raise ValueError("No fresh receiver or player data")
    result = dict(seconds=round(elapsed, 3), samples=len(rows),
                  receiver_seconds=round(receiver_time, 3), player_seconds=round(player_time, 3),
                  max_rtt_ms=round(max(r["rtt"] for r in rows)*1000, 1),
                  max_cache_ms=max(r["age"] for r in rows))
    for i, name in enumerate(("processed", "sent", "errors"), 2):
        result[name] = last["player"][i] - first["player"][i]
    for key in COUNTERS:
        result[key] = last["ddp"][key]-first["ddp"][key]
    for name in STAGES:
        bins = [x-y for x, y in zip(last["ddp"][name]["bins"], first["ddp"][name]["bins"])]
        count = sum(bins)
        if count <= 0:
            raise ValueError("No new receiver intervals")

        def upper(percentile):
            total = 0
            for limit, number in zip(bounds, bins):
                total += number
                if total*100 >= percentile*count:
                    return limit
            return None  # Open-ended overflow bucket.

        result[name] = dict(intervals=count, p95_upper_ms=upper(95), p99_upper_ms=upper(99),
                            over50=sum(bins[bounds.index(50)+1:]))
    rates = {k: round(result[k]/player_time, 2) for k in ("processed", "sent")}
    rates["rx"] = round(result["rx"]/receiver_time, 2)
    for stage in STAGES:
        rates[stage] = round(result[stage]["intervals"]/receiver_time, 2)
    result["per_second"] = rates
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("file", type=Path, help="Read an existing JSONL run, or create one with --live")
    parser.add_argument("--live", nargs=3, type=private, metavar=("TV", "PLAYER", "WLED"))
    parser.add_argument("--seconds", type=int, default=90)
    options = parser.parse_args()
    if options.live:
        if not 5 <= options.seconds <= 86400:
            parser.error("Select 5 to 86400 seconds")
        collect(*options.live, options.seconds, options.file)
    print(json.dumps(analyze([json.loads(line) for line in options.file.read_text().splitlines()]), indent=2))
