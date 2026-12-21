"""Summarize Android TV input stream types from adb shell dumpsys tv_input on stdin.

This inspects only the TV Input Framework. It cannot establish MediaProjection
visibility, app permissions, video protection status or vendor API support.
See android/RESULTS.md for the Android 12 references and device observations.
"""
import re
import sys


def hdmi_streams(lines):
    # Sony reports more than one hardware connection per physical HDMI port.
    for line in lines:
        device = re.match(r"\s*(\d+):\s+Connection\{.*?\bhdmi_port=(\d+)\b", line)
        if not device:
            continue
        configs = re.search(r"\bmConfigs:\s*\[([^\]]*)\]", line)
        types = None
        if configs:
            values = re.findall(r"\bmType=(\d+)\b", configs[1])
            if not configs[1].strip() or (values and len(values) == configs[1].count("TvStreamConfig")):
                types = tuple(int(n) for n in values)
        yield int(device[2]), int(device[1]), types


def describe(types):
    if types is None:
        return "unrecognized configuration"
    if not types:
        return "no stream configurations listed"
    labels = {1: "independent video", 2: "buffer producer"}
    return ", ".join(labels.get(n, "unknown type " + str(n)) for n in types)


if __name__ == "__main__":
    rows = sorted(hdmi_streams(sys.stdin), key=lambda r: r[:2])
    if not rows:
        sys.exit("No recognized HDMI connection rows. Stream types unknown.")
    for port, ident, kinds in rows:
        print(f"HDMI {port}  device {ident:2}  {describe(kinds)}")
