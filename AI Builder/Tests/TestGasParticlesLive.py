"""Use the running GasTest host. No window creation, no scene-file changes."""
from pathlib import Path
import argparse
import json
import sys
import time

sys.path.insert(0,str(Path(__file__).resolve().parents[2]/'UtilitiesTools'))
import LiveProbe as live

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
    args=ap.parse_args()
    run(args.pid,args.output)
