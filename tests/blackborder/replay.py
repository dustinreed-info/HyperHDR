"""Report raw scan and applied crop changes from BlackBorderTest --trace."""
import argparse
from collections import Counter
from pathlib import Path
import subprocess
import tempfile


def synthetic():
    """Sparse shadows, edge noise and a logo, interleaved with real transitions."""
    width, height = 640, 360
    white = bytes([200]) * (width * height * 3)

    def fill(frame, left, top, right, bottom, value=0):
        row = bytes([value]) * ((right - left) * 3)
        for y in range(top, bottom):
            start = (y * width + left) * 3
            frame[start:start + len(row)] = row

    for case in ('column', 'bottom', 'side', 'ramp'):
        yield from [white] * 30
        frame = bytearray(white)
        if case == 'column':
            fill(frame, 0, 0, 1, height)
        if case == 'bottom':
            for x in [63, 575]:
                fill(frame, x - 3, 292, x + 4, height)
        if case == 'side':
            for y in [90, 180, 270]:
                fill(frame, 0, y - 1, 55, y + 2)
        if case == 'ramp':
            for i in range(60):
                fill(frame, 0, height - i - 1, width, height - i, i)
        yield from [frame] * 45
    yield from [white] * 30

    classic = bytearray(white)
    fill(classic, 0, 0, 80, height)
    fill(classic, 560, 0, width, height)
    yield from [classic] * 60
    logo = classic.copy()
    fill(logo, 601, 175, 626, 185, 255)
    yield from [logo] * 60
    yield from [classic] * 30
    yield from [white] * 30
    bars = bytearray(white)
    fill(bars, 0, 0, width, 42)
    fill(bars, 0, height - 42, width, height)
    yield from [bars] * 60
    yield from [white] * 30


def report(exe, source):
    # Keep raw video off disk. Only the small numerical trace is buffered.
    with tempfile.TemporaryFile() as data:
        with subprocess.Popen([exe, '--trace'], stdin=subprocess.PIPE, stdout=data) as proc:
            with proc.stdin:
                for frame in source:
                    proc.stdin.write(frame)
        if proc.returncode:
            raise RuntimeError(f'BlackBorderTest returned {proc.returncode}')
        data.seek(0)
        rows = [tuple(map(int, line.split())) for line in data]
    print(f'{len(rows)} frames')
    for label, start in [('Detected', 1), ('Applied', 5)]:
        edges = [r[start:start + 4] for r in rows]
        changes = [(i, edge) for i, edge in enumerate(edges) if i and edge != edges[i - 1]]
        print(label, len(changes), 'changes, most frequent', Counter(edges).most_common(4))
        if label == 'Applied':
            print('First changes', changes[:20])
    return rows


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('executable', type=Path)
    parser.add_argument('--video', type=Path, help='Afterglow SDR or HDR10 file, seconds 102–166')
    parser.add_argument('--check', action='store_true', help='Check the expected R12 transitions')
    args = parser.parse_args()
    if args.video:
        command = ['ffmpeg', '-loglevel', 'error', '-ss', '102', '-i', str(args.video),
                   '-t', '64', '-vf', 'scale=640:360:flags=area', '-pix_fmt', 'rgb24', '-f', 'rawvideo', '-']
        with subprocess.Popen(command, stdout=subprocess.PIPE) as proc:
            with proc.stdout:
                rows = report(args.executable, iter(lambda: proc.stdout.read(640 * 360 * 3), b''))
        if proc.returncode or len(rows) != 3840:
            raise RuntimeError('Expected 64 seconds at 60 frames/s')
        expected = {}
    else:
        rows = report(args.executable, synthetic())
        expected = {344: (0, 0, 82, 82), 482: (0, 0, 0, 0),
                    524: (44, 44, 0, 0), 572: (0, 0, 0, 0)}
        if len(rows) != 600:
            raise RuntimeError('Incomplete synthetic run')
    if args.check:
        crop = (0, 0, 0, 0)
        for row in rows:
            crop = expected.get(row[0], crop)
            if row[5:] != crop:
                raise RuntimeError(f'Frame {row[0]} applied {row[5:]}, expected {crop}')


if __name__ == '__main__':
    main()
