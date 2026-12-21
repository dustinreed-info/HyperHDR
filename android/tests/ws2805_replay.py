"""Replay a 146-address RGBW64 stream through the local WLED fork without device access."""
import argparse
from pathlib import Path
import subprocess
import tempfile

from wled_shutdown import pixel_headers, routine


def section(source, first, after):
    """Keep firmware excerpts verbatim. A changed source boundary fails extraction."""
    start = source.index(first)
    return source[start:source.index(after, start)]


def headers(root, target):
    """Extract the encoder, one-packet decoder and ESP32 high-priority RMT path."""
    wled = root / "wled00"
    pixel_headers(wled, target)
    bus = wled / "src/WLEDpixelBus"
    h = (bus / "WLEDpixelBus.h").read_text()
    cpp = (bus / "WLEDpixelBus.cpp").read_text()
    timing = (bus / "WLEDpixelBus_Timings.h").read_text()
    rmt = (bus / "RmtHiDriver.cpp").read_text()
    config = (bus / "WLEDpixelBus_RMT.cpp").read_text()
    wrapper = (wled / "bus_wrapper.h").read_text()
    ddp = (wled / "e131.cpp").read_text()
    sender = (Path(__file__).resolve().parents[2] / "sources/led-drivers/net/DriverNetWled.cpp").read_text()
    definitions = [line for line in (wled / "const.h").read_text().splitlines()
                   if line.startswith(("#define TYPE_", "#define COL_ORDER_MAX "))]
    mapping = ["namespace WLEDpixelBus {",
               section(timing, "struct LedTiming {", "// Scale LED timings"),
               routine(cpp, "LedTiming getLedTiming("),
               section(h, "static constexpr uint8_t NCHF_16BIT", "// Chip-specific prefix"),
               section(h, "enum WSwap", "// PixelBus base class"),
               routine(cpp, "ColorEncoder::ColorEncoder("), "}",
               section(wrapper, "enum LegacyField", "inline bool legacyHasFixedChannelMap")]
    encoding = [routine(sender, "int DriverNetWled::writeDdpRgbw64("),
                section(rmt, "struct NeoEsp32RmtHIChannelState", "// Global variables"),
                "static NeoEsp32RmtHIChannelState* driverState[8]{};",
                routine(rmt, "static void IRAM_ATTR RmtFillBuffer("),
                routine(rmt, "static void IRAM_ATTR RmtStartWrite("),
                routine(rmt, 'extern "C" void IRAM_ATTR NeoEsp32RmtMethodISR(')]
    (target / "mapping.inc").write_text("\n".join(definitions + mapping))
    (target / "encoding.inc").write_text("\n".join(encoding))
    (target / "decode.inc").write_text(section(ddp, "auto apply = [&](uint32_t channelOffset", "const bool updated ="))
    (target / "begin.inc").write_text(section(config, "uint8_t blocksToUse = 1;", "  esp_err_t err;"))


def run(root, traces, room=False):
    """Compile in a temporary directory using only trusted local checkouts."""
    with tempfile.TemporaryDirectory() as folder:
        target = Path(folder)
        headers(root.resolve(), target)
        binary = target / "wire"
        subprocess.run(["g++", "-std=c++20", "-O1", "-g", "-no-pie", "-Wall", "-Wextra", "-Wno-unused-parameter",
                        "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                        "-I", folder, str(Path(__file__).with_suffix(".cpp")), "-o", str(binary)], check=True)
        files = [str(traces / (mode + ".bin")) for mode in ("SDR", "HDR10")] if traces else []
        subprocess.run([str(binary), *files, *(["--room"] if room else [])], check=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("wled", type=Path, help="Trusted local WLED fork, tested at cde42e08")
    parser.add_argument("--afterglow", type=Path, help="Trace directory created by ws2805_afterglow.sh")
    parser.add_argument("--room", action="store_true", help="Use the dev26 Enhanced comparison and current room brightness and CCT")
    args = parser.parse_args()
    if args.room and not args.afterglow:
        parser.error("--room requires --afterglow")
    run(args.wled, args.afterglow, args.room)
