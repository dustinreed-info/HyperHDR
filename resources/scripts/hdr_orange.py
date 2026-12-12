#!/usr/bin/env python3
"""Create an optional, display-specific HDR YUV table from a raw HyperHDR LUT."""

import argparse
import json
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


def calibration(report, source, strength):
    """Reject ambiguous anchors and reports taken with a different HDR table."""
    yuv = np.asarray(report.get('yuv'))
    if yuv.shape != (6, 3) or yuv.dtype.kind not in 'iu' or yuv.min() < 0 or yuv.max() > 255:
        raise ValueError("expected six pre-LUT YUV swatches from a live Afterglow report")
    y, u, v = yuv.astype(int).T
    angles = np.arctan2(128-u, v-128)
    if (np.any(np.diff(angles[:3]) < .035) or angles[0] < 0 or angles[2] > 1.3
            or np.any(v[:3] < 155) or y[2] < y[0] + 12):
        raise ValueError("red, vermilion and orange need distinct warm chroma directions")
    lut = np.memmap(source, dtype=np.uint8, mode='r', offset=SECTION_BYTES, shape=(256, 256, 256, 3))
    rgb = lut[v, u, y].copy()
    adjust_orange(rgb, strength)
    names = ('red', 'vermilion', 'orange', 'amber', 'gold', 'yellow')
    try:
        observed = np.asarray([report['patches'][name]['mapped'] for name in names], dtype=float)
    except (KeyError, TypeError) as error:
        raise ValueError("incomplete Afterglow report") from error
    if observed.shape != (6, 3) or not np.isfinite(observed).all() or np.max(np.abs(observed-rgb)) > 12:
        raise ValueError("mapped chart does not match the requested source LUT and strength")
    if (np.min(rgb[:3, 0]) < 150 or np.max(rgb[:3, 2]) > 20 or np.max(rgb[:2, 1]) > 16
            or rgb[2, 1] < .34 * rgb[2, 0]):
        raise ValueError("expected clipped vermilion and a distinct orange patch")
    return angles[:3], int(min(y[:2])), int(max(y[:3]))


def recover_vermilion(pixels, first_v, profile):
    """Set a green floor from pre-clip chroma only between the measured red and orange."""
    (red, vermilion, orange), low, high = profile
    block = pixels.reshape(-1, 256, 256, 3)
    v = np.arange(first_v, first_v + len(block), dtype=np.float32)[:, None] - 128
    u = np.arange(256, dtype=np.float32)[None, :] - 128
    angle = np.arctan2(-u, v)
    # Preserve the red anchor and taper before orange. Restrict the floor
    # to comparably saturated, bright patches near the measured luma range.
    hue = smoothstep((angle-red)/(vermilion-red)) * smoothstep((orange-angle)/(.5*(orange-vermilion)))
    if not np.any(hue):
        return
    y = np.arange(256, dtype=np.float32)
    luma = smoothstep((y-low+32)/32) * smoothstep((high+32-y)/32)
    r, g, b = np.moveaxis(block.astype(np.float32), -1, 0)
    gate = smoothstep((r-80)/70) * smoothstep((.13*r-b)/np.maximum(.1*r, 1))
    floor = (64/255) * r * hue[:, :, None] * luma * gate
    block[..., 1] = np.rint(np.maximum(g, floor)).astype(np.uint8)


def build(source, destination, strength, report=None):
    if source.stat().st_size != 3 * SECTION_BYTES:
        raise ValueError("expected an uncompressed three-section HyperHDR .3d LUT")
    if not 0 <= strength <= .26:
        raise ValueError("strength must be between 0 and 0.26")
    profile = calibration(report, source, strength) if report is not None else None
    with source.open('rb') as src, destination.open('xb') as dst:
        try:
            # Match LutLoader.cpp. Copy the HDR RGB and plain YUV tables intact.
            for section in range(2):
                for index in range(16):
                    block = bytearray(src.read(SECTION_BYTES // 16))
                    if len(block) != SECTION_BYTES // 16:
                        raise ValueError("truncated table")
                    if section == 1:
                        pixels = np.frombuffer(block, dtype=np.uint8).reshape(-1, 3)
                        adjust_orange(pixels, strength)
                        if profile is not None:
                            recover_vermilion(pixels, 16 * index, profile)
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
    parser.add_argument("--strength", required=True, type=float, help="orange lift from 0 to 0.26")
    parser.add_argument("--afterglow", type=Path, help="optional live HDR warm chart report for clipped vermilion")
    args = parser.parse_args()
    try:
        report = json.loads(args.afterglow.read_text()) if args.afterglow else None
        if args.afterglow and not isinstance(report, dict):
            raise ValueError("expected an Afterglow JSON object")
        build(args.source, args.destination, args.strength, report)
    except (OSError, ValueError) as error:
        parser.error(str(error))
