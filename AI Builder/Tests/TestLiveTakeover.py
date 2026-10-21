"""Manual live-engine integration: cancellation and partial-edit rollback.

Requires the user's current window to be in GITestRoom. Never launches an engine.
Run with --pid PID --output NEW_DIRECTORY; the regular offline suite does not run it.
"""
from pathlib import Path
import argparse
import json
import os
import subprocess
import sys
import time

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'UtilitiesTools'))
import LiveProbe


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--pid',type=int,required=True)
    parser.add_argument('--output',type=Path,required=True)
    args=parser.parse_args();out=args.output.resolve();out.mkdir(parents=True,exist_ok=False)
    initial=LiveProbe.inspect_scene(args.pid)['snapshot']
    profile=LiveProbe.read_json(ROOT/'AI Builder/Profiles/ssr-room.json')
    if initial['scene']!=profile['scene']:raise ValueError('Rollback identity check requires GITestRoom already active')
    endpoint=Path(LiveProbe.select_endpoint(args.pid)['endpoint'])
    def assert_restored():
        deadline=time.monotonic()+3
        while time.monotonic()<deadline:
            status=LiveProbe.read_json(endpoint/'status.json')
            if not status['busy'] and not status['takeover']:
                current=LiveProbe.inspect_scene(args.pid)['snapshot']
                if current['camera']==initial['camera'] and current['objects']==initial['objects']:
                    return True
            time.sleep(.05)
        raise AssertionError('Camera/material identity or takeover state was not restored')
    def command(config,destination):
        return [sys.executable,str(ROOT/'UtilitiesTools/AIBuilder.py'),'live','--pid',str(args.pid),'--profile',str(config),'--report-dir',str(destination)]
    flags=subprocess.CREATE_NO_WINDOW if os.name=='nt' else 0
    slow=json.loads(json.dumps(profile));slow['warmup_seconds']=5;slow['timeout_seconds']=15
    config=out/'cancel-profile.json';LiveProbe.atomic_json(config,slow)
    with (out/'cancel.log').open('w',encoding='utf-8') as log:
        child=subprocess.Popen(command(config,out/'cancel'),cwd=ROOT,stdout=log,stderr=subprocess.STDOUT,creationflags=flags)
        seen=False;deadline=time.monotonic()+10
        while time.monotonic()<deadline and child.poll() is None:
            status=LiveProbe.read_json(endpoint/'status.json')
            if status['busy'] and status['takeover'] and (endpoint/'runs'/status['id']/'takeover.ppm').is_file():
                seen=True;LiveProbe.atomic_json(endpoint/'request.json',dict(command='cancel',id=status['id'],session=status['session']));break
            time.sleep(.05)
        code=child.wait(timeout=30)
    if not seen or code==0 or 'Cancelled by client' not in (out/'cancel.log').read_text(encoding='utf-8'):
        raise AssertionError('Expected visible control followed by explicit cancellation failure')
    assert_restored()
    bad=json.loads(json.dumps(profile));bad['objects'].append(dict(name='__AI_missing_object__',material={'roughness':.5}))
    config=out/'failure-profile.json';LiveProbe.atomic_json(config,bad)
    with (out/'failure.log').open('w',encoding='utf-8') as log:
        failure=subprocess.run(command(config,out/'failure'),cwd=ROOT,stdout=log,stderr=subprocess.STDOUT,creationflags=flags,timeout=30)
    if failure.returncode==0 or 'Material target not found' not in (out/'failure.log').read_text(encoding='utf-8'):
        raise AssertionError('Expected partial-edit failure')
    assert_restored()
    LiveProbe.atomic_json(out/'result.json',dict(status='passed',takeover_observed=True,cancellation_restored=True,partial_edit_failure_restored=True,engine_pid=args.pid))
    print('PASS visible takeover, cancellation, partial material rollback, camera identity and idle-state restoration')


if __name__=='__main__':main()
