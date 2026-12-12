#!/usr/bin/env python3
"""Extract matched edge traces from Afterglow. These are code values, without TV tone mapping."""

import argparse
from pathlib import Path

import av
import cv2
import numpy as np

# Hold colors, white ramp, near black, fade, orbit, crossing paths, sunset.
STARTS = (19, 29, 39, 49, 59, 96, 109, 123, 128, 137, 143, 152, 182)


def edges(rgb):
    # 53 + 30 + 52 + 30 equal-area edge strips. Offset starts at top left.
    def stripe(a, n):
        return cv2.resize(np.ascontiguousarray(a), (n, 1), interpolation=cv2.INTER_AREA)[0]
    return np.concatenate((stripe(rgb[:45], 53), stripe(rgb[:, -80:].transpose(1, 0, 2), 30),
                           stripe(rgb[-45:, ::-1], 52), stripe(rgb[::-1, :80].transpose(1, 0, 2), 30)))


def trace(source, dest, frames=False):
    with av.open(str(source)) as movie, dest.open('wb') as fp:
        stream = movie.streams.video[0]
        if (stream.width, stream.height, stream.average_rate) != (3840, 2160, 60):
            raise ValueError('Expected the Afterglow 4K60 reference')
        stream.thread_type = 'AUTO'
        stream.thread_count = 5
        for start in STARTS:
            movie.seek(int(start / stream.time_base), stream=stream)
            count = 0
            for frame in movie.decode(stream):
                if frame.time < start - .001:
                    continue
                if abs(frame.time - start - count / 60) > .002:
                    raise ValueError('Reference timing mismatch')
                rgb = cv2.resize(frame.to_ndarray(format='rgb24'), (640, 360), interpolation=cv2.INTER_AREA)
                values = rgb if frames else edges(rgb).astype(np.float32) / 255
                values.tofile(fp)
                count += 1
                if count == 30:
                    break
            if count != 30:
                raise ValueError('Missing reference frames')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory', type=Path)
    parser.add_argument('out', type=Path)
    parser.add_argument('--frames', action='store_true', help='Write raw RGB24 frames for the area assignment test')
    args = parser.parse_args()
    args.out.mkdir(exist_ok=True, parents=True)
    for mode in ('SDR', 'HDR10'):
        trace(args.directory / f'Afterglow-4K60-{mode}.mp4', args.out / (mode + ('.rgb' if args.frames else '.rgbf')), args.frames)
        print(mode, len(STARTS)*30, 'frames')
