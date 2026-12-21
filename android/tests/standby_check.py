"""Two read-only snapshots of the XR-75X90K, paired onn and WLED across normal use."""
import argparse
import getpass
import hashlib
import itertools
import json
import re
import subprocess
import time
import urllib.request
from pathlib import Path

from paired_cadence import LocalOnly, private


def serial(value):
    host, port = value.split(":")
    if not port.isdecimal() or not 0 < int(port) <= 65535:
        raise ValueError("Expected an authorized IPv4 ADB serial with port")
    return private(host) + ":" + str(int(port))


def digest(value):
    return hashlib.sha256(value.encode("ascii")).hexdigest()


def power(adb, target, player):
    """Gather uptime and identity evidence only from an already authorized ADB device."""
    def shell(command):
        return subprocess.check_output([adb, "-s", target, "shell", command], text=True, timeout=8).strip()

    prop, model = (("ro.product.model", "onn 4K Pro Streaming Device") if player else
                   ("ro.boot.product.hardware.sku", "XR-75X90K"))
    if shell("getprop " + prop) != model:
        raise ValueError("Unexpected Android model")
    boot = shell("cat /proc/sys/kernel/random/boot_id")
    if not re.fullmatch("[0-9a-f-]{36}", boot):
        raise ValueError("Missing boot ID")
    raw = shell('dumpsys power | grep -E "^  m(Wakefulness|LastWakeTime|LastSleepTime)="')
    started = re.search(r"mLastWakeTime=(\d+) \((\d+) ms ago\)", raw)
    slept = re.search(r"mLastSleepTime=(\d+)", raw)
    if not started or not slept or "mWakefulness=Awake" not in raw:
        raise ValueError("Needs two awake endpoints with recorded power history")
    wake, age = map(int, started.groups())
    record = dict(boot=digest(boot), wake=wake, sleep=int(slept[1]), uptime=wake+age)
    if player:
        # Never inspect pictures or inventory unrelated applications. The same boot,
        # capture service and virtual display give stronger evidence than a PID alone.
        owner = shell("dumpsys media_projection | tail -1")
        service = shell('dumpsys activity services info.dustinreed.ambilight/.Capture | grep "ServiceRecord{" | sed -n 1p')
        display = shell('dumpsys display | grep -F \'mBaseDisplayInfo=DisplayInfo{"Ambilight", displayId\' | sed -n 1p')
        match = re.search(r'displayId (\d+),', display)
        if owner.startswith("(info.dustinreed.ambilight,") and ".ambilight/.Capture}" in service and match:
            record["session"] = digest(boot+service+"#"+match[1])
        else:
            record["session"] = None
    return record


def snapshot(adb, tv, player, receiver):
    import websocket
    from benchmark import request

    hosts = [target.split(":")[0] for target in (tv, player)]
    if len(set(hosts+[receiver])) != 3:
        raise ValueError("Expected three distinct devices")
    tv_state = power(adb, tv, False)
    box_state = power(adb, player, True)
    http = urllib.request.build_opener(urllib.request.ProxyHandler({}), LocalOnly())
    sockets, numbers = [], itertools.count(1)

    def read():
        states = []
        for ws in sockets:
            r = request(ws, numbers, "current-state", "ambilight", instance=0, poll="off")
            states.append([r["androidCapture"], r["priority"], r.get("input", {}).get("processed"),
                           r["output"]["sent"], r["output"]["errors"]])
        with http.open("http://" + receiver + "/json/info", timeout=5) as resp:
            info = json.loads(resp.read(65536))
        d = info.get("ddp", {})
        stream = (info.get("lip") == hosts[1] and info["live"] and info.get("lm") == "DDP"
                  and d.get("format") == "RGBW64" and d.get("fallback") is False)
        return dict(tv=states[0], player=states[1], live=stream, rx=d.get("rx"))

    try:
        for host, label in zip(hosts, ("TV", "Player")):
            password = getpass.getpass(label+" HyperHDR password: ")
            ws = websocket.create_connection("ws://"+host+":8090/", timeout=4, suppress_origin=True,
                                             http_no_proxy=[host], redirect_limit=0)
            sockets.append(ws)
            request(ws, numbers, "authorize", "login", password=password)
        first = read()
        time.sleep(3)
        last = read()
    finally:
        for ws in sockets:
            ws.close()
    # Do not associate counters collected across a transition with a single snapshot.
    for target, is_player, before in [(tv, False, tv_state), (player, True, box_state)]:
        end = power(adb, target, is_player)
        if any(end[k] != before[k] for k in before if k != "uptime"):
            raise ValueError("Power or projection changed while sampling")
        before["uptime"] = end["uptime"]
    return dict(tv=tv_state, player=box_state, first=first, last=last)


def delivering(sample):
    a, b = sample["first"], sample["last"]
    for r in (a, b):
        if (not r["live"] or r["tv"][:2] != [14, 255] or r["player"][:2] != [1, 150]
                or any(type(x) is not int for x in [r["rx"], *r["player"][2:], r["tv"][3]])):
            return False
    return (b["rx"] > a["rx"] and b["tv"][3] == a["tv"][3] and b["player"][2] > a["player"][2]
            and b["player"][3] > a["player"][3] and b["player"][4] == a["player"][4])


def compare(before, after):
    if not delivering(before) or not before["player"]["session"]:
        raise ValueError("Baseline needs working player capture and output")
    result = {}
    for role in ("tv", "player"):
        a, b = before[role], after[role]
        if a["boot"] != b["boot"]:
            result[role] = "rebooted or replaced"
        elif b["wake"] >= b["sleep"] > a["uptime"]:
            result[role] = "sleep and wake recorded"
        else:
            result[role] = "no new complete sleep cycle"
    result["same_projection_evidence"] = before["player"]["session"] == after["player"]["session"]
    result["active_paired_output"] = delivering(after)
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tv", required=True, type=serial)
    parser.add_argument("--player", required=True, type=serial)
    parser.add_argument("--wled", required=True, type=private)
    parser.add_argument("--adb", default="adb")
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--save", type=Path)
    mode.add_argument("--compare", type=Path)
    args = parser.parse_args()
    current = snapshot(args.adb, args.tv, args.player, args.wled)
    if args.save:
        if not delivering(current) or not current["player"]["session"]:
            raise ValueError("Wait for a moving picture and live player output")
        with args.save.open("x") as f:
            json.dump(current, f)
        print("Baseline saved. No power or playback command issued.")
    else:
        print(json.dumps(compare(json.loads(args.compare.read_text()), current), indent=2))
