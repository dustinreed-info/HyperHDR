"""Exercise two disposable paired apps on one emulator with projection or an edge sender."""
import argparse
import itertools
import re
import socket
import subprocess
import threading
import time
from pathlib import Path
from xml.etree import ElementTree

import websocket
from benchmark import request

APP = "info.dustinreed.ambilight."
TV, PLAYER = APP + "simulator", APP + "playerfixture"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--adb", default="adb")
    parser.add_argument("--serial", required=True)
    parser.add_argument("--mode", required=True, type=Path)
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--still", action="store_true", help="Test reselection from a stationary emulator launcher")
    modes.add_argument("--idle", action="store_true", help="Check paired recovery messages with Android sharing stopped")
    modes.add_argument("--edges", action="store_true", help="Use DRGB from 10.0.2.2 without screen sharing")
    modes.add_argument("--edge-fallback", action="store_true", help="Use DRGB during an approved emulator session")
    modes.add_argument("--replies", action="store_true",
                       help="Test incomplete input replies and end with a terminal authorization refusal")
    parser.add_argument("--late-unlock", action="store_true",
                        help="Test a delayed unlock on two --late-unlock fixture builds")
    parser.add_argument("--hold", type=int, default=7, help="Seconds per still-menu check, default 7")
    args = parser.parse_args()
    if args.hold < 7 or args.hold > 600 or (args.hold != 7 and not args.still):
        parser.error("Use --hold 7 through 600 with --still")
    if args.late_unlock and (args.idle or args.edges or args.edge_fallback or args.still or args.replies):
        parser.error("Delayed unlock needs a moving test picture")
    if not re.fullmatch("emulator-[0-9]+", args.serial):
        raise ValueError("Requires an emulator")

    def adb(*args2):
        return subprocess.check_output([args.adb, "-s", args.serial, *args2], timeout=12)

    if adb("shell", "getprop ro.kernel.qemu").strip() != b"1":
        raise ValueError("Refusing a physical device")
    def projection():
        return adb("shell", "dumpsys media_projection").strip().splitlines()[-1].strip()

    if args.idle or args.edges:
        if projection() != b"null":
            raise ValueError("Stop sharing first")
    elif PLAYER.encode() not in projection():
        raise ValueError("Start sharing from the player fixture on the emulator")
    if args.mode.read_text().strip() not in ("active", "other"):
        raise ValueError("Supply the HDMI simulator control file")

    numbers = itertools.count(800)
    clients = {}
    ports = []
    original = args.mode.read_text()

    def status(package):
        data = request(clients[package], numbers, "current-state", "ambilight", instance=0, poll="off")
        return data["androidCapture"], data["priority"]

    def expect(label, tv, player):
        deadline = time.monotonic() + 10
        drained = False
        while True:
            states = status(TV), status(PLAYER)
            if states[0] == (18, 255):
                drained = True
            if states[0] == (7, 255) and states[1][1] == 150:
                raise RuntimeError("TV resumed before player output stopped")
            if states == (tv, player):
                if label == "other" and not drained:
                    raise RuntimeError("No handoff interval observed after a player grant")
                print(label, states, flush=True)
                return
            if time.monotonic() > deadline:
                raise RuntimeError(f"{label} got {states}")
            time.sleep(.2)

    try:
        for package in (TV, PLAYER):
            code = ElementTree.fromstring(adb("exec-out", "run-as", package,
                                              "cat", "shared_prefs/login.xml")).find('string[@name="initial"]').text
            # A third service may start at boot and change port assignment. Only send
            # this disposable credential to the fixture's own HTTP listener.
            uid = int(adb("shell", "run-as", package, "id", "-u").strip())
            sockets = adb("shell", "ss -ltnpe 2>/dev/null").decode()
            owned = [int(match[1]) for line in sockets.splitlines()
                     if f"uid:{uid} " in line and (match := re.search(r":(809\d|81\d\d)\s", line))]
            if not owned:
                raise RuntimeError("Fixture has no HTTP listener")
            port = adb("forward", "tcp:0", f"tcp:{min(owned)}").decode().strip()
            ports.append(port)
            ws = websocket.create_connection("ws://127.0.0.1:" + port, timeout=4, suppress_origin=True)
            clients[package] = ws
            request(ws, numbers, "authorize", "login", password=code)
            cfg = request(ws, numbers, "config", "getconfig")
            if cfg["device"]["type"] != "file":
                raise RuntimeError("File outputs required")

        if args.edges or args.edge_fallback:
            if args.edge_fallback:
                args.mode.write_text("active")
                expect("before external colors", (14, 255), (1, 150))
            # A sender keeps transmitting even when the television is on another input.
            # Only packets that arrive during a current route grant may reach priority 150.
            if b"OK" not in adb("emu", "redir", "add", "udp:18887:21324"):
                raise RuntimeError("Could not forward the emulator UDP port")
            stop = threading.Event()

            def stream():
                with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as source:
                    for tick in itertools.count():
                        if stop.wait(.04):
                            break
                        source.sendto(bytes([2, 1]) + bytes([55, 72, 100 + tick % 90])*96, ("127.0.0.1", 18887))

            worker = threading.Thread(target=stream)
            worker.start()
            try:
                changes = (("active", 14, 24), ("other", 7, 15), ("active", 14, 24),
                           ("offline", 21, 15), ("active", 14, 24))
                for selected, tv, player in changes[:1] if args.edge_fallback else changes:
                    args.mode.write_text(selected)
                    expect(selected, (tv, 255), (player, 150 if player == 24 else 255))
                if args.edge_fallback:
                    time.sleep(2.2)
                    expect("edge ownership during sharing", (14, 255), (24, 150))
                else:
                    try:
                        adb("shell", "input keyevent KEYCODE_SLEEP")
                        expect("standby with incoming packets", (2, 255), (2, 255))
                        time.sleep(1)
                        if status(PLAYER) != (2, 255):
                            raise RuntimeError("Incoming packet restarted output while asleep")
                    finally:
                        adb("shell", "input keyevent KEYCODE_WAKEUP")
                    expect("automatic wake", (14, 255), (24, 150))
            finally:
                stop.set()
                worker.join()
                adb("emu", "redir", "del", "udp:18887")
            if args.edge_fallback:
                expect("sender stopped, sharing resumed", (14, 255), (1, 150))
                if PLAYER.encode() not in projection():
                    raise RuntimeError("Android sharing ended during handoff")
                return
            expect("sender stopped", (14, 255), (25, 255))
            if projection() != b"null":
                raise RuntimeError("Edge input requested Android sharing")
            return

        if args.idle:
            # No new projection, no LED priority and no change to sharing state even when
            # the TV loses input information and then sees HDMI 2 again.
            for selected, code in (("active", 20), ("other", 7), ("offline", 21), ("active", 20)):
                args.mode.write_text(selected)
                expect("idle " + selected, (code, 255), (19, 255))
                if projection() != b"null":
                    raise RuntimeError("Unexpected sharing during idle test")
            return

        if args.replies:
            args.mode.write_text("active")
            expect("initial", (14, 255), (1, 150))
            for fault in ("incomplete", "empty-input"):
                args.mode.write_text(fault)
                deadline = time.monotonic()+10
                while True:
                    states = status(TV), status(PLAYER)
                    if states in (((17, 255), (15, 255)), ((21, 255), (15, 255))):
                        print(fault, states, flush=True)
                        break
                    if time.monotonic() > deadline:
                        raise RuntimeError("Incomplete input did not release player output")
                    time.sleep(.2)
                # A valid reply following the fault must be sufficient, with no manual retry.
                args.mode.write_text("active")
                expect("recovered after " + fault, (14, 255), (1, 150))
                if states[0][0] != 21:
                    raise RuntimeError("Temporary input failure reported as a permission error")
            args.mode.write_text("auth")
            expect("access denied", (17, 255), (15, 255))
            args.mode.write_text("active")
            deadline = time.monotonic()+6
            while time.monotonic() < deadline:
                if (status(TV), status(PLAYER)) != ((17, 255), (15, 255)):
                    raise RuntimeError("Resumed after explicit denial")
                time.sleep(.25)
            print("Denial remained terminal", flush=True)
            return

        if args.still:
            adb("shell", "input keyevent KEYCODE_HOME")
            args.mode.write_text("active")
            time.sleep(5)
            print("Stationary screen before switch", status(PLAYER), flush=True)

            def held(seconds):
                # A single frame on reselection used to pass this test and then
                # silently expire. Check beyond four native priority timeouts.
                start = time.monotonic()
                observed = []
                while time.monotonic() - start < seconds:
                    sample = request(clients[PLAYER], numbers, "current-state", "ambilight",
                                     instance=0, poll="off")
                    state = (sample["androidCapture"], sample["priority"])
                    if state != (1, 150) or status(TV) != (14, 255):
                        raise RuntimeError("Stationary menu lost output after %.2fs, player %s" %
                                           (time.monotonic() - start, state))
                    observed.append(sample["input"]["processed"])
                    time.sleep(.2)
                fresh = observed[-1] - observed[0]
                if len(observed) < seconds * 2 or fresh < seconds // 2 + 1:
                    raise RuntimeError("Too few fresh mappings to confirm sustained menu capture")
                print("Stationary menu held", seconds, "seconds", len(observed), "checks", fresh, "new mappings", flush=True)

            for _ in range(2):
                args.mode.write_text("other")
                expect("other", (7, 255), (15, 255))
                args.mode.write_text("active")
                expect("still image reattached", (14, 255), (1, 150))
                held(args.hold)
            args.mode.write_text("offline")
            expect("no input confirmation", (21, 255), (15, 255))
            time.sleep(2)
            if status(PLAYER) != (15, 255):
                raise RuntimeError("Menu refreshed without input confirmation")
            args.mode.write_text("active")
            expect("still after reconnect", (14, 255), (1, 150))
            held(7)
            try:
                adb("shell", "input keyevent KEYCODE_SLEEP")
                expect("standby on menu", (2, 255), (2, 255))
                time.sleep(2)
                if status(PLAYER) != (2, 255):
                    raise RuntimeError("Menu restarted during standby")
            finally:
                adb("shell", "input keyevent KEYCODE_WAKEUP")
            expect("still after wake", (14, 255), (1, 150))
            held(7)
            if PLAYER.encode() not in projection():
                raise RuntimeError("Player sharing stopped")
            return

        for mode, tv, player in (("active", 14, 1), ("other", 7, 15), ("active", 14, 1),
                                 ("offline", 21, 15), ("active", 14, 1)):
            args.mode.write_text(mode)
            expect(mode, (tv, 255), (player, 150 if player == 1 else 255))
        args.mode.write_text("slow")
        deadline = time.monotonic() + 11
        while time.monotonic() < deadline:
            if status(TV) != (14, 255) or status(PLAYER) != (1, 150):
                raise RuntimeError("Lost the selected route during slow input checks")
            time.sleep(.2)
        print("Slow route held", flush=True)
        args.mode.write_text("active")
        def wake():
            try:
                adb("shell", "input keyevent KEYCODE_SLEEP")
                expect("standby", (2, 255), (2, 255))
            finally:
                wake_start = time.monotonic()
                adb("shell", "input keyevent KEYCODE_WAKEUP")
            if args.late_unlock:
                samples = 0
                while time.monotonic()-wake_start < 1.8:
                    if status(TV) != (2, 255) or status(PLAYER) != (2, 255):
                        raise RuntimeError("Output available while the display reported locked")
                    samples += 1
                    time.sleep(.15)
                if samples < 2:
                    raise RuntimeError("Too few observations during delayed unlock")
                print("Both controllers paused during delayed unlock", flush=True)

        wake()
        if args.late_unlock:
            # Return to standby before the deferred retry can succeed, then wake again.
            wake()
        expect("resume", (14, 255), (1, 150))
        if args.late_unlock:
            args.mode.write_text("other")
            expect("other", (7, 255), (15, 255))
            wake()
            expect("wake on other input", (7, 255), (15, 255))
            args.mode.write_text("active")
            expect("reselected after wake", (14, 255), (1, 150))
            if PLAYER.encode() not in projection():
                raise RuntimeError("Android session ended")

        # Exercise an actual dropped TLS connection in addition to a simulated Sony API outage.
        def wait_player(expected, limit):
            deadline = time.monotonic() + limit
            while status(PLAYER) != expected:
                if time.monotonic() > deadline:
                    raise RuntimeError("Player did not reach " + str(expected))
                time.sleep(.1)

        clients.pop(TV).close()
        try:
            adb("shell", "am", "force-stop", TV)
            wait_player((15, 255), 3)
            print("Player released after TV process loss", flush=True)
        finally:
            adb("shell", "am", "start", "-W", "-n", TV + "/info.dustinreed.ambilight.Dashboard")
        wait_player((1, 150), 12)
        print("Player recovered after restarting the TV fixture", flush=True)
    finally:
        args.mode.write_text(original)
        for ws in clients.values():
            ws.close()
        for port in ports:
            adb("forward", "--remove", "tcp:" + port)


if __name__ == "__main__":
    main()
