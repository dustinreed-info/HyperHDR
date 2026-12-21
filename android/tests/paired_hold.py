"""Check sustained paired HDMI 2 priority without changing playback or polling the LEDs."""
import argparse
import csv
import json
import math
from pathlib import Path
import time

from paired_cadence import paired_states, private


HEADER = "sec,tv,tv_priority,tv_tx,player,player_priority,mapped,tx,errors".split(",")


def collect(path, tv, player, seconds):
    """Sample only counters and route state. Repeat the TV reading for four player polls."""
    with paired_states(tv, player) as (tv_state, player_state), path.open("x", newline="") as out:
        writer = csv.writer(out, lineterminator="\n")
        writer.writerow(HEADER)
        start = time.monotonic()
        index = 0
        while time.monotonic()-start < seconds:
            if index % 4 == 0:
                route = tv_state()
            sample = player_state()
            writer.writerow([round(time.monotonic()-start, 3), *route[:2], route[3], *sample])
            out.flush()
            if route[:2] != [14, 255] or sample[0] not in (1, 3):
                break
            index += 1
            time.sleep(.25)


def analyze(path):
    """Track every sampled loss and recovery. Leave an incomplete interval open."""
    with path.open(newline="") as source:
        reader = csv.reader(source)
        if next(reader, None) != HEADER:
            raise ValueError("Unexpected trace columns")
        rows = list(reader)
    if len(rows) < 2:
        raise ValueError("Need multiple player checks")
    incidents = []
    previous = first = mapped = None
    max_gap = 0
    for row in rows:
        sec = float(row[0])
        tv, priority, tv_tx, player, active, count, tx, errors = [int(v) if v else None for v in row[1:]]
        if ((tv, priority) != (14, 255) or player not in (1, 3) or active not in (150, 255)
                or any(v is None or v < 0 for v in (tx, errors, tv_tx))
                or not math.isfinite(sec) or sec < 0):
            raise ValueError("Expected a paired HDMI 2 trace")
        if first is None:
            first = sec, tv_tx, tx, errors
        if previous is not None:
            if sec <= previous[0] or tx < previous[1] or tv_tx != first[1] or errors < previous[2]:
                raise ValueError("Clock or counters reset, or TV transmitted")
            max_gap = max(max_gap, sec-previous[0])
        previous = sec, tx, errors
        if count is not None:
            if count < 0 or (mapped is not None and count < mapped):
                raise ValueError("Mapping counter reset")
            mapped = count
        pending = incidents and incidents[-1]["recovered"] is None
        if (player, active) != (1, 150):
            if not pending:
                incidents.append(dict(first_seen=sec, stale=False, recovered=None))
            if player == 3:
                incidents[-1]["stale"] = True
        elif pending:
            incidents[-1]["recovered"] = sec
    return dict(seconds=round(sec-first[0], 3), samples=len(rows), max_poll_gap=round(max_gap, 3),
                tx=tx-first[2], errors=errors-first[3], interruptions=incidents)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("file", type=Path)
    parser.add_argument("--live", nargs=2, type=private, metavar=("TV", "PLAYER"))
    parser.add_argument("--seconds", type=int, default=40)
    args = parser.parse_args()
    if args.live:
        if not 5 <= args.seconds <= 600:
            parser.error("Choose 5 to 600 seconds")
        collect(args.file, *args.live, args.seconds)
    print(json.dumps(analyze(args.file), indent=2))
