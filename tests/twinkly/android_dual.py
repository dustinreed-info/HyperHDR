"""Run on the Android SDK emulator host, with the disposable player and loopback receiver."""
import argparse
import base64
import copy
import getpass
import itertools
from pathlib import Path
import re
import socket
import subprocess
import sys
import threading
import time

import websocket
from loopback import fixture as tree_fixture, identity

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'android/tests'))
from benchmark import fixture, request


def check(adb, serial, password, indicator=False, stream_only=False):
    if not re.fullmatch('emulator-[0-9]+', serial):
        raise ValueError('Requires an isolated Android SDK emulator')
    target = [adb, '-s', serial]
    package = 'info.dustinreed.ambilight.playerfixture'

    def shell(*args):
        return subprocess.check_output(target + ['shell', *args], timeout=10, text=True).strip()

    if shell('getprop', 'ro.kernel.qemu') != '1' or not shell('pidof', package + ':runtime'):
        raise RuntimeError('Start the disposable player fixture first')
    if shell('dumpsys', 'media_projection').splitlines()[-1].strip() != 'null':
        raise RuntimeError('Stop any existing emulator projection')
    port = subprocess.check_output(target + ['forward', 'tcp:0', 'tcp:8090'], text=True).strip()
    server = None
    ws = None
    seq = itertools.count(1)
    done = threading.Event()
    frames, invalid = [], []

    def call(cmd, sub, **values):
        return request(ws, seq, cmd, sub, **values)

    def expect(predicate, seconds=6):
        end = time.monotonic() + seconds
        while True:
            info = call('current-state', 'ambilight', instance=0, poll='off')
            tree = info.get('twinkly', {})
            sent = info.get('output', {}).get('sent', 0)
            if predicate(info['priority'], sent, tree):
                print('Priority', info['priority'], 'DDP', sent, 'tree', tree.get('state'),
                      'sent', tree.get('sent'), 'misses', tree.get('missedReads'), flush=True)
                return sent
            if time.monotonic() > end:
                raise RuntimeError((info['priority'], sent, tree, server.transitions, len(frames)))
            time.sleep(.08)

    # Android emulator address 10.0.2.2 aliases the host's loopback interface.
    def receive():
        pending = False
        while not done.is_set():
            try:
                packet = udp.recv(4096)
            except socket.timeout:
                continue
            if (packet[:11] != b'\x0312345678\0\0' or packet[11:12] != bytes([int(pending)]) or
                    len(packet) != (732 if pending else 912) or max(packet[12:]) > 51):
                invalid.append(len(packet))
                pending = False
                continue
            if pending:
                frames.append(time.monotonic())
            pending = not pending
        if pending:
            invalid.append(-1)

    try:
        ws = websocket.create_connection('ws://127.0.0.1:' + port + '/', timeout=8, suppress_origin=True)
        call('authorize', 'login', password=password)
        original = call('config', 'getconfig')
        local = fixture(original)
        local['leds'] = [dict(hmin=i/146, hmax=(i+1)/146, vmin=0, vmax=1, group=0) for i in range(146)]
        local['smoothing']['continuousOutput'] = False
        local['device']['restoreOriginalState'] = True
        if stream_only:
            if not indicator:
                raise ValueError('Use --indicator with --stream-only')
            local['device'].update(wledStreamOnly=True, brightnessMax=True)
        enabled = copy.deepcopy(local)
        enabled['device'].update(twinklyEnabled=True, twinklyMac=identity, twinklyHost='10.0.2.2',
                                 twinklyStyle='Spatial', twinklyFps=14, twinklyBrightness=20,
                                 twinklyOffOnIdle=True, twinklyMirrorX=True)
        server = tree_fixture(80)
        server.expired = {3}
        server.missed = {4}
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as udp:
            udp.bind(('127.0.0.1', 7777))
            udp.settimeout(.05)
            thread = threading.Thread(target=receive)
            thread.start()
            try:
                call('config', 'setconfig', config=local)
                expect(lambda p, n, t: p == 255 and not t)
                shell('am', 'start', '-a', 'android.intent.action.MAIN', '-c',
                      'android.intent.category.LEANBACK_LAUNCHER', '-n',
                      package + '/info.dustinreed.ambilight.Dashboard')
                print('Approve sharing on the isolated emulator.', flush=True)
                expect(lambda p, n, t: p == 150 and n > 1 and not t, 45)
                # Use the synthetic moving stripe on the 1280 x 720 test profile.
                shell('am', 'start', '-W', '-n', package + '/info.dustinreed.ambilight.Dashboard')
                time.sleep(.5)
                window = shell('dumpsys', 'window')
                if ('Physical size: 1280x720' not in shell('wm', 'size') or
                        not any('mCurrentFocus=' in line and package in line for line in window.splitlines())):
                    raise RuntimeError('Expected the 1280 x 720 player fixture dashboard')
                shell('input', 'tap', '190', '676')
                time.sleep(.8)
                baseline = expect(lambda p, n, t: p == 150 and n > 1 and not t)
                if server.calls:
                    raise RuntimeError('Tree contacted when disabled')
                call('config', 'setconfig', config=enabled)
                expect(lambda p, n, t: p == 150 and n >= baseline and t.get('sent', 0) > 4)
                expect(lambda p, n, t: p == 150 and n > baseline and t.get('missedReads') == 2
                       and t.get('renewals') == 1 and t.get('sent', 0) > 38 and not t.get('errors') and t.get('mapped'))
                picture = call('current-state', 'twinkly', instance=0)
                data = base64.b64decode(picture['pixels'], validate=True)
                if (not picture['mirrored'] or not picture['offOnIdle'] or
                        len(data) != 1620 or len(base64.b64decode(picture['xy'], validate=True)) != 1080
                        or not 0 < max(data) <= 51 or picture['ageMs'] >= 750):
                    raise RuntimeError('Invalid tree preview')
                print('Authenticated preview received 540 positions and 540 RGB commands')
                if stream_only:
                    active = call('current-state','ambilight',instance=0,poll='off')
                    if active['output'].get('handoffMs') != 2500:
                        raise RuntimeError('Missing finite DDP handoff timeout')
                if indicator:
                    try:
                        if stream_only:
                            shell('run-as',package,'touch','files/flat.test')
                        shell('run-as',package,'touch','files/indicator.test')
                        expect(lambda p,n,t: p==255 and server.mode=='off'
                               and t.get('state')=='Waiting for picture' and
                               call('current-state','ambilight',instance=0,poll='off').get('androidCapture')==22)
                        time.sleep(.7)
                        quiet=call('current-state','ambilight',instance=0,poll='off')
                        baseline_frames=len(frames)
                        time.sleep(7.5 if stream_only else 1.2)
                        still=call('current-state','ambilight',instance=0,poll='off')
                        if (any(info.get('androidCapture')!=22 or info['priority']!=255
                                for info in (quiet,still)) or
                                quiet['output']['sent']!=still['output']['sent'] or
                                len(frames)!=baseline_frames or server.mode!='off' or
                                'pixels' in call('current-state','twinkly',instance=0)):
                            raise RuntimeError(('Unexpected indicator status or output',
                                [(x.get('androidCapture'),x['priority'],x['output']['sent']) for x in (quiet,still)],
                                len(frames)-baseline_frames,server.mode))
                        print('Indicator-only state 22, priority 255, no new WLED or tree frames')
                        shell('run-as',package,'touch','files/zones.test')
                        expect(lambda p,n,t: p==150 and t.get('state')=='Streaming'
                               and n>still['output']['sent']+10 and len(frames)>baseline_frames+5)
                        active=call('current-state','ambilight',instance=0,poll='off')
                        if active.get('androidCapture')!=23:
                            raise RuntimeError('Expected video grid as the active source')
                        print('Changing synthetic video grids resumed RGBW64 and tree output, state 23')
                        shell('run-as',package,'rm','-f','files/zones.test')
                        expect(lambda p,n,t: p==255 and server.mode=='off'
                               and t.get('state')=='Waiting for picture')
                        time.sleep(.6)
                        still=call('current-state','ambilight',instance=0,poll='off')
                        if still.get('androidCapture')!=22:
                            raise RuntimeError('Stale grid retained priority')
                        baseline_frames=len(frames)
                        print('Withheld grid expired, returned to indicator-only state 22')
                    finally:
                        shell('run-as',package,'rm','-f','files/indicator.test','files/zones.test','files/flat.test')
                    expect(lambda p,n,t: p==150 and t.get('state')=='Streaming'
                           and n>still['output']['sent'] and len(frames)>baseline_frames+5)
                    print('Visible pattern resumed both outputs within the same sharing session')
                try:
                    shell('input', 'keyevent', 'KEYCODE_SLEEP')
                    # Priority can clear while final WLED shutdown packets drain.
                    # Start the quiet interval only after both outputs settle.
                    clearing = expect(lambda p, n, t: p == 255 and server.mode == 'off'
                                      and t.get('state') == 'Waiting for picture')
                    time.sleep(.7)
                    paused = expect(lambda p, n, t: p == 255 and server.mode == 'off'
                                    and t.get('state') == 'Waiting for picture')
                    print('Shutdown DDP tail', paused-clearing)
                    before = len(frames)
                    time.sleep(3.0 if stream_only else .7)
                    expect(lambda p, n, t: p == 255 and n == paused and len(frames) == before
                           and server.mode == 'off' and t.get('state') == 'Waiting for picture')
                    if 'pixels' in call('current-state', 'twinkly', instance=0):
                        raise RuntimeError('Stale standby colors')
                finally:
                    shell('input', 'keyevent', 'KEYCODE_WAKEUP')
                time.sleep(.6)
                shell('input', 'swipe', '700', '310', '250', '310', '300')
                renewed = expect(lambda p, n, t: p == 150 and n > paused and len(frames) > before + 6)
                call('config', 'setconfig', config=local)
                expect(lambda p, n, t: p == 150 and n > renewed and t.get('state') == 'Disabled')
                if 'pixels' in call('current-state', 'twinkly', instance=0):
                    raise RuntimeError('Stale disabled colors')
                if server.transitions != ['rt', 'off'] * (4 if indicator else 2) or invalid or len(frames) < 40:
                    raise RuntimeError((server.transitions, len(frames), invalid[:5]))
                print('Validated tree frames', len(frames), 'malformed', len(invalid), server.transitions)
                offline = copy.deepcopy(original)
                offline['leds'] = local['leds']
                offline['device'].update(type='file', output='/dev/null', twinklyPreviewOnly=True,
                                         twinklyMap=picture['xy'], twinklyFps=14, twinklyBrightness=20)
                requests, packets = len(server.calls), len(frames)
                call('config', 'setconfig', config=offline)
                expect(lambda p, n, t: p == 150 and n == 0 and t.get('state') == 'Preview only'
                       and t.get('calculated', 0) >= 10)
                dry = call('current-state', 'twinkly', instance=0)
                if (len(server.calls) != requests or len(frames) != packets or dry.get('xy') != picture['xy']
                        or len(base64.b64decode(dry.get('pixels', ''))) != 1620):
                    raise RuntimeError('Preview-only mode failed isolation check')
                print('Calculated 540 RGB commands with no new tree requests or packets')
            finally:
                done.set()
                thread.join()
                call('config', 'setconfig', config=original)
                if call('config', 'getconfig') != original:
                    raise RuntimeError('Restore the emulator file output from backup')
                print('Emulator file output restored.')
    finally:
        if server:
            server.shutdown()
            server.server_close()
        if ws:
            ws.close()
        subprocess.run(target + ['forward', '--remove', 'tcp:' + port], check=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--adb', default='adb')
    parser.add_argument('--serial', required=True)
    parser.add_argument('--indicator', action='store_true', help='Use the player built with --indicator')
    parser.add_argument('--stream-only', action='store_true', help='Use receiver --handoff and --indicator')
    args = parser.parse_args()
    check(args.adb, args.serial, getpass.getpass('Emulator password: '), args.indicator, args.stream_only)
