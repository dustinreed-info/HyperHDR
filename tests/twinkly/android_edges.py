"""Exercise the real UDP input, preview and both outputs on a disposable Android SDK emulator."""
import argparse
import base64
import getpass
import itertools
import json
import re
import socket
import subprocess
import threading
import time
import websocket
from android_dual import fixture, identity, request, tree_fixture

PACKAGE = 'info.dustinreed.ambilight.playerfixture'
LOCAL = '127.0.0.1'


def sectors(tick, dream):
    # Independent bitwise reference encoder. Include a common white component.
    colors = bytes(v for i in range(12) for v in (35 + i*12, 48 + tick % 105, 192 - i*11))
    if not dream:
        return bytes([2, 1]) + colors
    body = bytes.fromhex('fc2901110316') + colors
    crc = 0
    for value in body:
        crc ^= value
        for _ in range(8):
            crc = ((crc << 1) ^ (7 if crc & 128 else 0)) & 255
    return body + bytes([crc])


def check(adb, serial, password, dream=False):
    if not re.fullmatch('emulator-[0-9]+', serial):
        raise ValueError('Emulator only')
    target = [adb, '-s', serial]
    port, incoming = (8888 if dream else 21324), 18887
    dest = (LOCAL, incoming)

    def run(*args):
        return subprocess.check_output(target + list(args), text=True, timeout=15).strip()

    def sh(*args):
        return run('shell', *args)

    def unshared():
        return sh('dumpsys', 'media_projection').splitlines()[-1].strip() == 'null'

    if sh('getprop', 'ro.kernel.qemu') != '1' or not unshared():
        raise RuntimeError('Stop projection on the isolated emulator first')
    if sh('run-as', PACKAGE, 'ls', 'no_backup'):
        raise RuntimeError('Use a fresh, unpaired fixture')
    ws = tcp = server = original = None
    redirected = False
    seq = itertools.count(1)

    def call(cmd, sub, **values):
        return request(ws, seq, cmd, sub, **values)

    def status():
        return call('current-state', 'ambilight', instance=0, poll='off')

    def wait_for(code, priority, seconds=4):
        end = time.monotonic() + seconds
        while True:
            state = status()
            if state.get('androidCapture') == code and state['priority'] == priority:
                return state
            if time.monotonic() >= end:
                raise AssertionError((code, priority, state.get('androidCapture'), state['priority']))
            time.sleep(.06)

    try:
        sh('am', 'force-stop', PACKAGE)
        sh(f'echo "{port} 10.0.2.2 1" | run-as {PACKAGE} tee no_backup/edge.input')
        sh('am', 'start', '-W', '-a', 'android.intent.action.MAIN', '-c',
           'android.intent.category.LEANBACK_LAUNCHER', '-n', PACKAGE+'/info.dustinreed.ambilight.Dashboard')
        tcp = run('forward', 'tcp:0', 'tcp:8090')
        time.sleep(3)
        ws = websocket.create_connection('ws://127.0.0.1:'+tcp+'/', timeout=4, suppress_origin=True)
        call('authorize', 'login', password=password)
        original = call('config', 'getconfig')
        local = fixture(original)
        # The default foreground animation can own priority 0 for three seconds after setup.
        local['foregroundEffect']['enable'] = False
        local['backgroundEffect']['enable'] = False
        local['leds'] = [dict(hmin=i/146, hmax=(i+1)/146, vmin=0, vmax=1, group=0) for i in range(146)]
        local['smoothing']['continuousOutput'] = False
        local['device'].update(restoreOriginalState=True, twinklyEnabled=True, twinklyMac=identity,
                               twinklyHost='10.0.2.2', twinklyStyle='Spatial', twinklyFps=14,
                               twinklyBrightness=20, twinklyOffOnIdle=True)
        server = tree_fixture(80)
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as source, \
                socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as tree:
            tree.bind((LOCAL, 7777))
            tree.setblocking(False)
            source.bind((LOCAL, 8888 if dream else 0))
            source.settimeout(2)
            call('config', 'setconfig', config=local)
            time.sleep(3.6)
            wait_for(25, 255)
            assert unshared()
            if 'OK' not in run('emu', 'redir', 'add', f'udp:{incoming}:{port}'):
                raise RuntimeError('Emulator UDP redirection failed')
            redirected = True
            source.sendto(sectors(0, dream)+b'\0', dest)
            time.sleep(.2)
            wait_for(25, 255)
            if dream:
                source.sendto(bytes.fromhex('fc050130010cff'), dest)
                assert source.recv(300) == bytes.fromhex('fc060111010c0157')
                print('DreamScreen subscription reply verified', flush=True)
            sent = []
            stop = threading.Event()

            def stream():
                while not stop.is_set():
                    tick = len(sent)
                    packet = sectors(tick, dream)
                    if not dream and tick >= 30:
                        packet = bytes([2, 1]) + bytes(v for i in range(96)
                            for v in (25 + i, 55 + tick % 122, 157 - i))
                    source.sendto(packet, dest)
                    sent.append(time.monotonic())
                    stop.wait(.031)

            worker = threading.Thread(target=stream)
            worker.start()
            try:
                wait_for(24, 150)
                time.sleep(1.4)
                steady = status()
                assert steady['priority'] == 150 and steady['androidCapture'] == 24
                print('Before preview', steady['priority'], steady['androidCapture'], steady.get('input', {}).get('processed'),
                      steady['twinkly'].get('state'), steady['twinkly'].get('sent'), len(sent), flush=True)
                picture = call('current-state', 'twinkly', instance=0)
                assert len(base64.b64decode(picture.get('pixels', ''))) == 1620
                call('ledcolors', 'imagestream-start', fps=30, generation=1, overlay='sampling')
                jpeg = meta = 0
                codes = {}
                begin = time.monotonic()
                while time.monotonic()-begin < 2:
                    msg = ws.recv()
                    if isinstance(msg, bytes):
                        assert msg.startswith(b'\xff\xd8')
                        jpeg += 1
                    else:
                        data = json.loads(msg)
                        if data.get('command') == 'ledcolors-preview-update':
                            code = data['result'].get('androidCapture')
                            assert code == 24
                            assert data['result']['sampling']['width'] == 32 and data['result']['sampling']['height'] == 18
                            if not meta:
                                print('Capture', data['result']['capture'], 'width', data['result'].get('sampling', {}).get('width'),
                                      'height', data['result'].get('sampling', {}).get('height'), flush=True)
                            codes[code] = codes.get(code, 0) + 1
                            meta += 1
                call('ledcolors', 'imagestream-stop')
                print('Preview sources', codes, 'JPEGs', jpeg, 'sent', len(sent), flush=True)
                assert jpeg > 5 and meta >= jpeg
                assert codes == {24: meta}
                active = wait_for(24, 150)
                print('After preview', active['priority'], active['androidCapture'], active.get('input', {}).get('processed'),
                      active['twinkly'].get('state'), active['twinkly'].get('sent'), len(sent), flush=True)
                assert active['output']['sent'] > 20 and active['twinkly']['sent'] > 10
                assert len(base64.b64decode(call('current-state', 'twinkly', instance=0)['pixels'])) == 1620
                print(port, 'input packets', len(sent), 'JPEGs', jpeg, 'DDP sent', active['output']['sent'],
                      'tree sent', active['twinkly']['sent'], 'source 24, priority 150', flush=True)
            finally:
                stop.set()
                worker.join()
            wait_for(25, 255, 2)
            elapsed = time.monotonic()-sent[-1]
            time.sleep(.65)
            quiet = status()
            time.sleep(.45)
            assert server.mode == 'off' and status()['output']['sent'] == quiet['output']['sent']
            assert 'pixels' not in call('current-state', 'twinkly', instance=0)
            count = 0
            while True:
                try:
                    packet = tree.recv(2048)
                except BlockingIOError:
                    break
                assert packet[:11] == b'\x0312345678\0\0' and packet[11] == count % 2
                assert len(packet) == (912 if count % 2 == 0 else 732) and max(packet[12:]) <= 51
                count += 1
            assert count > 20 and count % 2 == 0
            print('Tree frames received', count//2, 'idle after', round(elapsed, 3), 's, source 25, priority 255')
            for tick in range(15):
                source.sendto(sectors(tick, dream), dest)
                time.sleep(.035)
            wait_for(24, 150)
            if not dream:
                source.sendto(bytes([2, 0]), dest)
            wait_for(25, 255, 2)
            assert unshared()
            print('Recovered on fresh colors and stopped again with no projection')
    finally:
        try:
            if original is not None:
                call('config', 'setconfig', config=original)
                assert call('config', 'getconfig') == original
        finally:
            if ws:
                ws.close()
            if server:
                server.shutdown()
                server.server_close()
            sh('am', 'force-stop', PACKAGE)
            sh('run-as', PACKAGE, 'rm', '-f', 'no_backup/edge.input')
            if redirected:
                run('emu', 'redir', 'del', f'udp:{incoming}')
            if tcp:
                run('forward', '--remove', 'tcp:'+tcp)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--adb', default='adb')
    parser.add_argument('--serial', required=True)
    parser.add_argument('--dream', action='store_true')
    args = parser.parse_args()
    check(args.adb, args.serial, getpass.getpass('Emulator password: '), args.dream)
