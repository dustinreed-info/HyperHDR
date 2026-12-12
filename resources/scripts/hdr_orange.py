#!/usr/bin/env python3
"""Create an optional, display-specific HDR YUV table from a raw HyperHDR LUT."""

import argparse
from pathlib import Path
import shutil

import numpy as np

SECTION_BYTES = 256 ** 3 * 3


def smoothstep(values):
    t = np.clip(values, 0, 1)
    return t * t * (3 - 2 * t)


def adjust_orange(pixels, strength):
    """Lift green only in saturated red-orange hues, preserving the channel order."""
    if not 0 <= strength <= .26:
        raise ValueError("strength must be between 0 and 0.26")
    r, g, b = np.moveaxis(pixels.astype(np.float32), -1, 0)
    chroma = np.maximum(r - b, 1)
    hue = (g - b) / chroma
    saturation = chroma / np.maximum(r, 1)
    # These are visual tuning points, not a standard color transform. The
    # saturation gate keeps neutrals and low-chroma skin colors out of the lift.
    mask = smoothstep((saturation - .70) / .24)
    lift = mask * smoothstep((hue - .06) / .18) * smoothstep((.68 - hue) / .44)
    pixels[..., 1] = np.rint(g + strength * chroma * lift).astype(np.uint8)


def build(source, destination, strength):
    if source.stat().st_size != 3 * SECTION_BYTES:
        raise ValueError("expected an uncompressed three-section HyperHDR .3d LUT")
    if not 0 <= strength <= .26:
        raise ValueError("strength must be between 0 and 0.26")
    with source.open('rb') as src, destination.open('xb') as dst:
        try:
            # Match LutLoader.cpp. Copy the HDR RGB and plain YUV tables intact.
            for section in range(2):
                for _ in range(16):
                    block = bytearray(src.read(SECTION_BYTES // 16))
                    if len(block) != SECTION_BYTES // 16:
                        raise ValueError("truncated table")
                    if section == 1:
                        adjust_orange(np.frombuffer(block, dtype=np.uint8).reshape(-1, 3), strength)
                    dst.write(block)
            shutil.copyfileobj(src, dst)
            if dst.tell() != 3 * SECTION_BYTES:
                raise ValueError("input size changed while reading")
        except BaseException:
            destination.unlink()
            raise


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="uncompressed original .3d file")
    parser.add_argument("destination", type=Path, help="new uncompressed .3d file")
    parser.add_argument("--strength", required=True, type=float, help="0 to 0.26, zero is unchanged")
    args = parser.parse_args()
    build(args.source, args.destination, args.strength)
