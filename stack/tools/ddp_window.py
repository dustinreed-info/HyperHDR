#!/usr/bin/env python3
"""Measure a single active WLED DDP stream from two read-only snapshots.

Run with Python 3.10 or newer. The bins endpoint is available on the
personal firmware starting with the R12 bundle. New delivery fields are
optional. The tool never changes controller settings or sends pixel data.
"""
import argparse
import http.client
import ipaddress
import json
import time
from contextlib import closing

def difference(before, after, label):
    if not (type(before) is int and type(after) is int and 0 <= before <= after):
        raise ValueError(f'{label} restarted, wrapped or missing')
    return after - before

def histogram(bounds, start, end, key):
    if len(start) != len(end) or len(start) != len(bounds)+1:
        raise ValueError(f'invalid {key} histogram')
    bins = [difference(x,y,key) for x,y in zip(start,end)]
    count = sum(bins)
    rank = (count * 95 + 99) // 100
    p95 = None
    for lim,n in zip(bounds,bins):
        rank -= n
        if count and rank <= 0:
            p95 = lim
            break
    return dict(samples=count, p95UpperMs=p95,
                within2ms=sum(bins[:bounds.index(2)+1]),
                over16ms=sum(bins[bounds.index(16)+1:]),
                over50ms=sum(bins[bounds.index(50)+1:]))

def report(first, second):
    (start,s1),(end,s2) = first,second
    if end <= start or s2['uptime'] < s1['uptime']:
        raise ValueError('clock or controller restarted')
    for sample in (s1,s2):
        if not sample.get('live') or sample.get('lm') != 'DDP' or 'ddp' not in sample:
            raise ValueError('start with active DDP at both endpoints')
        if not 0 <= sample['cacheAge'] <= 300:
            raise ValueError('stale snapshot')
    a,b = s1['ddp'],s2['ddp']
    for key in ('format','fallback','bounds'):
        if a[key] != b[key]:
            raise ValueError(f'{key} changed, repeat on a stable source')
    bounds = b['bounds']
    if bounds != sorted(set(bounds)) or not {2,16,50}.issubset(bounds):
        raise ValueError('bad histogram bounds')
    result = dict(seconds=round(end-start,3), format=b['format'],fallback=b['fallback'])
    for key in ('rx','push','drop','discard','lockMiss','entryMiss','bursts'):
        if key in a or key in b:
            result[key] = difference(a[key], b[key], key)
    for key in ('callback','locked','present'):
        stats = histogram(bounds,a[key]['bins'],b[key]['bins'],key)
        if difference(a[key]['n'],b[key]['n'],key) != stats['samples']:
            raise ValueError(f'inconsistent {key} histogram')
        stats['intervalsPerSecond'] = round(stats['samples']/(end-start),2)
        result[key] = stats
    if 'delivery' in a or 'delivery' in b:
        x,y = a['delivery'], b['delivery']
        for d in (x,y):
            if d['ready'] != sum(d[k] for k in ('shown','coalesced','cleared','pending')):
                raise ValueError('unbalanced delivery counters')
        detail = {k:difference(x[k],y[k],k) for k in ('ready','coalesced','cleared','shown')}
        detail['pendingAtStart'], detail['pendingAtEnd'] = x['pending'],y['pending']
        detail['callbackToBusMs'] = histogram(bounds,x['ageBins'],y['ageBins'],'age')
        if detail['callbackToBusMs']['samples'] != detail['shown']:
            raise ValueError('inconsistent delivery histogram')
        detail['freshPerSecond'] = round(detail['shown'] / (end - start), 2)
        # A pending frame from the first sample can be replaced in this window.
        # Count it as a candidate to keep short-window percentages bounded.
        candidates = detail['ready'] + int(x['pending'])
        detail['replacedPctOfCandidates'] = round(detail['coalesced'] * 100 / candidates, 2) if candidates else None
        for key in ('rapidReplacements', 'heldRepeats', 'pushAfterHold'):
            if key in x or key in y:
                detail[key] = difference(x.get(key), y.get(key), key)
        if detail.get('rapidReplacements', 0) > detail['coalesced']:
            raise ValueError('inconsistent rapid replacement count')
        # The hold that led to this PUSH can predate the start snapshot.
        if 'pushAfterHold' in detail and ('heldRepeats' not in detail or
                detail['pushAfterHold'] > detail['heldRepeats'] + 1):
            raise ValueError('inconsistent hold count')
        hints = []
        if result.get('drop') or result.get('discard'):
            hints.append('Sequence rejections or discarded updates')
        if result.get('lockMiss'):
            hints.append('Receiver buffer contention')
        if detail.get('rapidReplacements', 0) >= 3 and 2 * detail['rapidReplacements'] > detail['coalesced']:
            hints.append('Most replacements followed callbacks at most 2 ms apart')
        if result['callback']['over50ms']:
            hints.append('Arrival gaps above 50 ms')
        if detail['callbackToBusMs']['over16ms']:
            hints.append('Bus handoffs above 16 ms')
        result['observations'] = hints
        result['delivery'] = detail
    return result

def sample(ip):
    with closing(http.client.HTTPConnection(ip,timeout=4)) as client:
        start = time.monotonic()
        client.request('GET','/json/ddp?bins=1')
        response = client.getresponse()
        if response.status != 200:
            raise ValueError(f'WLED HTTP {response.status}')
        payload = json.loads(response.read(65536))
        stop = time.monotonic()
    return (start+stop)/2 - payload['cacheAge']/1000,payload

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('controller',type=ipaddress.IPv4Address)
    p.add_argument('--seconds',type=int,default=60)
    args=p.parse_args()
    if not 2 <= args.seconds <= 3600:
        p.error('choose a window from 2 through 3600 seconds')
    try:
        before=sample(str(args.controller))
        time.sleep(args.seconds)
        print(json.dumps(report(before,sample(str(args.controller))),indent=2))
    except (ValueError,KeyError,TypeError,OSError,http.client.HTTPException) as exc:
        p.error(f'Cannot compare WLED samples ({exc})')

if __name__ == '__main__':
    main()
