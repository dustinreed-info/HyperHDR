"""Analyze sustained single-datagram RGBW64 output from paired_cadence.py offline."""
import argparse
import json
import math
from pathlib import Path

from paired_cadence import analyze


def intervals(rows):
    """Reconstruct polling windows from client-side monotonic midpoints and cache age."""
    previous = None
    for row in rows:
        player = row.get("player_mono")
        midpoint, rtt, age = row["mono"], row["rtt"], row["age"]
        if not all(type(x) in (float, int) and math.isfinite(x) and x >= 0
                   for x in (player, midpoint, rtt, age)):
            raise ValueError("Need separate player times, RTT and cache age")
        # The player query ended when the receiver query started. The cache can
        # predate the request. Allow 10 ms at either edge for clock quantization.
        end = midpoint-rtt/2
        begin = 2*player-end
        receiver = midpoint-age/1000
        if (begin > end+.001 or (previous is not None and
                (begin < previous[0]-.001 or receiver <= previous[1]))):
            raise ValueError("Overlapping queries or stale receiver samples")
        previous = midpoint+rtt/2, receiver
        yield begin, end, receiver-rtt/2-.01, receiver+rtt/2+.01


def delivery(rows, leds, minimum=113):
    """Keep contiguous busy windows separate from pauses and idle keepalives."""
    if type(leds) is not int or not 1 <= leds <= 180:
        raise ValueError("DriverNetWled::writeDdpRgbw64 requires 1–180 LEDs for one packet")
    if not math.isfinite(minimum) or minimum <= 0:
        raise ValueError("Specify a positive submission rate")
    bounds = list(intervals(rows))
    full = analyze(rows)
    if full["errors"]:
        raise ValueError("Resolve local send errors before comparing packet delivery")
    windows = []
    start = 0
    for stop in range(1, len(rows)+1):
        if stop < len(rows):
            left, right = rows[stop-1], rows[stop]
            elapsed = right["player_mono"]-left["player_mono"]
            if elapsed <= 0:
                raise ValueError("Non-monotonic player times")
            if right["player"][3]-left["player"][3] >= elapsed*minimum:
                continue
        # Only count submissions wholly inside the receiver's two polling
        # windows. Include *all* callbacks, even in the two guard intervals.
        if stop-start >= 4:
            inner = [i for i in range(start, stop)
                     if bounds[i][0] > bounds[start][3] and bounds[i][1] < bounds[stop-1][2]]
            if len(inner) >= 2:
                report = analyze(rows[start:stop])
                sent = rows[inner[-1]]["player"][3]-rows[inner[0]]["player"][3]
                # The histogram omits the first ever arrival. Entry contention
                # can omit more. A remaining gap may include packets in flight.
                callbacks = report["callback"]["intervals"] + report["entryMiss"]
                if not rows[start]["ddp"]["callback"]["n"]:
                    callbacks += 1
                report.update(first_index=start, last_index=stop-1, inner_sent=sent,
                              unmatched_in_window=max(0, sent-callbacks))
                windows.append(report)
        start = stop
    return dict(datagram_bytes=10+8*leds, minimum_sent_per_second=minimum, windows=windows)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("file", type=Path)
    parser.add_argument("--leds", type=int, required=True, help="Verified RGBW64 address count")
    parser.add_argument("--minimum", type=float, default=113, help="Minimum sustained submissions/s")
    args = parser.parse_args()
    samples = [json.loads(line) for line in args.file.read_text().splitlines()]
    print(json.dumps(delivery(samples, args.leds, args.minimum), indent=2))
