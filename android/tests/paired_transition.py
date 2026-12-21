"""Replay sampled dev16 HDMI 2 transitions offline. See RESULTS.md for the trace format."""
import argparse
import json
import math
from pathlib import Path

# Monotonic times of commands issued to the TV, relative to the first poll loop.
EVENTS = {"standby": (1.407, 9.575), "return": (1.569, 8.443)}
HERE = Path(__file__).resolve().parent


def load(case):
    """Load device counters only. The private before/after service identity check is separate."""
    return [json.loads(line) for line in (HERE / f"paired-{case}-dev16.jsonl").read_text().splitlines()]


def require(condition, message):
    if not condition:
        raise ValueError(message)


def count(x):
    return type(x) is int and x >= 0


def evaluate(rows, case):
    """Check a complete active, idle and sustained recovery sequence for one sender."""
    leave, resume = EVENTS[case]
    previous = None
    baseline, hold, restored = [], [], []
    for row in rows:
        require(isinstance(row, list) and len(row) == 7, "malformed row")
        start, tv_power, player_power, tv, player, receiver, span = row
        require(all(type(x) in (int, float) and math.isfinite(x) for x in (start, span))
                and start >= 0 and 0 < span <= 1.5, "invalid polling time")
        require(all(isinstance(x, list) and len(x) == n for x, n in
                    ((tv, 5), (player, 5), (receiver, 4))), "missing device")
        on, live, from_player, rx = receiver
        require(all(type(x) is bool for x in receiver[:3]) and on == live == from_player,
                "unexpected receiver or inconsistent state")
        for device in (tv, player):
            require(all(count(device[i]) for i in (0, 1, 3, 4))
                    and (device[2] is None or count(device[2])), "invalid counters")
        require(count(rx) and tv[1] == 255 and tv[3:] == [0, 0] and player[4] == 0,
                "unexpected sender or error")
        power = (tv_power, player_power)
        awake = power == ("Awake", "Awake")
        require(awake or (case == "standby" and all(x in ("Awake", "Asleep", "Dozing")
                                                    for x in power)), "power state")
        tx = player[3]
        if previous is not None:
            t, duration, last_tx, last_rx = previous
            # Polls are concurrent across devices, successive iterations are serial.
            require(t + duration <= start + .002 and 0 < start - t <= 1.5, "poll gap or overlap")
            require(tx >= last_tx and rx >= last_rx, "counter reset")
        previous = start, span, tx, rx
        if live:
            require(tv[:2] == [14, 255] and player[:2] == [1, 150] and count(player[2]),
                    "unexpected live route")
            if start < leave:
                require(awake, "baseline asleep")
                if start + span <= leave:
                    baseline.append((start, tx, rx))
            elif hold:
                require(start >= resume and awake and tx > hold[-1][1] and rx > hold[-1][2],
                        "early or stale return")
                restored.append((start, tx, rx))
            else:
                require(start < resume and (case != "standby" or player_power != "Asleep"),
                        "missing release")
        else:
            require(start >= leave and not restored and tv[1] == player[1] == 255,
                    "unexpected loss of output")
            if start < resume:
                if case == "standby":
                    require(power == ("Asleep", "Asleep") and tv[0] == player[0] == 2,
                            "did not enter standby")
                else:
                    require(tv[0] == 21 and player[0] == 15, "did not release HDMI 2")
            else:
                require(hold and tv[0] in (2, 20, 21) and player[0] in (2, 15),
                        "unrecognized recovery")
            require(not hold or (tx, rx) == hold[-1][1:], "traffic while idle")
            hold.append((start, tx, rx))

    require(len(baseline) >= 2, "insufficient baseline")
    require(len(restored) >= 2 and all(restored[-1][i] > restored[0][i] for i in (1, 2)),
            "missing count progress")
    settled = [t for t, _, _ in hold if t < resume]
    require(len(settled) >= 3 and settled[-1] - settled[0] >= 2, "insufficient idle evidence")
    require(restored[-1][0] - restored[0][0] >= 20, "insufficient recovery evidence")
    return dict(polls=len(rows), settled_idle_polls=len(settled),
                first_live_poll_after_command_s=round(restored[0][0] - resume, 3),
                followup_s=round(restored[-1][0] - restored[0][0], 3),
                followup_tx=restored[-1][1] - restored[0][1],
                followup_rx=restored[-1][2] - restored[0][2])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("case", choices=EVENTS)
    args = parser.parse_args()
    print(json.dumps(evaluate(load(args.case), args.case), indent=2))
