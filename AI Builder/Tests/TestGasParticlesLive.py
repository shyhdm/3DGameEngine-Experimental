"""Use the running GasTest host. No window creation, no scene-file changes."""
from pathlib import Path
import argparse
import json
import sys
import time

sys.path.insert(0,str(Path(__file__).resolve().parents[2]/'UtilitiesTools'))
import LiveProbe as live

def jets(pid,output):
    output.mkdir(parents=True,exist_ok=False)
    for radius in (.199,.1,.03):
        for solid in (True,False):
            for side in (-5,5):
                for verify in ([False,True] if radius==.199 else [False]):
                    ep=live.select_endpoint(pid)
                    if ep['scene']!='GasTest' or ep['busy']:
                        raise RuntimeError('Need idle GasTest window')
                    name=('s' if solid else 'w')+('f' if side<0 else 'm')+str(round(radius*1000))+('v' if verify else '')
                    profile=dict(scene='GasTest',settings_base='current',
                                 camera=dict(position=[side,2.35,5.5],yaw=-90,pitch=0,fov=60),
                                 pause_simulation=False,require_stable_image=False,warmup_frames=20,
                                 warmup_seconds=.1,sample_frames=230,timeout_seconds=90,
                                 particle_test='gasjet',jet=dict(solid=solid,radius=radius,verify=verify),
                                 variants=[dict(name=name,settings=dict(ray_tracing=False))])
                    p=output/(name+'.json')
                    p.write_text(json.dumps(profile),encoding='utf8')
                    if live.run_profile(p,output/name,pid):
                        raise RuntimeError(name)
                    v=json.loads((output/name/'result.json').read_text('utf8'))['variants'][0]
                    assert v['jet']['count'] and abs(v['jet']['radius']-radius)<1e-5
                    rows=[x['flow'] for x in v['fluid_trace'] if x['tick']>=20 and x.get('flow')]
                    assert rows and any(x['impulse']>0 for x in rows)
                    if verify:
                        assert any(x['checks']>0 and x['max_change']>0 for x in rows)
                    print(name,v['timings']['frame'],max(x['impulse'] for x in rows))
                    time.sleep(.65)

def run(pid,output):
    output.mkdir(parents=True,exist_ok=False)
    for mode in ('gasboth','gasswap','gasfar','gasverify'):
        endpoint=live.select_endpoint(pid)
        if endpoint['busy'] or endpoint['scene']!='GasTest':
            raise RuntimeError('Need an idle GasTest window')
        profile=dict(scene='GasTest',settings_base='current',camera=endpoint['camera'],
                     pause_simulation=False,require_stable_image=False,warmup_frames=24,
                     warmup_seconds=.12,sample_frames=320,timeout_seconds=100,
                     particle_test=mode,variants=[dict(name=mode,settings=dict(ray_tracing=False))])
        p=output/(mode+'.json')
        p.write_text(json.dumps(profile),encoding='utf8')
        if live.run_profile(p,output/mode,pid):
            raise RuntimeError(mode)
        result=json.loads((output/mode/'result.json').read_text('utf8'))['variants'][0]
        for name in ('particles.fluid','particles.solid'):
            assert result['particles'][name]['count']==4000
        data=[r['flow'] for r in result['fluid_trace'] if r.get('flow')]
        assert data
        if mode!='gasfar':
            assert any(r['impulse']>0 and r['wind']>0 for r in data)
        if mode=='gasverify':
            assert any(r['checks']>0 and r['max_change']>0 for r in data)
        print(mode,result['timings']['frame'],max(r['impulse'] for r in data))
        time.sleep(1)

if __name__=='__main__':
    ap=argparse.ArgumentParser()
    ap.add_argument('--pid',required=True,type=int)
    ap.add_argument('--output',required=True,type=Path)
    ap.add_argument('--jets',action='store_true')
    args=ap.parse_args()
    (jets if args.jets else run)(args.pid,args.output)
