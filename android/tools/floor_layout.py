"""Rebuild the 58/36/25/27 living-room profile from a saved HyperHDR LED array."""
import argparse
import json
from pathlib import Path

from bottom_strip import remap


def layout(leds, right_below=12, left_below=13):
    """Map 36 bottom groups edge to edge. Lamps are wired from the floor up."""
    if len(leds) != 146:
        raise ValueError("Expected 146 logical addresses")
    result = remap(leds, 58, 36, 36, 1)
    for start, count, below, right in ((94, 25, right_below, True), (119, 27, left_below, False)):
        if type(below) is not int or not 0 <= below < count:
            raise ValueError("Each lamp needs at least one group beside the TV")
        visible = count-below
        for index in range(count):
            zone = leds[start+index]
            lo, hi = zone["hmin"], zone["hmax"]
            if not (0 <= lo < hi <= 1 and (lo >= .9 and hi == 1 if right else lo == 0 and hi <= .1)):
                raise ValueError("Unexpected lamp side or sampling width")
            if not 0 <= zone["vmin"] < zone["vmax"] <= 1 or (
                    index and zone["vmax"] > leds[start+index-1]["vmax"]):
                raise ValueError("The lamp must start at the floor")
            # Below-screen groups repeat the lowest visible sample. Tiling the
            # rest by shared edges avoids a half-pixel seam at the transition.
            row = max(index-below, 0)
            result[start+index] = dict(zone, vmin=round((visible-row-1)/visible, 6),
                                      vmax=round((visible-row)/visible, 6))
    return result


def exclude_onn_badge(leds):
    """Skip the onn's fixed sharing indicator in the uncropped 640 × 360 profile."""
    # The observed icon covers [613,632) × [8,20). Keep the nearest clear
    # part of each zone. Check the original geometry before using its index.
    edges = ("hmin", "hmax", "vmin", "vmax")
    edits = {
        41: ((.928571, .964286, 0, .08), "hmax", 610/640),
        42: ((.964286, 1, 0, .08), "vmin", 22/360),
        43: ((.95, 1, 0, .066667), "hmin", 634/640),
        118: ((.95, 1, 0, .076923), "vmin", 22/360),
    }
    if len(leds) != 146:
        raise ValueError("Expected 146 logical addresses")
    out = list(leds)
    for index, (original, edge, new) in edits.items():
        before = dict(zip(edges, original))
        after = dict(before, **{edge: round(new, 6)})
        if {k: leds[index][k] for k in edges} not in (before, after):
            raise ValueError(f"Unexpected onn sampling geometry at {index}")
        out[index] = dict(leds[index], **after)
    if any(z["hmax"] > 611/640 and z["hmin"] < 634/640 and
           z["vmin"] < 21/360 and z["vmax"] > 6/360 for z in out):
        raise ValueError("A further zone overlaps the onn indicator")
    return out


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("leds", type=Path)
    parser.add_argument("--right-below", type=int, default=12)
    parser.add_argument("--left-below", type=int, default=13)
    parser.add_argument("--onn-badge", action="store_true",
                        help="Exclude the fixed top-right indicator on the 640 × 360 onn profile")
    args = parser.parse_args()
    source = json.loads(args.leds.read_text())
    result = layout(source, args.right_below, args.left_below)
    print(json.dumps(exclude_onn_badge(result) if args.onn_badge else result, indent=2))
