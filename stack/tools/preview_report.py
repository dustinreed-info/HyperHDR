#!/usr/bin/env python3
"""Summarize a HyperHDR browser timing export with no network access."""
import argparse
import json
import math
from pathlib import Path

def percentile(values, percent):
    if not values:
        return None
    return round(sorted(values)[math.ceil(len(values)*percent/100)-1], 2)

def summarize(doc):
    points = doc.get('samples') if isinstance(doc,dict) else None
    if not isinstance(points,list) or not 1 <= len(points) <= 360:
        raise ValueError('expected 1 to 360 samples')
    last = -1
    for p in points:
        if not isinstance(p,dict) or p.get('result') not in ('painted','skipped','error','pending'):
            raise ValueError('bad sample')
        for key in ('at','arrivalGap','serverGap','paintGap','hold','serverAge','depth','decode','limit','serverSkipped','bufferMs'):
            n = p.get(key)
            if n is None and key!='at':
                continue
            if key=='bufferMs' and (type(n) is not int or not 0 <= n <= 150):
                raise ValueError('bad viewer buffer')
            if type(n) not in (int,float) or not 0 <= n <= 1e12:
                raise ValueError('bad '+key)
        if p['at'] < last:
            raise ValueError('clock went backwards')
        last = p['at']

    def series(key):
        return [p[key] for p in points if p.get(key) is not None]

    def metrics(key):
        values = series(key)
        return dict(count=len(values),p50=percentile(values,50),p95=percentile(values,95),
                    maximum=percentile(values,100),over100ms=sum(t>100 for t in values))

    linked = [p['delivery'] for p in points if 'delivery' in p]
    report = {}
    if linked:
        for rec in linked:
            if not isinstance(rec, dict):
                raise ValueError('expected delivery data')
            for name in ('input','sent','fresh','rapid','guarded','busy','paced','priorityWrites','queueRuns50','replaced','offsetMs','durationMs','sampleAgeMs'):
                v = rec.get(name)
                if v is None and name in ('rapid','guarded','busy','paced','priorityWrites','queueRuns50','sent','input'):
                    continue
                if type(v) is not int or not (-150 if name=='offsetMs' else 0) <= v <= 1e9:
                    raise ValueError('invalid '+name)
            if abs(rec['offsetMs']) > 150 or not 250 <= rec['durationMs'] <= 3500 or rec['sampleAgeMs'] > 2500:
                raise ValueError('invalid controller timing')
            if rec.get('rapid') is not None and rec['rapid'] > rec['replaced']:
                raise ValueError('inconsistent replacement counts')
        report = dict(windows=len(linked), maxAbsOffsetMs=max(abs(x['offsetMs']) for x in linked),
                      medianFreshPerSecond=percentile([x['fresh'] for x in linked],50),
                      replaced=sum(x['replaced'] for x in linked),
                      queueRuns50=sum(x['queueRuns50'] for x in linked) if all(x.get('queueRuns50') is not None for x in linked) else None,
                      priorityWrites=sum(x['priorityWrites'] for x in linked) if all(x.get('priorityWrites') is not None for x in linked) else None,
                      rapid=sum(x['rapid'] for x in linked) if all(x.get('rapid') is not None for x in linked) else None)
    return dict(delivery=report,samples=len(points),spanMs=round(points[-1]['at']-points[0]['at'],2),
                painted=sum(p['result']=='painted' for p in points),
                pending=sum(p['result']=='pending' for p in points),
                skipped=sum(p['result']=='skipped' for p in points),
                errors=sum(p['result']=='error' for p in points),serverSkips=sum(series('serverSkipped')),
                repeats=sum(p.get('repeat') is True for p in points),
                limits=sorted(set(series('limit'))),maxQueue=max(series('depth'),default=None),
                **{k:metrics(k) for k in ('serverGap','arrivalGap','paintGap','decode','hold','serverAge','bufferMs')})

if __name__=='__main__':
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument('exports',nargs='+',type=Path)
    args=cli.parse_args()
    for path in args.exports:
        try:
            print(json.dumps(summarize(json.loads(path.read_text(encoding='utf8'))),indent=2))
        except (ValueError,OSError) as error:
            cli.error(str(error))
