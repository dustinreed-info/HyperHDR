"""Compile the HyperHDR request and the WLED fork's brightness path in a host-only harness."""
import argparse
import json
import re
from pathlib import Path
import subprocess
import tempfile


def routine(source, signature):
    """Select a top-level definition from a trusted source checkout."""
    start = source.index(signature)
    return source[start:source.index("\n}", start) + 2]


def pixel_headers(base, path):
    """Expose the same fork-specific RGBW math to shutdown and wire-format replays."""
    digital = (base / "bus_manager.cpp").read_text()
    colors = (base / "colors.h").read_text()
    color_defs = [line for line in (base / "const.h").read_text().splitlines() if line.startswith((
        "#define RGBW_MODE_", "#define AW_GLOBAL_DISABLED ", "#define TYPE_WS2812_WWA ",
        "#define TYPE_WS2805 ", "#define TYPE_SK6812_RGBW ",
        "#define TYPE_TM1814 ", "#define TYPE_TM1815 ", "#define TYPE_APA102 "))]
    color_defs.append(colors[colors.index("#define RGBW32"):colors.index("struct CRGBW;")])
    power = [routine(digital, "void " + name + "(") for name in (
        "Bus::calculateCCTQ8", "Bus::autoWhiteCalcQ8", "BusDigital::encodePixelQ8", "BusDigital::estimateCurrent")]
    (path / "colors.inc").write_text("\n".join(color_defs))
    (path / "power.inc").write_text("\n".join(power))


def run(wled):
    """Generate includes in a temporary directory. Both source worktrees remain read-only."""
    here = Path(__file__).resolve().parent
    driver = (here.parents[1] / "sources/led-drivers/net/DriverNetWled.cpp").read_text()
    base = wled.resolve() / "wled00"
    led = (base / "led.cpp").read_text()
    fx = (base / "FX.h").read_text()
    util = (base / "util.cpp").read_text()
    snippets = [routine(driver, "QString DriverNetWled::getOnOffRequest(")]
    for name in ("toggleOnOff", "applyBri", "applyFinalBri", "handleBriChange", "stateUpdated", "handleTransitions"):
        snippets.append(routine(led, "void " + name + "("))
    udp = (base / "udp.cpp").read_text()
    # Reuse the controller's actual realtime lock, fade and timeout logic. Exclude
    # socket reads, ESP-specific locks and the rest of the notification loop.
    start = udp.index("#define MAX_REALTIME_FADE_OFF_MS")
    end = udp.index("void exitRealtime(", start)
    tick = udp.index("  if (realtimeFadeDir == RealtimeFadeDir::In && realtimeMode)")
    stop = udp.index("#ifdef ARDUINO_ARCH_ESP32", tick)
    snippets += [routine(util, "bool getVal("), routine(util, "bool getBoolVal("),
                 udp[start:end], routine(udp, "void exitRealtime("),
                 "void tickRealtime() {\n" + udp[tick:stop] + "\n}",
                 routine((base / "json.cpp").read_text(), "bool deserializeState(")]
    macros = [line for line in fx.splitlines() if line.startswith(("#define TRANSITION_POWER_",
                                                                  "#define TRANSITION_FADE "))]
    inline = [line for line in fx.splitlines() if "inline " in line and any(name + "(" in line for name in
              ("getTransition", "setTransition", "isPoweringOn", "isPoweringOff", "isPowerTrigger",
               "setPowerFlag", "clearPowerFlag", "getBrightness16"))]
    qt = "Qt6Core" if not subprocess.call(["pkg-config", "--exists", "Qt6Core"]) else "Qt5Core"
    flags = subprocess.check_output(["pkg-config", "--cflags", "--libs", qt], text=True).split()
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp)
        (path / "functions.inc").write_text("\n".join(snippets))
        (path / "flags.inc").write_text("\n".join(macros))
        (path / "strip.inc").write_text("\n".join(inline))
        pixel_headers(base, path)
        binary = path / "shutdown"
        subprocess.run(["g++", "-std=c++20", "-fPIC", "-DQT_NO_KEYWORDS", "-fsanitize=undefined",
                        "-fno-sanitize-recover=all", "-I", str(base), "-I", tmp, str(here / "wled_shutdown.cpp"),
                        str(here / "wled_shutdown_power.cpp"), "-o", str(binary), *flags], check=True)
        subprocess.run([str(binary)], check=True)


def verify_receiver(log):
    """Require balanced power requests across standby, wake and a live output replacement."""
    trace = log.read_text().splitlines()
    calls = [json.loads(line[4:]) for line in trace if line.startswith("PUT ")]
    start = {"on": True}
    stop = {"bri": 230, "bs": 0, "live": False, "nl": {"on": False}, "on": False,
            "ps": -1, "transition": 7, "tt": 0}
    if len(calls) < 4 or calls != [start, stop] * (len(calls) // 2):
        raise ValueError("Expected every loopback start to have a matching immediate restore")
    if not any(re.match(r"^[1-9][0-9]* valid RGBW64, 0 malformed, 0 sequence gaps,", line) for line in trace):
        raise ValueError("Missing successful DDP trace")
    print(len(calls) // 2, "loopback starts and matching off restores")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("wled", type=Path, help="Trusted checkout of the WLED fork, tested at cde42e08")
    parser.add_argument("--receiver-log", type=Path, help="Output from receiver --restore on the emulator")
    args = parser.parse_args()
    if args.receiver_log:
        verify_receiver(args.receiver_log)
    run(args.wled)
