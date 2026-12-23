#!/usr/bin/env python3
"""Build a 3-table LG C1 hue-preserving HDR LUT for HyperHDR (.3d and single-frame .3d.zst).

Table 0 (HDR RGB): copied bit-for-bit from the source lut_lin_tables.3d
Table 1 (HDR YUV): limited-range BT.709 matrix normalized to measured SDR white (Y=146),
                   exact measured 1D grayscale ramp (0..1, slope 1.0 above 1.0),
                   surgical high-saturation min-channel leak trim, and a C1 hue-preserving
                   highlight shoulder above knee=0.78
Table 2 (SDR YUV): copied bit-for-bit from the source lut_lin_tables.3d
"""
import argparse
import os
import re
import subprocess
import sys
import time
import numpy as np

EXPECTED_BYTES = 3 * 256 * 256 * 256 * 3


def load_calibration_yuv(cal_path):
    with open(cal_path, "r", encoding="utf-8") as f:
        txt = f.read()
    parts = txt.split("capturedData = {", 1)
    if len(parts) != 2:
        raise ValueError("calibration file does not contain 'capturedData = {'")
    rows = re.findall(r"\{\s*([0-9,\s]+)\}", parts[1])
    if len(rows) != 17 ** 3:
        raise ValueError(f"expected {17 ** 3} calibration patches, found {len(rows)}")
    yuv_cal = np.zeros((17, 17, 17, 3), dtype=np.float64)
    for idx, row in enumerate(rows):
        nums = [int(x.strip()) for x in row.split(",") if x.strip()]
        yuv_cal[idx // 289, (idx // 17) % 17, idx % 17] = (nums[1], nums[2], nums[3])
    return yuv_cal


def build_table1(yuv_cal, white_y=146.0, knee=0.78, shoulder_p=1.30, shoulder_gain=1.015, cyan_fix=0.60):
    grid = [round(i * 255 / 16) for i in range(17)]
    y_span = float(white_y - 16.0)
    gray_x = np.array([(yuv_cal[i, i, i, 0] - 16.0) / y_span for i in range(17)], dtype=np.float32)
    gray_y = np.array([grid[i] / 255.0 for i in range(17)], dtype=np.float32)

    knee_f = np.float32(knee)
    head_f = np.float32(1.0 - knee)
    shoulder_p_f = np.float32(shoulder_p)
    shoulder_gain_f = np.float32(shoulder_gain)
    cyan_fix_f = np.float32(cyan_fix)
    c_div = np.float32(224.0 * (y_span / 219.0))

    u_vals = (np.arange(256, dtype=np.float32) - 128.0) / c_div
    y_vals = (np.arange(256, dtype=np.float32) - 16.0) / np.float32(y_span)
    cb_grid = u_vals[:, None]
    y_grid = y_vals[None, :]

    lut_1d_n = 4096
    x_1d = np.linspace(0.0, 1.0, lut_1d_n, dtype=np.float32)
    y_1d = np.interp(x_1d, gray_x, gray_y).astype(np.float32)

    t1_new = np.empty((256, 256, 256, 3), dtype=np.uint8)
    for v_idx in range(256):
        cr = np.float32((v_idx - 128.0) / c_div)
        r = np.maximum(y_grid + np.float32(1.5748) * cr, np.float32(0.0))
        g = np.maximum(y_grid - np.float32(0.187324) * cb_grid - np.float32(0.468124) * cr, np.float32(0.0))
        b = np.maximum(y_grid + np.float32(1.8556) * cb_grid, np.float32(0.0))

        r = np.broadcast_to(r, (256, 256))
        b = np.broadcast_to(b, (256, 256))
        rgb = np.stack([r, g, b], axis=-1)

        idx_f = np.clip(rgb, np.float32(0.0), np.float32(1.0)) * np.float32(lut_1d_n - 1)
        idx_i = idx_f.astype(np.int32)
        idx_n = np.minimum(idx_i + 1, lut_1d_n - 1)
        frac = idx_f - idx_i
        mapped_lo = y_1d[idx_i] * (np.float32(1.0) - frac) + y_1d[idx_n] * frac
        out = np.where(rgb <= np.float32(1.0), mapped_lo, np.float32(1.0) + (rgb - np.float32(1.0)))

        mx = np.max(out, axis=-1, keepdims=True)
        mn = np.min(out, axis=-1, keepdims=True)
        sat = np.where(mx > np.float32(1e-4), (mx - mn) / np.maximum(mx, np.float32(1e-4)), np.float32(0.0))
        w = np.clip((sat - np.float32(0.65)) / np.float32(0.25), np.float32(0.0), np.float32(1.0))
        w = w * w * (np.float32(3.0) - np.float32(2.0) * w)
        span = np.maximum(mx - mn, np.float32(1e-4))
        ch_w = np.clip(np.float32(1.0) - (out - mn) / (np.float32(0.15) * span), np.float32(0.0), np.float32(1.0))
        out = np.maximum(out - w * cyan_fix_f * ch_w * mn, np.float32(0.0))

        m = np.max(out, axis=-1, keepdims=True)
        d = np.maximum(m - knee_f, np.float32(0.0))
        u = d / head_f
        sh = knee_f + head_f * shoulder_gain_f * (
            np.float32(1.0) - np.power(np.float32(1.0) + u / shoulder_p_f, -shoulder_p_f)
        )
        sh = np.minimum(sh, np.float32(1.0))
        scale = np.where(m > knee_f, sh / np.maximum(m, np.float32(1e-6)), np.float32(1.0))
        res = np.clip(out * scale, np.float32(0.0), np.float32(1.0))
        t1_new[v_idx] = np.rint(res * np.float32(255.0)).astype(np.uint8)
    return t1_new


def main(argv=None):
    parser = argparse.ArgumentParser(description="Build a 3-table LG C1 hue-preserving HDR LUT for HyperHDR.")
    parser.add_argument("--src-lut", required=True, help="Path to existing 150,994,944-byte lut_lin_tables.3d")
    parser.add_argument("--calibration", required=True, help="Path to 17x17x17 calibration_captured_yuv.txt")
    parser.add_argument("--out", required=True, help="Output raw .3d path (e.g. lut_c1_hue_safe.3d)")
    parser.add_argument("--white-y", type=float, default=None, help="Override SDR desktop white Y (default: calibration [16,16,16])")
    parser.add_argument("--knee", type=float, default=0.78, help="Hue-preserving shoulder knee (default: 0.78)")
    parser.add_argument("--shoulder-p", type=float, default=1.30, help="Shoulder curvature exponent (default: 1.30)")
    parser.add_argument("--shoulder-gain", type=float, default=1.015, help="Shoulder gain near peak HDR (default: 1.015)")
    parser.add_argument("--cyan-fix", type=float, default=0.60, help="High-saturation min-channel trim strength (default: 0.60)")
    parser.add_argument("--no-zstd", action="store_true", help="Skip creating single-frame .3d.zst")
    args = parser.parse_args(argv)

    if os.path.getsize(args.src_lut) != EXPECTED_BYTES:
        raise ValueError(f"Expected {EXPECTED_BYTES} bytes in {args.src_lut}, got {os.path.getsize(args.src_lut)}")

    yuv_cal = load_calibration_yuv(args.calibration)
    white_y = float(yuv_cal[16, 16, 16, 0]) if args.white_y is None else float(args.white_y)

    src_mm = np.memmap(args.src_lut, dtype=np.uint8, mode="r")
    t0 = time.time()
    t1_new = build_table1(
        yuv_cal,
        white_y=white_y,
        knee=args.knee,
        shoulder_p=args.shoulder_p,
        shoulder_gain=args.shoulder_gain,
        cyan_fix=args.cyan_fix,
    )
    print(f"Generated Table 1 (white_y={white_y:.1f}) in {time.time() - t0:.2f}s")

    out_dir = os.path.dirname(os.path.abspath(args.out))
    os.makedirs(out_dir, exist_ok=True)
    with open(args.out, "wb") as f:
        f.write(src_mm[: 1 * 256 ** 3 * 3].tobytes())
        f.write(t1_new.tobytes())
        f.write(src_mm[2 * 256 ** 3 * 3 :].tobytes())
    if os.path.getsize(args.out) != EXPECTED_BYTES:
        raise RuntimeError("Output LUT size mismatch")
    print(f"Wrote {args.out} ({EXPECTED_BYTES} bytes)")

    if not args.no_zstd:
        out_zst = args.out + ".zst"
        subprocess.run(["zstd", "-f", "-6", "--single-thread", args.out, "-o", out_zst], check=True)
        subprocess.run(["zstd", "-t", out_zst], check=True)
        print(f"Compressed single-frame ZSTD: {out_zst} ({os.path.getsize(out_zst)} bytes)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
