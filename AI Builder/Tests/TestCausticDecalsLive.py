"""Use an existing Default window. Check receiver depth reuse, fallback and instance counts."""
import argparse
import json
from pathlib import Path
import sys

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'UtilitiesTools'))
import LiveProbe as live


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--pid',type=int,required=True)
    parser.add_argument('--output',type=Path,required=True)
    args=parser.parse_args()
    out=args.output.resolve()
    if out.is_relative_to(ROOT) or out.exists():
        parser.error('Choose a new external output directory')
    status=live.select_endpoint(args.pid)
    if status['busy'] or status['scene']!='Default' or status['width']<status['height']:
        parser.error('Requires an idle landscape Default window')
    items=[]
    for i in range(100):
        name,y=('大钻石',.598) if i<9 else ('小钻石',.325) if i<93 else ('果冻',.52)
        items.append(dict(name=name,position=[(i%10-4.5)*2.35,y,(i//10-4.5)*2.35]))
    profile=dict(scene='Default',settings_base='defaults',pause_simulation=True,
                 camera=dict(position=[0,23,.5],yaw=-90,pitch=-88.8,fov=60),
                 require_stable_image=False,warmup_frames=25,warmup_seconds=.7,
                 sample_frames=120,timeout_seconds=180,temporary_prefabs=items,
                 variants=[dict(name='ao' if ao else 'depthOnly',settings=dict(ray_tracing=False,ao=ao))
                           for ao in (True,False)])
    out.mkdir(parents=True)
    path=out/'grid.json'
    path.write_text(json.dumps(profile),encoding='utf8')
    if live.run_profile(path,out/'capture',args.pid):
        raise RuntimeError('Live capture failed')
    report=json.loads((out/'capture/result.json').read_text(encoding='utf8'))
    for v in report['variants']:
        if v['decals']!={'instances':len(items),'draws':1}:
            raise RuntimeError(f"Expected 100 decals in one draw: {v['decals']}")
        print('PASS',v['name'],v['decals'],v['timings']['frame'])


if __name__=='__main__':
    main()
