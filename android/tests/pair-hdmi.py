"""Pair two opted-in development installations through authorized ADB. Never read passwords or Sony keys."""
import argparse
import base64
from ipaddress import IPv4Address, IPv4Network
import re
import subprocess
import time

APP = "info.dustinreed.ambilight"


def require(condition, message):
    if not condition:
        raise ValueError(message)


def address(value):
    ip = IPv4Address(value)
    require(any(ip in IPv4Network(net) for net in ("10.0.0.0/8", "172.16.0.0/12", "192.168.0.0/16")),
            "Use a private IPv4 address")
    return str(ip)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--adb", default="adb")
    parser.add_argument("--emulator", help="Use only the disposable simulator and player packages")
    parser.add_argument("--sony", nargs=2, metavar=("SERIAL", "IP"))
    parser.add_argument("--player", nargs=2, metavar=("SERIAL", "IP"))
    parser.add_argument("--background", action="store_true",
                        help="On two idle debug controllers, prepare and check the link without opening either UI")
    args = parser.parse_args()

    def adb(serial, *cmd):
        return subprocess.check_output([args.adb, "-s", serial, "shell", *cmd], timeout=15).decode().strip()

    if args.emulator:
        require(not args.sony and not args.player and re.fullmatch(r"emulator-\d+", args.emulator),
                "Specify one isolated emulator")
        require(adb(args.emulator, "getprop ro.kernel.qemu") == "1", "Emulator required")
        endpoints = [(args.emulator, APP + "." + suffix, "127.0.0.1") for suffix in ("simulator", "playerfixture")]
    else:
        require(args.sony and args.player, "Provide --sony SERIAL IP and --player SERIAL IP")
        endpoints = [(serial, APP, address(ip)) for serial, ip in (args.sony, args.player)]
        require(endpoints[0][0] != endpoints[1][0] and endpoints[0][2] != endpoints[1][2],
                "Choose two different devices")
        require(adb(args.sony[0], "getprop ro.product.manufacturer").lower() == "sony", "Select the Sony first")
        require(adb(args.player[0], "getprop ro.product.manufacturer").lower() != "sony", "Select a separate player")
        for serial, _, ip in endpoints:
            addresses = re.findall(r'inet (\d+\.\d+\.\d+\.\d+)/', adb(serial, "ip -4 addr show"))
            require(ip in addresses, "Address does not match device")

    def idle(serial):
        # A service error or unfamiliar response is not evidence that sharing is off.
        report = adb(serial, "dumpsys media_projection")
        require(report and report.splitlines()[-1].strip() == "null", "Stop Android sharing before pairing")

    def request_setup(index, action, answers):
        serial, package, _ = endpoints[index]
        idle(serial)
        prefix = "run-as " + package
        request = f"umask 077 && rm -f no_backup/route.answer && set -C && : > no_backup/route.{action}"
        adb(serial, f"{prefix} sh -c '{request}'")
        deadline = time.monotonic() + 24
        try:
            while time.monotonic() < deadline:
                result = adb(serial, f"{prefix} sh -c 'if test -f no_backup/route.answer; then cat no_backup/route.answer; fi'")
                if result:
                    require(result in answers, "Automatic setup rejected. Check sharing and controller setup.")
                    return result
                time.sleep(.3)
            raise RuntimeError("Setup timed out. Check both dashboards and the link before starting sharing.")
        finally:
            adb(serial, f"{prefix} rm -f no_backup/route.{action} no_backup/route.answer")

    for index, (serial, package, _) in enumerate(endpoints):
        idle(serial)
        prefix = "run-as " + package
        already = adb(serial, prefix + " sh -c 'if test -e no_backup/route.peer; then echo paired; fi'")
        require(not already, "Existing link found. Review both dashboards before pairing again.")
        if index == 0:
            adb(serial, prefix + " test -f no_backup/hdmi2.gcm")
        if args.background:
            version = re.search(r"versionCode=(\d+)", adb(serial, "dumpsys package " + package))
            require(version and int(version[1]) >= 12011, "Background setup requires dev11 or later")
            require(adb(serial, "pidof " + package + ":runtime").isdigit(), "Start the idle controller first")

    public = []
    for index, (serial, package, _) in enumerate(endpoints):
        if args.background:
            request_setup(index, "prepare", {"ready"})
        der = base64.b64decode("".join(adb(serial, "run-as " + package + " base64 no_backup/route.der").split()), validate=True)
        require(128 < len(der) <= 4096 and der.startswith(b'0'), "Prepare public certificates on both devices")
        public.append(der)
    require(public[0] != public[1], "Identities must differ")
    installed = []
    try:
        for index in (1, 0):
            serial, package, _ = endpoints[index]
            idle(serial)
            ip = endpoints[1-index][2]
            cert = base64.b64encode(public[1-index]).decode("ascii")
            # All shell data is constrained to literal package names, canonical IPv4 and Base64.
            write = f"umask 077 && set -C && printf \"%s\\n%s\\n\" {ip} {cert} > no_backup/route.peer"
            adb(serial, f"run-as {package} sh -c '{write}'")
            installed.append((serial, package))
            require(adb(serial, f"run-as {package} cat no_backup/route.peer").splitlines() == [ip, cert],
                    "Peer verification failed")
    except Exception:
        for serial, package in installed:
            adb(serial, f"run-as {package} rm no_backup/route.peer")
        raise
    if args.background:
        # Leave an installed pair in place if verification fails. Removing the restriction
        # from only one endpoint could let it drive the same controller independently.
        request_setup(0, "apply", {"listening"})
        state = request_setup(1, "apply", {"selected", "other"})
        for serial, _, _ in endpoints:
            idle(serial)
        print("Both certificates verified. Sony reported " +
              ("HDMI 2." if state == "selected" else "another input.") + " Sharing remains off.")
        return
    for serial, package, _ in endpoints:
        adb(serial, f"am start -W -n {package}/{APP}.Dashboard")
    print("Public certificates installed. Verify the route on both dashboards before starting player sharing.")


if __name__ == "__main__":
    main()
