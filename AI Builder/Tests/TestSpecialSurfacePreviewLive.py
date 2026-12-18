"""Capture the real prefab panel renderer and in-scene object in a running Default window."""
from pathlib import Path
import argparse, json, math, sys, time

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT/'UtilitiesTools'))
import LiveProbe as live

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--pid',required=True,type=int)
    parser.add_argument('--output',required=True,type=Path)
    parser.add_argument('--baseline',type=Path,help='Previous capture directory for exact PNG comparisons')
    args=parser.parse_args()
    out=args.output.resolve()
    if out.is_relative_to(ROOT):
        parser.error('Use a new external report directory')
    endpoint=live.select_endpoint(args.pid)
    if endpoint['scene']!='Default' or endpoint['busy']:
        parser.error('A free Default window is required')
    out.mkdir(parents=True,exist_ok=False)
    for tag,name,radius,bottom in [('large','大钻石',1.536,.598),('small','小钻石',.778,.325),('jelly','果冻',.88,.52),
                                    ('large_again','大钻石',1.536,.598)]:
        # Match the panel orbit and keep the test object clear of the default cube.
        distance=radius*3.3
        center=[3.5,bottom,0.]
        eye=[center[0]+math.cos(.3)*math.sin(.6)*distance,
             bottom+math.sin(.3)*distance,math.cos(.3)*math.cos(.6)*distance]
        profile=dict(scene='Default',settings_base='defaults',pause_simulation=True,
            preview_prefab=dict(name=name,position=center,panel=True),
            camera=dict(position=eye,yaw=-90-math.degrees(.6),pitch=-math.degrees(.3),fov=60),
            require_stable_image=False,warmup_frames=25,warmup_seconds=.65,sample_frames=32,
            timeout_seconds=180,variants=[dict(name=tag,settings=dict(ray_tracing=False))])
        path=out/(tag+'.json')
        path.write_text(json.dumps(profile),encoding='utf8')
        # A completed report may precede the next idle heartbeat.
        until=time.monotonic()+5
        while live.select_endpoint(args.pid)['busy']:
            if time.monotonic()>=until:
                raise RuntimeError('Engine did not return to idle between preview requests')
            time.sleep(.05)
        start=time.perf_counter()
        if live.run_profile(path,out/tag,args.pid):
            raise RuntimeError(name)
        total=time.perf_counter()-start
        report=json.loads((out/tag/'result.json').read_text(encoding='utf8'))
        timing=report['variants'][0]['preview_timing']
        if not 0<=timing['prepare_ms']<=timing['submitted_ms']<=timing['readback_complete_ms']:
            raise RuntimeError(f'Invalid preview timing {timing}')
        print(f'{tag} end-to-end {total:.3f}s, panel {timing}',flush=True)
        for image in ['0.png','0-panel.png']:
            assert (out/tag/image).stat().st_size>2048,image
            if args.baseline and (args.baseline/tag/image).read_bytes()!=(out/tag/image).read_bytes():
                raise RuntimeError(f'Image changed: {tag}/{image}')
        print(tag,'both images captured; compare shape, refraction and caustics visually',flush=True)
    if (out/'large/0-panel.png').read_bytes() != (out/'large_again/0-panel.png').read_bytes():
        raise RuntimeError('Diamond panel changed after switching to jelly and back')
    print('PASS repeat diamond preview after material changes')

if __name__=='__main__':
    main()
