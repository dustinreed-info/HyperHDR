"""Generate a replacement HyperHDR LED array offline, keeping all other edges and lamps intact."""
import argparse
import json
import math
from pathlib import Path


def remap(leds, start, groups, width_mm, pitch_mm, offset_mm=0):
    """Positive offset moves the strip center right. Addresses run left to right in front view."""
    if not isinstance(leds, list) or min(start, groups - 1) < 0 or start + groups > len(leds):
        raise ValueError("Check the first address and number of groups")
    if not all(math.isfinite(v) for v in (width_mm, pitch_mm, offset_mm)) or min(width_mm, pitch_mm) <= 0:
        raise ValueError("Expected positive screen width and group pitch in mm")
    # Intersect each physical group with the screen. A group entirely outside the
    # screen repeats the nearest *visible* zone so it never gets an empty sample.
    left = (width_mm - groups * pitch_mm) / 2 + offset_mm
    edges = [round(max(0., min(1., (left + i * pitch_mm) / width_mm)), 6) for i in range(groups + 1)]
    visible = [i for i in range(groups) if edges[i + 1] > edges[i]]
    if not visible:
        raise ValueError("The strip misses the screen")
    result = list(leds)
    for i in range(groups):
        zone = leds[start + i]
        if not (0 <= zone['vmin'] < zone['vmax'] == 1 and zone['vmin'] >= .5):
            raise ValueError("Selected range includes a non-bottom zone")
        j = min(max(i, visible[0]), visible[-1])
        result[start + i] = dict(zone, hmin=edges[j], hmax=edges[j + 1])
    return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('layout', type=Path, help='HyperHDR LED array or configuration JSON')
    parser.add_argument('--start', type=int, required=True, help='zero-based first lower strip address')
    parser.add_argument('--groups', type=int, required=True)
    parser.add_argument('--width-mm', type=float, required=True)
    parser.add_argument('--pitch-mm', type=float, required=True, help='distance between group centers')
    parser.add_argument('--offset-mm', type=float, default=0)
    args = parser.parse_args()
    layout = json.loads(args.layout.read_text())
    if isinstance(layout, dict):
        layout = layout['leds']
    print(json.dumps(remap(layout, args.start, args.groups, args.width_mm, args.pitch_mm, args.offset_mm), indent=2))
