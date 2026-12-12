#!/usr/bin/env python3
"""Compare the mirrored Afterglow warm chart from HyperHDR LED preview streams."""

import argparse
from contextlib import ExitStack
from getpass import getpass
import json
from pathlib import Path
import selectors
from statistics import median
import time

NAMES = ('red', 'vermilion', 'orange', 'amber', 'gold', 'yellow')
REFERENCE = (0, 64, 128, 176, 216, 255)


def positions(boxes):
    """Pair LEDs by actual sample centers, independent of wiring direction."""
    points = [(i, x + w / 2, y + h / 2, x + w, y + h)
              for i, box in enumerate(boxes) if box
              for x, y, w, h, *_ in [box] if w > 0 and h > 0]
    if len(points) < 12:
        return None
    width = max(p[3] for p in points)
    height = max(p[4] for p in points)
    result = []
    for row in range(2):
        for i in range(6):
            tx, ty = ((5 - i if row else i) + .5) / 6, (.94 if row else .06)
            distance, index = min((((x/width - tx)**2 + (y/height - ty)**2), j)
                                  for j, x, y, *_ in points)
            if distance > .06**2 or index in result:
                return None
            result.append(index)
    return result


def patches(rgb, indices, white=None):
    if not indices or len(rgb) % 3 or len(rgb) < 3 * (max(indices) + 1):
        return None
    if white is not None and len(white) * 3 != len(rgb):
        return None
    values = [rgb[3*i:3*i+3] + ([white[i]] if white is not None else []) for i in indices]
    if any(abs(x-y) > 7 for a, b in zip(values[:6], values[6:]) for x, y in zip(a, b)):
        return None
    return [[round((x+y)/2) for x, y in zip(a, b)] for a, b in zip(values[:6], values[6:])]


def warm(values):
    if not values or any(r < 140 or b > 35 for r, g, b in values):
        return False
    greens = [g for r, g, b in values]
    return (greens[0] < 24 and greens[2] >= 40 and greens[-1] > 165
            and all(b >= a - 3 for a, b in zip(greens, greens[1:]))
            and all(b >= a + 8 for a, b in zip(greens[2:], greens[3:])))


def summarize(rows):
    """Use the longest steady full-frame run. Skip smoothed startup frames."""
    best, run, indices = [], [], None
    best_count = paired_count = 0
    last = None
    for t, mode, rgb, white, crop, *layout in rows:
        if layout:
            last = None
            indices = positions(layout[0])
            run = []
        if mode == 'sampling':
            current = patches(rgb, indices)
            if crop != [0, 0, 0, 0] or not warm(current):
                run = []
                last = None
                continue
            if not run or t - last > .35 or any(abs(a-b) > 5 for p, q in zip(current, run[0][1])
                                                for a, b in zip(p, q)):
                run = []
            if not run:
                paired_count = 0
            last = t
            run.append([t, current, None])
        elif mode == 'rgbw' and run and 0 <= t - last < .25 and white:
            output = patches(rgb, indices, white)
            if output and not run[-1][2]:
                run[-1][2] = output
                if last - run[0][0] >= .5:
                    paired_count += 1
                if paired_count > best_count:
                    best, best_count = run, paired_count
    paired = [row for row in best if row[2] and row[0] - best[0][0] >= .5]
    if len(paired) < 5:
        raise ValueError('No stable mirrored warm chart with paired ICE output. Hold full screen for 3 seconds.')
    result = {'frames': len(paired), 'seconds': [paired[0][0], paired[-1][0]], 'patches': {}}
    for i, name in enumerate(NAMES):
        def channels(stage):
            return [round(median(c)) for c in zip(*(row[stage][i] for row in paired))]
        mapped = channels(1)
        result['patches'][name] = {'reference': [255, REFERENCE[i], 0], 'mapped': mapped,
                                   'ice': channels(2), 'greenRatioError': round(255*mapped[1]/mapped[0] - REFERENCE[i], 1)}
    return result


def compare(before, after):
    """Signed code changes. ICE RGB estimates include the white die contribution."""
    for name in NAMES:
        old, new = before['patches'][name], after['patches'][name]
        new['change'] = {stage: [b-a for a, b in zip(old[stage], new[stage])] for stage in ('mapped', 'ice')}


def capture(url, instance):
    import websocket

    password = getpass('HyperHDR administrator password: ')
    with ExitStack() as stack:
        def connect():
            ws = websocket.create_connection(url, timeout=5, suppress_origin=True, redirect_limit=0)
            stack.callback(ws.close)
            return ws

        def call(ws, cmd, sub, **args):
            ws.send(json.dumps(dict(command=cmd, subcommand=sub, tan=1, **args)))
            for _ in range(32):
                reply = json.loads(ws.recv())
                if reply.get('tan') == 1:
                    if not reply.get('success'):
                        raise RuntimeError(f'HyperHDR refused {cmd} {sub}')
                    return reply.get('info', {})
            raise RuntimeError('No matching reply')

        status = connect()
        call(status, 'authorize', 'login', password=password)
        selector = stack.enter_context(selectors.DefaultSelector())
        for key in ('sampling', 'rgbw'):
            ws = connect()
            call(ws, 'authorize', 'login', password=password)
            call(ws, 'instance', 'switchTo', instance=instance)
            call(ws, 'ledcolors', 'ledstream-start', interval=100, **{key: True})
            selector.register(ws.sock, selectors.EVENT_READ, (ws, key))
        start = time.monotonic()
        rows, layout = [], None
        while time.monotonic() - start < 5:
            for selected, _ in selector.select(.3):
                ws, key = selected.data
                data = json.loads(ws.recv()).get('result', {})
                if not data.get('leds'):
                    continue
                m = data.get('sampling', {})
                row = [round(time.monotonic()-start, 3), key, data['leds'], data.get('white'), m.get('applied')]
                if m.get('boxes') and layout != m['boxes']:
                    layout = m['boxes']
                    row.append(layout)
                rows.append(row)
        result = summarize(rows)
        state = call(status, 'current-state', 'ambilight', instance=instance, poll='off', warmChart=True)
        info = state.get('capture', {})
        if info.get('warmChart') and info.get('age', 5000) < 1500 and result['seconds'][1] >= 4.5:
            result['yuv'] = info['warmChart']
        return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument('--live', metavar='WS_URL', help='HyperHDR WebSocket URL on a trusted network')
    group.add_argument('--trace', type=Path, help='Recorded preview rows in NDJSON')
    parser.add_argument('--instance', type=int, default=0)
    parser.add_argument('--before', type=Path, help='Earlier JSON report to compare')
    args = parser.parse_args()
    try:
        if args.trace:
            with args.trace.open() as stream:
                report = summarize(json.loads(line) for line in stream)
        else:
            report = capture(args.live, args.instance)
        if args.before:
            compare(json.loads(args.before.read_text()), report)
        print(json.dumps(report, indent=2))
    except (ValueError, OSError, RuntimeError) as error:
        parser.error(str(error))
