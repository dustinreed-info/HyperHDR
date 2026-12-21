"""Exercise an authorized sleep/wake session with file output on a disposable Android emulator."""
import argparse
import getpass
import itertools
import re
import subprocess
import time

import websocket
from benchmark import fixture, request


def check(adb, serial, password, restore=False, player=False):
    if not re.fullmatch(r"emulator-[0-9]+", serial):
        raise ValueError("Use a disposable emulator")
    target = [adb, "-s", serial]

    def shell(*args):
        return subprocess.check_output(target + ["shell", *args], timeout=12, text=True).strip()

    if shell("getprop", "ro.kernel.qemu") != "1":
        raise RuntimeError("Only emulator instances are eligible")
    package = "info.dustinreed.ambilight"
    if player:
        package += ".playerfixture"
    process = shell("pidof", package + ":runtime")
    port = subprocess.check_output(target + ["forward", "tcp:0", "tcp:8090"], text=True).strip()
    ws = None
    numbers = itertools.count(100)
    try:
        ws = websocket.create_connection("ws://127.0.0.1:" + port + "/", timeout=8, suppress_origin=True)
        request(ws, numbers, "authorize", "login", password=password)

        def read():
            info = request(ws, numbers, "current-state", "ambilight", instance=0, poll="off")
            return (info["androidCapture"], info["priority"], info.get("output", {}).get("sent", 0))

        def expect(state, priority, after=None, seconds=8):
            end = time.monotonic() + seconds
            while True:
                status = read()
                if status[:2] == (state, priority) and (after is None or status[2] > after):
                    print("Capture, priority, local DDP submissions", status, flush=True)
                    return status[2]
                if time.monotonic() > end:
                    raise RuntimeError("Unexpected capture/priority/sent " + str(status))
                time.sleep(.2)

        original = request(ws, numbers, "config", "getconfig")
        local = fixture(original)
        local["smoothing"]["continuousOutput"] = False
        if restore:
            local["device"]["restoreOriginalState"] = True
            local["leds"] = [dict(hmin=i/146, hmax=(i+1)/146, vmin=0, vmax=1, group=0)
                             for i in range(146)]
        expect(0, 255)
        try:
            request(ws, numbers, "config", "setconfig", config=local)
            time.sleep(2)
            if expect(0, 255):
                raise RuntimeError("Output while idle")
            shell("am", "start", "-a", "android.intent.action.MAIN", "-c",
                  "android.intent.category.LEANBACK_LAUNCHER", "-n", package + "/info.dustinreed.ambilight.Dashboard")
            print("Approve sharing on the test emulator within 45 seconds.", flush=True)
            expect(1, 150, after=0, seconds=45)
            if restore:
                time.sleep(2)
            try:
                shell("input", "keyevent", "KEYCODE_SLEEP")
                expect(2, 255)
                time.sleep(1)
                stopped = expect(2, 255)
                time.sleep(1)
                if expect(2, 255) != stopped:
                    raise RuntimeError("Output continued in standby")
            finally:
                shell("input", "keyevent", "KEYCODE_WAKEUP")
            # A disposable emulator must have no PIN and its lock screen disabled.
            time.sleep(1)
            shell("input", "swipe", "700", "310", "250", "310", "300")
            expect(1, 150, after=stopped)
            if restore:
                time.sleep(2)
            if shell("pidof", package + ":runtime") != process:
                raise RuntimeError("Controller process restarted unexpectedly")
        finally:
            request(ws, numbers, "config", "setconfig", config=original)
            if request(ws, numbers, "config", "getconfig") != original:
                raise RuntimeError("Settings changed. Restore the saved test backup.")
            print("Original file output restored.", flush=True)
    finally:
        if ws:
            ws.close()
        subprocess.run(target + ["forward", "--remove", "tcp:" + port], check=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--serial", required=True)
    parser.add_argument("--adb", default="adb")
    parser.add_argument("--restore", action="store_true", help="Use the 146-address receiver with --restore")
    parser.add_argument("--player", action="store_true", help="Use the disposable, unpaired player fixture")
    args = parser.parse_args()
    check(args.adb, args.serial, getpass.getpass("Local test instance password: "), args.restore, args.player)
