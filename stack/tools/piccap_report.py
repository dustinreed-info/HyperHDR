#!/usr/bin/env python3
"""Group saved PicCap status samples by observed capture work. Python 3.10+."""
import argparse
import json
from pathlib import Path
from statistics import median

STAGES = ('video', 'blank', 'ui', 'alpha', 'convert', 'process', 'send', 'release')


def number(row, key):
    value = row.get(key)
    if type(value) not in (int, float) or not 0 <= value <= 0xffffffff:
        raise ValueError('invalid ' + key)
    return value


def classify(row):
    reads = number(row, 'uiReadsLast60')
    if type(reads) is not int or reads > 60:
        raise ValueError('invalid UI count')
    if 'alphaChecksLast60' not in row:
        return 'UI reads without alpha counters' if reads else 'No UI reads'
    checks = number(row, 'alphaChecksLast60')
    clear = number(row, 'transparentLast60')
    if type(clear) is not int or type(checks) is not int or not clear <= checks <= reads:
        raise ValueError('inconsistent overlay counts')
    if not reads:
        return 'No UI reads'
    if not checks:
        return 'UI reads without an alpha check'
    if reads == checks == clear == 60:
        return 'Fully transparent overlays'
    if checks > clear:
        return 'At least one visible or unverified overlay'
    return 'Mixed or partial UI reads'


def incident(history):
    if not isinstance(history, dict) or not isinstance(history.get('windows'), list):
        raise ValueError('invalid incident')
    rows = history['windows']
    trigger = history.get('trigger')
    if type(trigger) is not int or trigger not in (1, 2) or not trigger < len(rows) <= trigger + 3:
        raise ValueError('invalid trigger')
    samples = []
    for i, row in enumerate(rows):
        if not isinstance(row, dict):
            raise ValueError('invalid window')
        work = {k: number(row, k + 'AverageUs') / 1000 for k in (*STAGES, 'wait')}
        leader = max(work, key=work.get)
        samples.append(dict(offset=i-trigger, fps=round(number(row, 'framerate'), 2),
                            ui=classify(row), longestGapMs=round(number(row, 'longestGapUs') / 1000, 2),
                            largestStage=leader, averageMs=round(work[leader], 3)))
    return dict(events=number(history, 'events'), windows=samples)


def summarize(rows):
    latest = None
    previous = None
    repeats = resets = stopped = 0
    groups = {}
    for row in rows:
        if not isinstance(row, dict) or row.get('returnValue', True) is not True:
            raise ValueError('expected a PicCap status reply')
        if row.get('isRunning') is False or row.get('framerate') == 0:
            stopped += 1
            previous = None
            continue
        if 'lastSlowdown' in row:
            latest = incident(row['lastSlowdown'])
        seq = number(row, 'deliveries')
        if type(seq) is not int:
            raise ValueError('invalid delivery counter')
        if previous == seq:
            repeats += 1
            continue
        if previous is not None and seq < previous:
            resets += 1
        previous = seq
        label = classify(row)
        if row.get('source') in ('Video', 'UI', 'UI fallback', 'Video + UI'):
            label += ' (' + row['source'] + ')'
        fps = number(row, 'framerate')
        budget = number(row, 'overBudgetLast60')
        if type(budget) is not int or budget > 60:
            raise ValueError('invalid over-budget count')
        work = {k: number(row, k + 'AverageUs') / 1000 for k in STAGES}
        work.update(total=sum(work.values()), wait=number(row, 'waitAverageUs') / 1000)
        groups.setdefault(label, []).append((fps, budget, work))
    if not groups:
        raise ValueError('no completed capture windows')
    result = {}
    for label, data in groups.items():
        times = {k: round(median(r[2][k] for r in data), 3) for k in (*STAGES, 'total', 'wait')}
        result[label] = dict(samples=len(data), medianFps=round(median(r[0] for r in data), 2),
                             sampledOverBudgetPct=round(100 * sum(r[1] for r in data) / (60 * len(data)), 2),
                             medianMs=times, largestStage=max(STAGES, key=times.get))
    return dict(groups=result, lastRecordedSlowdown=latest, repeatedPolls=repeats, counterResets=resets, inactivePolls=stopped)


if __name__ == '__main__':
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('status', type=Path)
    try:
        with cli.parse_args().status.open(encoding='utf8') as f:
            print(json.dumps(summarize(json.loads(line) for line in f if line.strip()), indent=2))
    except (ValueError, OSError, TypeError) as exc:
        cli.error(str(exc))
