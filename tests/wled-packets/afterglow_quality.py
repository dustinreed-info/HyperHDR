#!/usr/bin/env python3
"""Compare identical encoded Afterglow scenes at four capture sizes without installing a LUT."""

import argparse
import json
from pathlib import Path

import av
import cv2
import numpy as np

WIDTHS = (384, 512, 640, 768)
SECONDS = (10, 19, 29, 39, 49, 59, 86, 109, 123, 128, *range(136, 148), 152, 160, 166, 174, 182, 188, 194, 205)


def read_frames(path):
    with av.open(str(path)) as video:
        stream = video.streams.video[0]
        if (stream.width, stream.height) != (3840, 2160) or stream.average_rate != 60:
            raise ValueError('Expected the 4K60 Afterglow reference')
        stream.thread_type = 'AUTO'
        for sec in SECONDS:
            video.seek(int(sec / stream.time_base), stream=stream)
            frame = next(frame for frame in video.decode(stream) if frame.time >= sec - .001)
            if abs(frame.time - sec) > .01:
                raise ValueError(f'No matching reference frame at {sec}s')
            # Compare Y code values on the same 8-bit scale, retaining PQ in
            # HDR10. This measures spatial fidelity, not perceived brightness.
            plane = frame.planes[0]
            dtype = {'yuv420p': np.uint8, 'yuv420p10le': np.dtype('<u2')}[frame.format.name]
            y = np.ndarray((2160, 3840), dtype=dtype, buffer=plane,
                           strides=(plane.line_size, np.dtype(dtype).itemsize))
            if y.dtype == np.uint16:
                y = np.minimum((y+2)//4, 255).astype(np.uint8)
            yield sec, y, frame.to_ndarray(format='rgb24')


def boxes(rgb):
    # 32 equal zones per long edge, 18 per short edge, depth 1/8 of the image.
    h, w = rgb.shape[:2]
    def means(a, n):
        return np.array([p.mean(axis=(0, 1)) for p in np.array_split(a, n, axis=1)])
    return np.concatenate([means(a, 32) for a in (rgb[:h//8], rgb[-(h//8):])] +
                          [means(a.transpose(1, 0, 2), 18) for a in (rgb[:, :w//8], rgb[:, -(w//8):])])


def evaluate(path):
    results = {w: dict(preview=[], zones=[], peaks=[], motion=[], nearBlack=[]) for w in WIDTHS}
    for sec, y, rgb in read_frames(path):
        full = boxes(rgb)
        # Common display grid for all candidates. Grayscale JPEG isolates
        # spatial loss from chroma conversion and the display-specific LUT.
        reference = cv2.resize(y, (1280, 720), interpolation=cv2.INTER_AREA)
        for w, stats in results.items():
            size = (w, w*9//16)
            low = cv2.resize(y, size, interpolation=cv2.INTER_AREA)
            ok, coded = cv2.imencode('.jpg', low, [cv2.IMWRITE_JPEG_QUALITY, 75])
            if not ok:
                raise RuntimeError('JPEG encode failed')
            jpeg = cv2.imdecode(coded, cv2.IMREAD_GRAYSCALE)
            shown = cv2.resize(jpeg, (1280, 720), interpolation=cv2.INTER_LINEAR)
            stats['preview'].append(float(cv2.absdiff(reference, shown).mean()))
            sampled = boxes(cv2.resize(rgb, size, interpolation=cv2.INTER_AREA))
            stats['zones'].append(float(np.abs(sampled-full).mean()))
            if 136 <= sec < 148:
                stats['motion'].append(int(sampled.max(axis=1).argmax() == full.max(axis=1).argmax()))
                stats['peaks'].append(float(abs(int(y.max())-int(low.max()))))
            if sec in (109, 123, 128):
                stats['nearBlack'].append(float(np.abs(sampled-full).mean()))
    return {w: {k: round(float(np.mean(v)), 4) for k, v in data.items()} for w, data in results.items()}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory', type=Path)
    args = parser.parse_args()
    print(json.dumps({mode: evaluate(args.directory / f'Afterglow-4K60-{mode}.mp4')
                      for mode in ('SDR', 'HDR10')}, indent=2))
