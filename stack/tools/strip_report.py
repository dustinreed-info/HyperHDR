#!/usr/bin/env python3
"""Summarize saved WLED Strip monitor JSON files locally with Python 3.10+.

The bus counters describe submissions. Channel means weight each sampled
frame equally and describe output codes, not measured light. The optional
DDP section uses independently timestamped counters from the same file.
"""
import argparse
import json
from pathlib import Path

from ddp_window import report

LABELS = {30: ('SK6812', ('R', 'G', 'B', 'W')),
          32: ('WS2805', ('R', 'G', 'B', 'WW', 'CW'))}


def number(n, maximum=0xffffffff):
    if type(n) is not int or not 0 <= n <= maximum:
        raise ValueError('invalid unsigned counter or channel sum')
    return n


def topology(frame):
    if not isinstance(frame, dict) or frame.get('supported') is not True:
        raise ValueError('expected a supported ESP32 strip snapshot')
    buses = frame.get('buses')
    if not isinstance(buses, list) or not 1 <= len(buses) <= 8:
        raise ValueError('expected one through eight strip outputs')
    layout = []
    for b in buses:
        if not isinstance(b, dict):
            raise ValueError('invalid bus record')
        index, kind = number(b['index'], 31), number(b['type'])
        length = number(b['length'], 65535)
        if kind not in LABELS or not length or (layout and index <= layout[-1][0]):
            raise ValueError('invalid strip type, length or index')
        if number(b['phases']) not in (1, 4, 8):
            raise ValueError('invalid dither phase count')
        number(b['scale'], 255)
        if 'sums' in b:
            sums = b['sums']
            if not isinstance(sums, list) or len(sums) != len(LABELS[kind][1]):
                raise ValueError('wrong channel count')
            for n in sums:
                number(n, length * 255)
        layout.append((index, kind, number(b['start'], 65535), length, number(b['wireUs'])))
    return layout


def output(rows, layout):
    index, kind, start, length, wire = layout
    strip, names = LABELS[kind]
    scales = [r['scale'] for r in rows]
    available = [r['sums'] for r in rows if 'sums' in r]
    result = dict(index=index, strip=strip, start=start, length=length, wireUs=wire,
                  phases=sorted({r['phases'] for r in rows}),
                  limitedSamples=sum(s < 255 for s in scales),
                  minimumScalePct=round(100 * min(scales) / 255, 2),
                  channelSamples=len(available))
    if available:
        totals = dict(zip(names, map(sum, zip(*available))))
        result['meanCode'] = {k: round(v / (length * len(available)), 3)
                              for k, v in totals.items()}
        if kind == 32:
            white = totals['WW'] + totals['CW']
            result['coolShareOfWhitePct'] = round(100 * totals['CW'] / white, 2) if white else None
    return result


def delivery(rows):
    # Strip samples and DDP counters are latched at different instants.
    # A stale poll, source switch or reset starts a new comparison.
    windows = []
    first = prev = None
    for item in rows:
        cache = item.get('cacheAge')
        d = item.get('ddp')
        if (type(cache) is not int or not 0 <= cache <= 300 or item.get('live') is not True
                or item.get('lm') != 'DDP' or not isinstance(d, dict) or 'delivery' not in d
                or d.get('format') not in ('RGB24', 'RGBW32', 'RGB48', 'RGBW64')
                or type(d.get('fallback')) is not bool):
            first = prev = None
            continue
        point = ((item['sampleMs'] + item['ageMs'] - cache) / 1000, item)
        if prev is not None:
            try:
                if point[0] - prev[0] > 5:
                    raise ValueError('polling gap')
                report(prev, point)
                data = report(first or prev, point)
                timing = data['delivery']
                elapsed = point[0] - (first or prev)[0]
                closed = timing['shown'] + timing['coalesced']
                result = dict(seconds=data['seconds'], format=data['format'], fallback=data['fallback'],
                              freshPerSecond=round(timing['shown'] / elapsed, 2),
                              replaced=timing['coalesced'], cleared=timing['cleared'],
                              replacedPct=round(100 * timing['coalesced'] / closed, 2) if closed else None,
                              handoffP95UpperMs=timing['callbackToBusMs']['p95UpperMs'],
                              dropped=data.get('drop'), callbackGapsOver50ms=data['callback']['over50ms'])
                if first is None:
                    first = prev
                    windows.append(result)
                else:
                    windows[-1] = result
            except (ValueError, TypeError, KeyError, IndexError, AttributeError, OverflowError):
                first = None
        prev = point
    return windows


def summarize(rows):
    if not isinstance(rows, list) or not 1 <= len(rows) <= 60:
        raise ValueError('expected one to sixty exported strip samples')
    layout = topology(rows[0])
    prev = None
    for row in rows:
        if topology(row) != layout:
            raise ValueError('strip configuration changed during collection')
        number(row['ageMs'], 3000)
        number(row['shows'])
        number(row['sampleMs'])
        if prev and (row['sampleMs'] <= prev['sampleMs'] or row['shows'] < prev['shows']):
            raise ValueError('controller counters repeated, restarted or wrapped')
        prev = row
    seconds = (rows[-1]['sampleMs'] - rows[0]['sampleMs']) / 1000
    shows = rows[-1]['shows'] - rows[0]['shows']
    windows = delivery(rows)
    return dict(samples=len(rows), seconds=seconds, moreOutputs=any(r.get('more') for r in rows),
                refreshesPerSecond=round(shows / seconds, 2) if seconds else None,
                outputs=[output([r['buses'][i] for r in rows], bus) for i, bus in enumerate(layout)],
                ddpWindows=windows)


if __name__ == '__main__':
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('exports', nargs='+', type=Path)
    args = cli.parse_args()
    results = []
    for path in args.exports:
        try:
            results.append(summarize(json.loads(path.read_text(encoding='utf8'))))
        except (ValueError, KeyError, OSError, TypeError, RecursionError) as exc:
            cli.error(f'{path.name} could not be read ({exc})')
    print(json.dumps(results[0] if len(results) == 1 else results, indent=2))
