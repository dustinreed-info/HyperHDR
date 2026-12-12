#!/usr/bin/env python3
"""Measure the HyperHDR WebSocket stream without saving video or changing settings."""

import argparse
from contextlib import closing
from getpass import getpass
import hashlib
from ipaddress import IPv4Address
import json
import time


def measure(ws, seconds, legacy):
    start = time.monotonic() + 2
    previous = first = last = None
    changed = received = size = 0
    encode, age, limits, buffers = [], [], [], []
    while time.monotonic() < start + seconds:
        msg = ws.recv()
        if not msg:
            raise RuntimeError('Preview closed')
        now = time.monotonic()
        if isinstance(msg, bytes):
            digest = hashlib.blake2b(msg, digest_size=8).digest()
            if start <= now < start + seconds:
                received += 1
                size += len(msg)
                changed += previous is not None and digest != previous
            previous = digest
            continue
        reply = json.loads(msg)
        if reply.get('success') is False:
            raise RuntimeError('Preview request refused')
        if reply.get('command') != 'ledcolors-preview-update' or not start <= now < start + seconds:
            continue
        last = reply['result']
        if first is None:
            first = last
        age.append(last['ageUs'])
        limits.append(last['limit'])
        if not last['repeat']:
            encode.append(last['jpegUs'])
        if last.get('bufferFps', 0) > 0:
            buffers.append(last['bufferFps'])
    report = dict(seconds=seconds, jpegReceivedHz=round(received/seconds, 2),
                  changedJpegHz=round(changed/seconds, 2), jpegMbps=round(size*8/seconds/1e6, 2))
    if legacy:
        if not received:
            raise RuntimeError('No video received')
        return report
    if not last or last['clockUs'] <= first['clockUs']:
        raise RuntimeError('Missing R9 telemetry. Use --legacy for R8.')
    elapsed = (last['clockUs'] - first['clockUs']) / 1e6
    for key, label in (('capture', 'inputHz'), ('encoded', 'jpegEncodedHz'), ('sent', 'ledTxHz'),
                       ('repeats', 'repeatHz'), ('skips', 'skipsHz')):
        if not all(isinstance(row.get(key), (int, float)) for row in (first, last)):
            continue
        if last[key] < first[key]:
            raise RuntimeError('Counter reset during measurement')
        report[label] = round((last[key] - first[key])/elapsed, 2)
    if buffers:
        report['bufferHzMedian'] = round(sorted(buffers)[len(buffers)//2], 2)
    for key, values in (('encodeMs', encode), ('serverAgeMs', age)):
        if values:
            values.sort()
            report[key] = {f'p{n}': round(values[len(values)*n//100]/1000, 2) for n in (50, 95)}
    report['lowestCap'] = min(limits)
    return report


def compare(send, args):
    """Sample the two computed outputs on the same tick, without starting a video stream."""
    start = time.monotonic()
    last = identity = None
    received = bright = near = 0
    engines = ('standard', 'enhanced')
    stats = {key: dict(noWhite=0, sumWhite=0, maxWhite=0) for key in engines}
    tan = 3
    while time.monotonic() - start < args.seconds:
        result = send(tan, 'current-state', 'ice', action='compare', instance=args.instance)
        tan += 1
        frame = result.get('sample')
        if frame and frame['serial'] != last:
            last = frame['serial']
            received += 1
            n = len(frame['standard']) // 4
            current = (result['source'], result['profile'], result['engine'], result['revision'], n)
            if identity and current != identity:
                raise RuntimeError('Scene routing or calibration changed. Repeat with a stable source.')
            identity = current
            if n == 0 or any(len(frame[k]) != 4*n for k in engines):
                raise RuntimeError('Incomplete paired frame')
            if max(frame['standard']) >= args.min_peak * 257:
                bright += 1
                peaks = []
                for k in engines:
                    v = frame[k]
                    peaks.append(v.index(max(v)) // 4)
                    white = v[3::4]
                    stats[k]['sumWhite'] += sum(white)
                    stats[k]['noWhite'] += max(white) == 0
                    stats[k]['maxWhite'] = max(stats[k]['maxWhite'], max(white))
                distance = abs(peaks[0] - peaks[1])
                near += min(distance, n-distance) <= 1
        time.sleep(.08)
    if not bright:
        raise RuntimeError('No paired samples above the minimum drive')
    for row in stats.values():
        row['maxWhite'] = round(row['maxWhite']/257, 3)
        row['sumWhite'] = round(row['sumWhite']/257, 3)
    return dict(seconds=args.seconds, source=identity[0], profile=identity[1], active=identity[2],
                leds=identity[4], samples=received, minimumDrive=args.min_peak, selected=bright,
                peaksWithinOne=near, drive=stats)


def pacing(send, args):
    """Compare submission and receiver interval counters without starting a preview."""
    from http.client import HTTPConnection

    def snapshot(tan):
        start = time.monotonic()
        out = send(tan, 'current-state', 'ambilight', instance=args.instance, poll='off')['output']
        end = time.monotonic()
        with closing(HTTPConnection(str(args.pacing), timeout=4)) as http:
            http.request('GET', '/json/ddp?bins=1')
            response = http.getresponse()
            if response.status != 200:
                raise RuntimeError('DDP timing unavailable')
            stats = json.loads(response.read(65536))['ddp']
        return (start+end)/2, out, (end+time.monotonic())/2, stats

    t0, first, u0, before = snapshot(3)
    time.sleep(args.seconds)
    t1, last, u1, after = snapshot(4)

    def delta(a, b):
        if b < a:
            raise RuntimeError('Counters restarted or wrapped, repeat the test')
        return b-a

    def summary(n, tight, late, gap, seconds):
        if not n:
            raise RuntimeError('No frames in measurement window')
        return dict(hz=round(n/seconds, 2), intervals=n, within2ms=tight, over16ms=late, over50ms=gap)

    bounds = after['bounds']
    if before['bounds'] != bounds or before['format'] != after['format']:
        raise RuntimeError('Receiver configuration changed')
    report = dict(ipv4Tos=last.get('ipv4Tos'), format=after['format'],
                  submitted=summary(*(delta(first[k],last[k]) for k in ('sent','tight','over16','gaps')), t1-t0),
                  drops=delta(before['drop'],after['drop']),
                  lockMisses=delta(before['lockMiss'],after['lockMiss']))
    for key in ('callback', 'locked', 'present'):
        bins = [delta(a,b) for a,b in zip(before[key]['bins'],after[key]['bins'],strict=True)]
        if len(bins) != len(bounds)+1:
            raise RuntimeError('Invalid receiver histogram')
        report[key] = summary(sum(bins), sum(bins[:bounds.index(2)+1]),
                              sum(bins[bounds.index(16)+1:]), sum(bins[bounds.index(50)+1:]), u1-u0)
    return report


def run(args):
    import websocket
    password = getpass('HyperHDR administrator password: ')
    with closing(websocket.create_connection(args.url, timeout=5, suppress_origin=True, redirect_limit=0)) as ws:
        def send(tan, command, subcommand, **fields):
            ws.send(json.dumps(dict(tan=tan, command=command, subcommand=subcommand, **fields)))
            if command == 'ledcolors':
                return
            for _ in range(32):
                reply = json.loads(ws.recv())
                if reply.get('tan') == tan:
                    if not reply.get('success'):
                        raise RuntimeError(f'HyperHDR refused {command}')
                    return reply.get('info', {})
            raise RuntimeError('No matching reply')

        send(1, 'authorize', 'login', password=password)
        send(2, 'instance', 'switchTo', instance=args.instance)
        if args.pacing:
            return pacing(send, args)
        if args.ice:
            return compare(send, args)
        options = {} if args.legacy else dict(fps=args.fps, generation=1, overlay=args.overlay)
        send(3, 'ledcolors', 'imagestream-start', **options)
        return measure(ws, args.seconds, args.legacy)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('url', help='WebSocket URL on a trusted network')
    parser.add_argument('--instance', type=int, default=0)
    parser.add_argument('--seconds', type=int, default=20)
    parser.add_argument('--fps', type=int, choices=(0, 30, 60, 120, 144), default=0)
    parser.add_argument('--overlay', choices=('none', 'input', 'sampling', 'output', 'white'), default='input')
    parser.add_argument('--ice', action='store_true', help='Sample R10 paired output instead of video')
    parser.add_argument('--min-peak', type=int, default=60, help='Minimum Standard drive on any channel, 0 to 255')
    parser.add_argument('--legacy', action='store_true', help='JPEG-only protocol for comparison with R8')
    parser.add_argument('--pacing', type=IPv4Address, metavar='WLED_IP', help='Measure R11 output and WLED histograms on a trusted LAN')
    args = parser.parse_args()
    if args.pacing and (args.legacy or args.ice):
        parser.error('Choose one of --pacing, --ice or --legacy')
    if not 0 <= args.min_peak <= 255 or (args.legacy and args.ice):
        parser.error('ICE requires R10 and a peak between 0 and 255')
    if not 2 <= args.seconds <= 600:
        parser.error('Choose a window between 2 and 600 seconds')
    print(json.dumps(run(args), indent=2))
