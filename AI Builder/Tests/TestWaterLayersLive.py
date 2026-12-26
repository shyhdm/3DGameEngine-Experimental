"""Capture paired water depths in the running GasTest for visual review."""
from pathlib import Path
import argparse
import json
import sys
import time

sys.path.insert(0,str(Path(__file__).resolve().parents[2]/'UtilitiesTools'))
import LiveProbe as live

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--pid',required=True,type=int)
    parser.add_argument('--output',required=True,type=Path)
    args=parser.parse_args()
    out=args.output
    out.mkdir(parents=True,exist_ok=False)
    for m in ['fireNear','fireFar','smokeNear','smokeFar','glassNear','glassFar','jet']:
        x=5 if 'smoke' in m else 0 if 'glass' in m else -5
        ep=live.select_endpoint(args.pid)
        assert ep['scene']=='GasTest' and not ep['busy'] and ep['width']==1440,ep
        p=out/(m+'.json')
        prof=dict(scene='GasTest',settings_base='current',camera=dict(position=[x,1.8,7],yaw=-90,pitch=0,fov=49),pause_simulation=True,require_stable_image=False,warmup_frames=24,warmup_seconds=.16,sample_frames=70,timeout_seconds=80,particle_test='waternear' if 'Near' in m else 'waterfar',variants=[dict(name=m,settings=dict(ray_tracing=False))])
        if 'glass' in m:prof['preview_prefab']=dict(name='Cube',position=[0,1.8,0],scale=[1.5,1.5,1.0],rotation=[0,24,0],material='material.glass.clear')
        if 'jet' in m:prof.update(pause_simulation=False,particle_test='gasjet',jet=dict(radius=.199,solid=False,verify=False),sample_frames=140)
        p.write_text(json.dumps(prof),encoding='utf8')
        if live.run_profile(p,out/m,args.pid):raise RuntimeError(m)
        v=json.load(open(out/m/'result.json',encoding='utf8'))['variants'][0]
        print(m,v['timings']['frame'],flush=True)
        time.sleep(.35)

if __name__=="__main__":
    main()
