"""Run only against the TWINKLY_LOOPBACK_TEST executable and a local HTTP/UDP tree."""
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import base64
import json
import os
import socket
import subprocess
import sys
import tempfile
import threading
import time
import unittest
import urllib.error
import urllib.request

identity = '02:00:00:00:00:41'
rgb = bytes.fromhex('ff0000')*48 + bytes.fromhex('0000ff')*48
frame = rgb*54
token = base64.b64encode(b'12345678').decode()


def fixture(port):
    """Expose a synthetic 540-pixel controller on host loopback only."""
    s = ThreadingHTTPServer(('127.0.0.1', port), Fake)
    s.mode, s.layout, s.sync, s.version, s.stride = 'movie', 540, 'none', '2.9.1', 3
    s.calls, s.transitions, s.delay = [], [], 0
    s.missed, s.mode_reads = set(), 0
    s.expired = set()
    s.denied = set()
    s.token, s.rotate = token, False
    threading.Thread(target=s.serve_forever, args=(.025,), daemon=True).start()
    return s


class Fake(BaseHTTPRequestHandler):
    def respond(self, obj):
        raw = json.dumps(dict(code=1000, **obj)).encode()
        self.send_response(200)
        self.send_header('Content-Length', str(len(raw)))
        self.send_header('Content-Type', 'application/json')
        self.end_headers()
        self.wfile.write(raw)

    def log_message(self, *args):
        pass

    def do_GET(self):
        t = self.server
        path = self.path.removeprefix('/xled/v1/')
        t.calls.append(path)
        if path == 'gestalt':
            return self.respond(dict(mac=identity, product_name='Twinkly', fw_family='L',
                                     led_profile='RGBW' if t.stride == 4 else 'RGB',
                                     bytes_per_led=t.stride, number_of_led=540, frame_rate=14.91))
        if path == 'fw/version':
            return self.respond(dict(version=t.version))
        if self.headers.get('X-Auth-Token') != t.token:
            return self.send_error(401)
        if path == 'led/layout/full':
            coords = [dict(x=i%30, y=i//30, z=0) for i in range(t.layout)]
            return self.respond(dict(source='3d', synthesized=False, coordinates=coords))
        if path == 'led/movie/config':
            return self.respond(dict(sync={'mode': t.sync}))
        if path == 'led/mode':
            t.mode_reads += 1
            if t.mode_reads in t.denied:
                return self.send_error(403)
            if t.mode_reads in t.expired:
                return self.send_error(401)
            if t.mode_reads in t.missed:
                return self.send_error(503)
            if t.delay and t.transitions == ['rt', 'movie']:
                t.delay -= 1
                return self.respond(dict(mode='movie', id=3, unique_id='previous'))
            return self.respond(dict(mode=t.mode, id=5, unique_id='animation'))
        return self.send_error(404)

    def do_POST(self):
        obj = json.loads(self.rfile.read(int(self.headers['Content-Length'])))
        t = self.server
        t.calls.append(self.path)
        if self.path == '/xled/v1/login' and len(base64.b64decode(obj['challenge'])) == 32:
            if t.rotate:
                t.token = base64.b64encode(os.urandom(8)).decode()
            return self.respond({'authentication_token':t.token, 'challenge-response':'example'})
        if self.headers.get('X-Auth-Token') != t.token:
            return self.send_error(401)
        if self.path == '/xled/v1/verify' and obj == {'challenge-response':'example'}:
            return self.respond({})
        if self.path == '/xled/v1/led/mode':
            t.mode = obj['mode']
            t.transitions.append(t.mode)
            return self.respond({})
        return self.send_error(400)


class TreeTests(unittest.TestCase):
    def setUp(self):
        self.server = s = fixture(17776)
        self.addCleanup(s.server_close)
        self.addCleanup(s.shutdown)
        self.udp = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.udp.bind(('127.0.0.1',17777))
        self.addCleanup(self.udp.close)
        self.udp.settimeout(.04)

    def run_frames(self, style='Cinematic', mac=identity, count=24, image=frame, idle=0, manual=False,
                   flags='', fps=30):
        args=[program,'127.0.0.1',mac,style,'25',str(fps)]
        if flags:
            args.append(flags)
        with tempfile.TemporaryFile() as log, subprocess.Popen(args,stdin=subprocess.PIPE,stdout=log) as proc:
            for i in range(count):
                if manual and i == 16:
                    self.server.mode='color'
                proc.stdin.write(image)
                proc.stdin.flush()
                time.sleep(.04)
            if idle:
                time.sleep(idle)
                self.assertEqual(self.server.mode,'off' if 'off' in flags else 'movie')
            proc.stdin.close()
            proc.wait(timeout=6)
            self.assertEqual(proc.returncode,0)
            log.seek(0)
            self.results = [json.loads(x) for x in log]
        frames=[]
        while True:
            try:
                data=self.udp.recv(65535)
            except socket.timeout:
                break
            self.assertEqual(data[:11], b'\x0312345678\0\0')
            if data[11]==0:
                frames.append(b'')
            self.assertEqual(data[11]*900,len(frames[-1]))
            self.assertLessEqual(len(data),912)
            frames[-1]+=data[12:]
        for data in frames:
            self.assertEqual(len(data),540*self.server.stride)
            self.assertLessEqual(max(data),64)
        return frames

    def test_tree_rate_and_restoration(self):
        result=self.run_frames()
        self.assertGreater(len(result),5)
        self.assertLessEqual(len(result),15)
        self.assertEqual(self.results[-1]['fpsLimit'],14)
        self.assertTrue(self.results[-1]['mapped'])
        self.assertEqual(self.server.transitions,['rt','movie'])
        self.assertEqual(self.results[-1]['errors'],0)
        self.assertGreater(result[-1][0],result[-1][2])
        self.assertLess(result[-1][-3],result[-1][-1])

    def test_spatial(self):
        result=self.run_frames('Spatial')
        self.assertGreater(result[-1][0],60)
        self.assertEqual(result[-1][2],0)
        self.assertGreater(result[-1][-1],60)
        self.assertEqual(result[-1][-3],0)

    def test_festive_rgbw(self):
        self.server.stride=4
        result=self.run_frames('Festive',image=b'\xff'*len(frame))
        self.assertGreater(len(set(result[-1][::4])),1)
        self.assertTrue(all(max(result[-1][i::4])==0 for i in (1,2,3)))

    def test_mirror_spatial(self):
        result=self.run_frames('Spatial',flags='mirror')
        self.assertTrue(self.results[-1]['mirrored'])
        self.assertGreater(result[-1][2],60)
        self.assertEqual(result[-1][0],0)
        self.assertGreater(result[-1][-3],60)
        self.assertEqual(result[-1][-1],0)

    def test_off_idle_and_shutdown(self):
        self.run_frames(count=10,idle=1.8,flags='off')
        self.assertEqual(self.server.transitions,['rt','off'])
        self.assertTrue(self.results[-1]['offOnIdle'])

    def test_off_manual_priority(self):
        self.run_frames(count=28,manual=True,flags='off')
        self.assertEqual(self.server.transitions,['rt'])
        self.assertEqual(self.server.mode,'color')

    def test_refresh_then_transient(self):
        self.server.expired={3}
        self.server.missed={4}
        self.run_frames(count=12,flags='off')
        self.assertEqual(self.server.transitions,['rt','off'])
        self.assertEqual(self.results[-1]['missedReads'],2)
        self.assertEqual(self.results[-1]['errors'],0)

    def test_stream_resume_after_second_expiry(self):
        self.server.expired={3,4}
        self.run_frames(count=300,flags='off',fps=4)
        states=[x['state'] for x in self.results]
        paused=states.index('Rechecking tree mode')
        self.assertIn('Streaming',states[paused+1:])
        self.assertEqual(self.results[-1]['renewals'],2)
        self.assertEqual(self.server.transitions,['rt','off'])
        self.assertEqual(self.results[-1]['errors'],0)

    def test_stream_resume_after_temporary_errors(self):
        self.server.missed={3,4,5}
        self.run_frames(count=115,fps=5)
        states=[x['state'] for x in self.results]
        self.assertIn('Streaming',states[states.index('Rechecking tree mode')+1:])
        self.assertEqual(self.server.transitions,['rt','movie'])
        self.assertEqual(self.server.calls.count('/xled/v1/login'),1)

    def test_forbidden_never_retries_login(self):
        self.server.denied={3}
        self.run_frames(count=75,flags='off')
        self.assertEqual(self.server.calls.count('/xled/v1/login'),1)
        self.assertEqual(self.server.transitions,['rt'])
        self.assertEqual(self.results[-1]['state'],'Check tree mode')

    def test_delayed_movie_restore(self):
        self.server.delay=2
        self.run_frames(count=11)
        self.assertEqual(self.server.delay,0)
        self.assertEqual(self.server.transitions,['rt','movie'])
        self.assertEqual(self.results[-1]['errors'],0)
        self.assertEqual(self.results[-1]['state'],'Waiting for picture')

    def test_persistent_movie_mismatch(self):
        self.server.delay=8
        self.run_frames(count=11)
        self.assertEqual(self.server.transitions,['rt','movie'])
        self.assertEqual(self.results[-1]['errors'],1)
        self.assertEqual(self.results[-1]['state'],'Check tree mode after disconnect')

    def test_lost_reads_before_and_after_restore(self):
        self.server.missed = {3, 4, 6, 7}
        self.run_frames(count=12)
        self.assertEqual(self.server.transitions, ['rt', 'movie'])
        self.assertEqual(self.results[-1]['missedReads'], 4)
        self.assertEqual(self.results[-1]['lastError'], 'HTTP 503')
        self.assertEqual(self.results[-1]['errors'], 0)

    def test_unauthorized_refresh_before_restore(self):
        self.server.expired = {3}
        self.run_frames(count=12)
        self.assertEqual(self.server.transitions, ['rt', 'movie'])
        self.assertEqual(self.server.calls.count('/xled/v1/login'), 2)
        self.assertEqual(self.results[-1]['renewals'], 1)
        self.assertEqual(self.results[-1]['errors'], 0)

    def test_repeated_rejection_stops(self):
        self.server.expired = {3, 4}
        self.run_frames(count=12)
        self.assertEqual(self.server.calls.count('/xled/v1/login'), 2)
        self.assertEqual(self.server.transitions, ['rt'])
        self.assertEqual(self.results[-1]['errors'], 1)

    def test_manual_selection_during_refresh(self):
        self.server.expired = {3}
        self.run_frames(count=76, manual=True)
        self.assertEqual(self.server.transitions, ['rt'])
        self.assertEqual(self.server.mode, 'color')
        self.assertEqual(self.results[-1]['renewals'], 1)

    def test_realtime_poll_recovers(self):
        self.server.missed = {3}
        self.assertGreater(len(self.run_frames(count=78)), 34)
        self.assertEqual(self.server.transitions, ['rt', 'movie'])
        self.assertEqual(self.results[-1]['missedReads'], 1)
        self.assertEqual(self.results[-1]['errors'], 0)
        self.assertEqual(self.server.calls.count('/xled/v1/login'), 1)

    def test_unknown_ownership_never_writes(self):
        self.server.missed = {3, 4, 5}
        self.run_frames(count=10)
        self.assertEqual(self.server.transitions, ['rt'])
        self.assertEqual(self.results[-1]['state'], 'Check tree mode after disconnect')
        self.assertEqual(self.results[-1]['errors'], 1)

    def run_phases(self, *phases, before=None):
        """Alternate (frames, pause seconds). before(i) runs ahead of phase i."""
        args = [program, '127.0.0.1', identity, 'Cinematic', '25', '14', 'off']
        with tempfile.TemporaryFile() as log, subprocess.Popen(args, stdin=subprocess.PIPE, stdout=log) as proc:
            for i, (count, pause) in enumerate(phases):
                if before:
                    before(i)
                for _ in range(count):
                    proc.stdin.write(frame)
                    proc.stdin.flush()
                    time.sleep(.04)
                time.sleep(pause)
            proc.stdin.close()
            proc.wait(timeout=8)
            log.seek(0)
            self.results = [json.loads(x) for x in log]
        return [x['state'] for x in self.results]

    def test_streams_again_after_unconfirmed_handoff(self):
        # All reads fail while the picture stops. The tree stays in realtime mode.
        self.server.missed = {3, 4, 5}
        states = self.run_phases((10, 2), (170, 0))
        self.assertIn('Check tree mode after disconnect', states)
        self.assertEqual(states[-2], 'Streaming')
        self.assertEqual(self.server.transitions, ['rt', 'off'])

    def test_finishes_handoff_without_picture(self):
        self.server.missed = {3, 4, 5}
        self.run_phases((10, 8))
        self.assertEqual(self.server.transitions, ['rt', 'off'])
        self.assertEqual(self.server.mode, 'off')

    def test_streams_again_after_power_cycle(self):
        # The tree is unreachable for several polls and then returns in movie mode.
        def cycle(i):
            if i == 1:
                self.server.missed = set(range(self.server.mode_reads+1, self.server.mode_reads+13))
                self.server.mode = 'movie'
        states = self.run_phases((20, 0), (330, 0), before=cycle)
        self.assertGreaterEqual(self.results[-1]['errors'], 1)
        self.assertEqual(states[-2], 'Streaming')
        self.assertEqual(self.server.transitions, ['rt', 'rt', 'off'])

    def test_other_sender_keeps_tree_until_done(self):
        self.server.mode = 'rt'
        def release(i):
            if i == 1:
                self.assertEqual(self.server.transitions, [])
                self.server.mode = 'movie'
        self.assertEqual(self.run_phases((100, 0), (190, 0), before=release)[-2], 'Streaming')
        self.assertEqual(self.server.transitions, ['rt', 'off'])

    def test_shares_tree_with_a_polling_client(self):
        # A real tree accepts one login at a time. Another client polls it and
        # logs in again whenever its own token has been replaced.
        self.server.rotate = True
        stop, valid = threading.Event(), []

        def receive():
            while not stop.is_set():
                try:
                    data = self.udp.recv(65535)
                except socket.timeout:
                    continue
                if data[1:9] == base64.b64decode(self.server.token):
                    valid.append(time.monotonic())

        def ask(path, own, body=None):
            request = urllib.request.Request('http://127.0.0.1:17776/xled/v1/'+path, body, {'X-Auth-Token': own})
            return json.load(urllib.request.urlopen(request, timeout=2))

        def poll():
            own = ''
            challenge = json.dumps({'challenge': base64.b64encode(bytes(32)).decode()}).encode()
            pause = 5
            while not stop.wait(pause):
                pause = 15
                for _ in range(12):
                    try:
                        ask('led/mode', own)
                    except urllib.error.HTTPError:
                        own = ask('login', own, challenge)['authentication_token']
                    time.sleep(.15)

        threads = [threading.Thread(target=x) for x in (receive, poll)]
        for t in threads:
            t.start()
        self.run_phases((700, 0))
        stop.set()
        for t in threads:
            t.join()
        pauses = [(a-valid[0], b-a) for a, b in zip(valid, valid[1:]) if b-a > .4]
        print('pauses', [f'{length:.2f} s at {at:.0f} s' for at, length in pauses], file=sys.stderr)
        # The driver checks its login every 2.5 s until the first takeover and
        # twice a second after it.
        self.assertLess(max(length for at, length in pauses if at < 10), 3.5)
        self.assertLess(max(length for at, length in pauses if at >= 10), 1.8)
        self.assertEqual(self.server.transitions, ['rt', 'off'])

    def test_busy_tree_unchanged(self):
        self.server.mode = 'rt'
        self.assertEqual(self.run_frames(count=8), [])
        self.assertEqual(self.server.transitions, [])

    def test_off_restore(self):
        self.server.mode = 'off'
        self.run_frames(count=10)
        self.assertEqual(self.server.transitions, ['rt', 'off'])

    def test_pause(self):
        self.run_frames(count=10,idle=1.8)
        self.assertEqual(self.server.transitions,['rt','movie'])

    def test_manual_change(self):
        self.run_frames(count=73,manual=True)
        self.assertEqual(self.server.transitions,['rt'])
        self.assertEqual(self.server.mode,'color')

    def test_device_mismatch(self):
        self.assertEqual(self.run_frames(mac='02:00:00:00:00:42',count=7),[])
        self.assertEqual(self.server.calls,['gestalt'])

    def test_group_rejected(self):
        self.server.sync='master'
        self.assertEqual(self.run_frames(count=7),[])
        self.assertEqual(self.server.transitions,[])

    def test_unknown_firmware(self):
        self.server.version='2.4.6'
        self.assertEqual(self.run_frames(count=7),[])
        self.assertNotIn('/xled/v1/login',self.server.calls)

    def test_bad_layout_falls_back(self):
        self.server.layout=537
        result=self.run_frames('Spatial',count=10)
        self.assertFalse(self.results[-1]['mapped'])
        self.assertEqual(len(set(zip(result[-1][0::3],result[-1][1::3],result[-1][2::3]))),1)

    def test_blank_scene(self):
        result=self.run_frames('Festive',image=bytes(len(frame)),count=9)
        self.assertFalse(any(result[-1]))

if __name__=='__main__':
    program = sys.argv.pop(1)
    unittest.main()
