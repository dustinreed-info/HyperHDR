"""Read per-zone activity counters without taking screenshots or writing HyperHDR settings."""
import argparse
import getpass
import itertools
import json
import time

import websocket
from benchmark import request


def summarize(label, samples, count, groups):
    if not samples:
        raise RuntimeError(label + " stream had no data")
    if any(len(sample) != 4*count for sample in samples):
        raise RuntimeError("Settings and LED stream sizes differ")
    ranges = [max(values)-min(values) for values in zip(*samples)]
    moving = [max(ranges[offset:offset+4]) > 3 for offset in range(0, len(ranges), 4)]
    start = 0
    summary = []
    for size in groups:
        summary.append(f"{sum(moving[start:start+size])}/{size}")
        start += size
    print(f"{label} • {len(samples)} updates • {sum(moving)}/{count} changing • groups " + ", ".join(summary))
    return sum(moving)


def inspect_groups(leds, samples, groups):
    """Inspect the first logical address per strip. W is a preview of the single DDP channel."""
    start = 0
    for size in groups:
        geometry = [(z['hmin'], z['hmax'], z['vmin'], z['vmax']) for z in leds[start:start+size]]
        first = 4*start
        whites = [s[first+3] for s in samples]
        colors = {bytes(s[first:first+4]) for s in samples}
        print(f"Addresses {start}–{start+size-1} • {len(set(geometry))} unique sample areas • "
              f"address {start} had {len(colors)} distinct ICE values • W {min(whites)}–{max(whites)} of 255")
        start += size
    print("The controller splits W into warm and cool. These counters cannot measure the physical emitters.")


def collect(ws, rgbw, count, seconds):
    ws.send(json.dumps(dict(tan=52, command="ledcolors", subcommand="ledstream-start", fps=30, rgbw=rgbw)))
    samples = []
    try:
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            message = ws.recv()
            if not isinstance(message, str):
                continue
            event = json.loads(message)
            if event.get("success") is False:
                raise RuntimeError("The LED stream was denied")
            if event.get("command") != "ledcolors-ledstream-update":
                continue
            data = event["result"]
            if bool(data.get("rgbw")) != rgbw:
                continue
            values = data.get("leds", [])
            white = data.get("white", []) if rgbw else [0] * count
            if len(values) != 3*count or len(white) != count:
                continue
            pixels = bytearray(count*4)
            for i in range(3):
                pixels[i::4] = bytes(values[i::3])
            pixels[3::4] = bytes(white)
            samples.append(pixels)
    finally:
        ws.send(json.dumps(dict(tan=53, command="ledcolors", subcommand="ledstream-stop")))
    return samples


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=int, default=18094)
    parser.add_argument("--seconds", type=int, choices=range(2, 16), default=5)
    parser.add_argument("--groups", type=int, nargs="+")
    args = parser.parse_args()
    password = getpass.getpass("HyperHDR web password: ")
    ws = websocket.create_connection(f"ws://127.0.0.1:{args.port}/", timeout=6, suppress_origin=True)
    try:
        numbers = itertools.count(100)
        request(ws, numbers, "authorize", "login", password=password)
        leds = request(ws, numbers, "config", "getconfig")["leds"]
        count = len(leds)
        groups = args.groups or [count]
        if min(groups) <= 0 or sum(groups) != count or count > 8192:
            raise ValueError("Use positive group lengths totaling the configured count, up to 8192")
        for rgbw in (False, True):
            samples = collect(ws, rgbw, count, args.seconds)
            active = summarize("ICE output" if rgbw else "Mapped input", samples, count, groups)
            if rgbw:
                inspect_groups(leds, samples, groups)
            if active <= 1 and count > 1:
                print("Check for a static scene or a stale layout. Repeat with moving content across every edge.")
    finally:
        ws.close()


if __name__ == "__main__":
    main()
