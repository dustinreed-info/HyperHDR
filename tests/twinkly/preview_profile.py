"""Print an offline HyperHDR device entry using a local Twinkly layout export."""
import argparse
import base64
import json
import math
from pathlib import Path


def device(layout, angle=0):
    """Quantize a 2D or 3D RGB tree projection to two bytes per light."""
    coords = layout.get('coordinates', [])
    if (not 1 <= len(coords) <= 4096 or layout.get('synthesized') or
            layout.get('source', '').lower() not in ('2d', '3d') or not -180 <= angle <= 180):
        raise ValueError('Expected a measured tree layout and an angle between -180 and 180')
    theta = math.radians(angle)
    volume = layout['source'].lower() == '3d'
    points = [(c['x']*math.cos(theta)+c['z']*math.sin(theta) if volume else c['x'], c['y'])
              for c in coords]
    if not all(abs(v) < 2000 for p in points for v in p):
        raise ValueError('Invalid position')
    trim = len(points)//100
    data = bytearray(2*len(points))
    for axis in (0, 1):
        values = sorted(p[axis] for p in points)
        lo, hi = values[trim], values[-1-trim]
        if axis and hi-lo < .0001:
            raise ValueError('Tree needs a vertical extent')
        for i, point in enumerate(points):
            pos = .5 if hi-lo < .0001 else max(0., min(1., (point[axis]-lo)/(hi-lo)))
            data[2*i+axis] = int(255*(1-pos if axis else pos)+.5)
    return dict(type='file', output='/dev/null', printTimeStamp=False, twinklyPreviewOnly=True,
                twinklyMap=base64.b64encode(data).decode(), twinklyStyle='Cinematic',
                twinklyBrightness=20, twinklyFps=14)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('layout', type=Path)
    parser.add_argument('--angle', type=int, default=0)
    args = parser.parse_args()
    print(json.dumps(device(json.loads(args.layout.read_text()), args.angle), indent=2))
