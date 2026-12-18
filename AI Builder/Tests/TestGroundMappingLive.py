from pathlib import Path
import argparse,json,sys,time
sys.path.insert(0,str(Path(__file__).resolve().parents[2]/'UtilitiesTools'))
import LiveProbe as live

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--pid',type=int,required=True)
    parser.add_argument('--output',type=Path,required=True)
    parser.add_argument('--legacy',action='store_true')
    args=parser.parse_args()
    if args.output.resolve().is_relative_to(Path(__file__).resolve().parents[2]):
        parser.error('Choose an external output directory')
    args.output.mkdir(parents=True,exist_ok=False)
    for mat,old in [('checkerboard',100),('marble.grid',50)]:
        for size in (20,40):
            name=mat+str(size)
            # Identical footprint, camera and lighting for both physical sizes.
            profile=dict(scene='Default',settings_base='defaults',pause_simulation=True,
                preview_prefab=dict(name='Ground',position=[0,8,0],ground_size=size,panel=True,material='material.'+mat),
                camera=dict(position=[0,16,0],yaw=-90,pitch=-89,fov=60),
                require_stable_image=False,warmup_frames=25,warmup_seconds=.65,sample_frames=60,
                timeout_seconds=120,variants=[dict(name='ground',settings=dict(ray_tracing=False))])
            path=args.output/(name+'.json')
            path.write_text(json.dumps(profile),encoding='utf8')
            deadline=time.monotonic()+6
            while live.select_endpoint(args.pid)['busy'] and time.monotonic()<deadline:
                time.sleep(.1)
            dest=args.output/name
            if live.run_profile(path,dest,args.pid):
                raise RuntimeError(name)
            v=json.loads((dest/'result.json').read_text(encoding='utf8'))['variants'][0]
            print(name,v['ground_tiling'],flush=True)
            assert v['ground_tiling']==[old if args.legacy else 1]*2
            for f in ('0.png','0-panel.png'):
                assert (dest/f).stat().st_size>2048
    print('PASS Ground material scales, scene and panel captures')

if __name__=='__main__':
    main()
