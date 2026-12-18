'''Exercise common material attributes in the current Museum window, without saving.'''
import argparse
import json
from pathlib import Path
import random
import statistics
import sys

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'UtilitiesTools'))
import LiveProbe as live


def profile(shape):
    angle=shape=='Sphere'
    rng=random.Random(741095)
    items=[dict(name=shape,position=[(i%40-19.5)*1.25,2,(i//40-12)*1.25],
                pbr=[round(rng.uniform(.07,1),5) for _ in range(3)]+[round(rng.uniform(.045,1),5),round(rng.random(),5)]) for i in range(1000)]
    p=dict(scene='Museum',settings_base='current',pause_simulation=True,require_stable_image=False,
    camera=dict(position=[0,32,19],yaw=-90,pitch=-61,fov=60) if not angle else dict(position=[0,35,.5],yaw=-90,pitch=-89,fov=60),
    temporary_prefabs=items,sample_frames=120,warmup_frames=35,warmup_seconds=1,timeout_seconds=180,
    variants=[dict(name=f'run{i}',settings=dict(ray_tracing=False)) for i in range(3)])
    return p


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--pid',type=int,required=True)
    parser.add_argument('--output',type=Path,required=True)
    args=parser.parse_args()
    out=args.output.resolve()
    if out.is_relative_to(ROOT) or out.exists():
        parser.error('Choose a new directory outside the project')
    status=live.select_endpoint(args.pid)
    if status['busy'] or status['scene']!='Museum' or status['width']*9<status['height']*14:
        parser.error('Requires Museum, idle, landscape aspect >= 14:9')
    before=[o['id'] for o in live.inspect_scene(args.pid)['snapshot']['objects']]
    out.mkdir(parents=True)
    for shape in ('Cube','Sphere'):
        path=out/(shape+'.json')
        path.write_text(json.dumps(profile(shape)),encoding='utf8')
        if live.run_profile(path,out/shape,args.pid):
            raise RuntimeError('Capture failed')
        if [o['id'] for o in live.inspect_scene(args.pid)['snapshot']['objects']]!=before:
            raise RuntimeError('Objects changed during test')
        vs=json.loads((out/shape/'result.json').read_text(encoding='utf8'))['variants']
        for v in vs:
            for key in ('Lit','AODepth'):
                stats=v['pass_draws'].get(key)
                if (key=='Lit' or stats) and (not stats or stats['instances']<1000):
                    raise RuntimeError(f'Expected 1000 visible instances in {key}: {stats}')
        print('PASS',shape,vs[0]['draw_calls'],vs[0]['pass_draws']['Lit'],
              round(1000/statistics.mean(v['timings']['frame']['mean_ms'] for v in vs),2),'FPS',flush=True)


if __name__=='__main__':
    main()
