"""Watch dev24 on an isolated, file-output Android 14 emulator. No media or settings are read back."""
import argparse
import getpass
import itertools
import re
import subprocess
import time
import websocket

from benchmark import request


def watch(adb, serial, password, seconds=75):
    if not re.fullmatch('emulator-[0-9]+', serial):
        raise ValueError('Use a disposable Android 14 emulator')
    target = [adb, '-s', serial]

    def run(*args):
        return subprocess.check_output(target + list(args), text=True, timeout=12).strip()

    if run('shell','getprop','ro.kernel.qemu')!='1' or run('shell','getprop','ro.build.version.sdk')!='34':
        raise ValueError('An API 34 emulator is required')
    port=run('forward','tcp:0','tcp:8090')
    ws=None
    try:
        ws=websocket.create_connection('ws://127.0.0.1:'+port+'/',timeout=6,suppress_origin=True)
        seq=itertools.count(1)
        request(ws,seq,'authorize','login',password=password)
        cfg=request(ws,seq,'config','getconfig')
        if cfg['device']['type']!='file' or cfg['device'].get('twinklyEnabled'):
            raise ValueError('Select the isolated file output first')
        start=time.monotonic()
        old=None
        states=[]
        first=last=None
        samples=0
        print('Play the local Afterglow MP4 in Auto with active emulator sharing.',flush=True)
        while time.monotonic()-start<seconds:
            state=request(ws,seq,'current-state','ambilight',instance=0,poll='off')
            tag=state.get('androidCapture')
            if state.get('output',{}).get('sent') or state.get('twinkly',{}).get('sent'):
                raise RuntimeError('Unexpected network submission')
            if tag!=old:
                print(round(time.monotonic()-start,2),'s, input',tag,'priority',state['priority'],flush=True)
                states.append(tag)
                old=tag
            if tag==23 and state['priority']==150:
                processed=state.get('input',{}).get('processed',0)
                samples+=1
                if first is None:
                    first=processed
                last=processed
            if samples>=15 and last-first>20 and tag==1 and state['priority']==150:
                print('Zone observations',samples,'mapped count delta across interval',last-first,flush=True)
                print('Projection resumed with file output and no reported network LED submissions.',flush=True)
                return
            time.sleep(.2)
        raise RuntimeError(('Missing sustained zone input or return to projection',states[:20],samples))
    finally:
        if ws is not None:
            ws.close()
        run('forward','--remove','tcp:'+port)


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--adb',default='adb')
    parser.add_argument('--serial',required=True)
    options=parser.parse_args()
    watch(options.adb,options.serial,getpass.getpass('Test emulator password: '))
