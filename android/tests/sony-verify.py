"""Check simulated HDMI 2 on an isolated emulator with a disposable file output and a test key."""
import argparse
import io
import itertools
import json
from pathlib import Path
import re
import subprocess
import time
from xml.etree import ElementTree

import websocket
from PIL import Image
from benchmark import fixture, request

PACKAGE = "info.dustinreed.ambilight.simulator"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--serial", required=True)
    parser.add_argument("--adb", default="adb")
    parser.add_argument("--mode", type=Path, required=True)
    args = parser.parse_args()
    if not re.fullmatch(r"emulator-\d+", args.serial):
        raise ValueError("Only test emulators are allowed")
    target = [args.adb, "-s", args.serial]

    def adb(*cmd):
        return subprocess.check_output(target + list(cmd), timeout=12)

    if adb("shell", "getprop", "ro.kernel.qemu").strip() != b"1":
        raise RuntimeError("Not an emulator")
    if b"null" not in adb("shell", "dumpsys", "media_projection"):
        raise RuntimeError("Stop screen sharing on the emulator first")
    stored = adb("exec-out", "run-as", PACKAGE, "cat", "no_backup/hdmi2.gcm")
    if len(stored) != 41 or b"fixtureOnly42" in stored:
        raise RuntimeError("Check simulator key storage")
    password = ElementTree.fromstring(adb("exec-out", "run-as", PACKAGE,
                                          "cat", "shared_prefs/login.xml")).find('string[@name="initial"]').text
    port = adb("forward", "tcp:0", "tcp:8090").decode().strip()
    numbers = itertools.count(1000)
    ws = None

    def select(name):
        args.mode.write_text(name, encoding="ascii")

    def read():
        data = request(ws, numbers, "current-state", "ambilight", instance=0, poll="off")
        output = data.get("output", {})
        return (data["androidCapture"], data["priority"], output.get("sent", 0),
                output.get("errors", 0), data.get("input", {}).get("processed", 0))

    def expect(state, priority, greater_than=None, seconds=10):
        end = time.monotonic() + seconds
        while True:
            info = read()
            if info[:2] == (state, priority) and (greater_than is None or info[2] > greater_than):
                if info[3]:
                    raise RuntimeError("DDP submission error")
                print("Capture, priority, sent, errors, mapped", info, flush=True)
                return info[2]
            if time.monotonic() >= end:
                raise RuntimeError("Expected " + str((state, priority)) + " and saw " + str(info))
            time.sleep(.15)

    # A settings update before the first frame must replace the factory single-zone map.
    # An output array can be padded with black, so checking packet size alone misses this bug.
    def verify_layout(rgbw):
        ws.send(json.dumps(dict(tan=52, command="ledcolors", subcommand="ledstream-start",
                                fps=30, rgbw=rgbw)))
        start = time.monotonic()
        best = 0
        try:
            while time.monotonic() - start < 4:
                msg = ws.recv()
                if not isinstance(msg, str):
                    continue
                event = json.loads(msg)
                if event.get("command") != "ledcolors-ledstream-update":
                    continue
                data = event["result"]
                led = data.get("leds", [])
                white = data.get("white", []) if rgbw else [0] * 165
                if len(led) != 495 or len(white) != 165:
                    continue
                lit = sum(max(led[3*i:3*i+3] + [white[i]]) > 8 for i in range(165))
                best = max(lit, best)
                if lit == 165:
                    print("All 165 zones active", "ICE output" if rgbw else "mapped input", flush=True)
                    return
            raise RuntimeError(f"Only {best}/165 zones responded to the pre-capture layout")
        finally:
            ws.send(json.dumps(dict(tan=53, command="ledcolors", subcommand="ledstream-stop")))

    def verify_preview():
        ws.send(json.dumps(dict(tan=31, command="ledcolors", subcommand="imagestream-start",
                                fps=30, generation=1, overlay="none")))
        start = time.monotonic()
        seen = 0
        try:
            while time.monotonic() - start < 6 and seen < 5:
                msg = ws.recv()
                if isinstance(msg, str):
                    if json.loads(msg).get("success") is False:
                        raise RuntimeError("Live Preview request was rejected")
                    continue
                if not msg.startswith(b"\xff\xd8"):
                    continue
                pic = Image.open(io.BytesIO(msg)).convert("RGB")
                samples = [pic.getpixel((pic.width * n // 8, pic.height // 2)) for n in (1, 3, 5, 7)]
                for k in range(3):
                    if samples[k][k] < 80 or samples[k][k] != max(samples[k]):
                        raise RuntimeError("RGB order mismatch " + str(samples))
                if min(samples[3]) < 200:
                    raise RuntimeError("Missing white band")
                seen += 1
        finally:
            ws.send(json.dumps(dict(tan=32, command="ledcolors", subcommand="imagestream-stop")))
        if seen != 5:
            raise RuntimeError("Insufficient live preview pictures")
        print("Five preview frames passed RGB and white swatches", flush=True)

    try:
        ws = websocket.create_connection("ws://127.0.0.1:" + port + "/", timeout=8, suppress_origin=True)
        request(ws, numbers, "authorize", "login", password=password)
        original = request(ws, numbers, "config", "getconfig")
        local = fixture(original)
        local["smoothing"]["continuousOutput"] = False
        select("other")
        expect(7, 255)
        try:
            request(ws, numbers, "config", "setconfig", config=local)
            time.sleep(1)
            if expect(7, 255):
                raise RuntimeError("DDP active on a different input")
            select("active")
            expect(8, 150, 0)
            verify_preview()
            verify_layout(False)
            verify_layout(True)
            select("dark")
            expect(11, 255)
            select("large")
            expect(8, 150, read()[2])
            time.sleep(1)
            verify_preview()
            select("blocked")
            expect(12, 255)
            select("active")
            time.sleep(3.5)
            expect(12, 255)
            select("other")
            expect(7, 255)
            select("active")
            expect(8, 150, read()[2])
            try:
                adb("shell", "input", "keyevent", "KEYCODE_SLEEP")
                expect(2, 255)
                time.sleep(.8)
                still = expect(2, 255)
                time.sleep(1)
                if expect(2, 255) != still:
                    raise RuntimeError("DDP continued in standby")
            finally:
                adb("shell", "input", "keyevent", "KEYCODE_WAKEUP")
            expect(8, 150, still)
            select("offline")
            expect(9, 255)
            select("active")
            expect(8, 150, read()[2])
            select("other")
            expect(7, 255)
            select("unsupported")
            expect(13, 255)
            select("active")
            time.sleep(2)
            expect(13, 255)
        finally:
            select("other")
            request(ws, numbers, "config", "setconfig", config=original)
            if request(ws, numbers, "config", "getconfig") != original:
                raise RuntimeError("Restore test backup")
            print("File output restored", flush=True)
    finally:
        if ws:
            ws.close()
        adb("forward", "--remove", "tcp:" + port)


if __name__ == "__main__":
    main()
