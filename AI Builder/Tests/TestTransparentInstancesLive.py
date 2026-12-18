"""Use an existing Default window. Verify transparent instancing in a separated mixed grid."""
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
    parser.add_argument('--museum',action='store_true',help='Test 900 seeded small diamonds in Museum')
    args=parser.parse_args()
    out=args.output.resolve()
    if out.is_relative_to(ROOT) or out.exists():
        parser.error('Choose a new external output directory')
    status=live.select_endpoint(args.pid)
    if args.museum:
        if status['busy'] or status['scene']!='Museum' or status['width']<status['height']:
            parser.error('Requires an idle landscape Museum window')
        profile=dict(scene='Museum',settings_base='current',pause_simulation=True,require_stable_image=False,
            camera=dict(position=[0,36,.5],yaw=-90,pitch=-89,fov=60),
            temporary_generator=dict(type='museum.diamond-generator',position=[0,2,0],size=[36,.72,36],
                count=900,seed=741095,options=dict(smallDiamond=True,randomizeMaterial=True)),
            sample_frames=150,warmup_frames=35,warmup_seconds=1,timeout_seconds=180,
            variants=[dict(name=f'run{i}',settings=dict(ray_tracing=False)) for i in range(3)])
        out.mkdir(parents=True)
        path=out/'museum.json'
        path.write_text(json.dumps(profile),encoding='utf8')
        before=[o['id'] for o in live.inspect_scene(args.pid)['snapshot']['objects']]
        if live.run_profile(path,out/'capture',args.pid):raise RuntimeError('Museum capture failed')
        if before!=[o['id'] for o in live.inspect_scene(args.pid)['snapshot']['objects']]:
            raise RuntimeError('Temporary generator changed scene membership')
        report=json.loads((out/'capture/result.json').read_text(encoding='utf8'))
        for v in report['variants']:
            if v['transparent_batch']!={'instances':900,'batches':1}:
                raise RuntimeError(f"Unexpected diamond batch: {v['transparent_batch']}")
            print('PASS',v['name'],v['draw_calls'],v['transparent_batch'],v['timings']['frame'])
        return
    if status['busy'] or status['scene']!='Default' or status['width']<status['height']:
        parser.error('Requires an idle landscape Default window')
    items=[]
    for i in range(100):
        name,y=('大钻石',.598) if i%2==0 else ('小钻石',.325)
        items.append(dict(name=name,position=[(i%10-4.5)*2.4,y,(i//10-4.5)*2.4]))
    profile=dict(scene='Default',settings_base='defaults',pause_simulation=True,
                 camera=dict(position=[0,25,.5],yaw=-90,pitch=-88.8,fov=60),
                 require_stable_image=False,warmup_frames=25,warmup_seconds=1,
                 sample_frames=120,timeout_seconds=180,temporary_prefabs=items,
                 variants=[dict(name='mixed',settings=dict(ray_tracing=False))])
    out.mkdir(parents=True)
    path=out/'grid.json'
    path.write_text(json.dumps(profile),encoding='utf8')
    if live.run_profile(path,out/'capture',args.pid):
        raise RuntimeError('Live capture failed')
    report=json.loads((out/'capture/result.json').read_text(encoding='utf8'))
    for v in report['variants']:
        if v['decals']!={'instances':len(items),'draws':1}:
            raise RuntimeError(f"Expected 100 decals in one draw: {v['decals']}")
        if v['transparent_batch']!={'instances':100,'batches':2}:
            raise RuntimeError(f"Expected one batch per mesh: {v['transparent_batch']}")
        print('PASS',v['transparent_batch'],v['name'],v['decals'],v['timings']['frame'])


if __name__=='__main__':
    main()
