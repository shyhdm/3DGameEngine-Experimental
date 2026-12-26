"""Capture GasTest through the existing engine. Switching scenes can rebuild transient objects."""
import argparse,json,sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[2]/'UtilitiesTools'))
import LiveProbe as live

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--pid',type=int,required=True)
    parser.add_argument('--output',type=Path,required=True)
    args=parser.parse_args()
    args.output.mkdir(parents=True,exist_ok=False)
    status=live.select_endpoint(args.pid)
    if status['busy']:raise RuntimeError('Existing probe is busy')
    profile=dict(scene='GasTest',settings_base='current',
        camera=dict(position=[0,6,16],yaw=-90,pitch=-4,fov=60),
        pause_simulation=False,require_stable_image=False,warmup_frames=120,
        warmup_seconds=4,sample_frames=60,timeout_seconds=180,
        variants=[dict(name=name,settings=dict(ray_tracing=False,bloom=bloom,lens_flare=flare))
                  for name,bloom,flare in [('off',False,False),('bloom',True,False),('flare',False,True)]])
    path=args.output/'profile.json'
    path.write_text(json.dumps(profile),encoding='utf8')
    dest=args.output/'live'
    if live.run_profile(path,dest,args.pid):raise RuntimeError('Live capture failed')
    for i,item in enumerate(profile['variants']):
        w,h,rgb=live.read_ppm(dest/(str(i)+'.ppm'))
        hot=sum(1 for y in range(h) for x in range(w//2)
                if (rgb[(y*w+x)*3]>210 and rgb[(y*w+x)*3]-rgb[(y*w+x)*3+2]>45))
        print(item['name'],w,h,'warm pixels',hot,'peak',max(rgb),flush=True)
        if not max(rgb) or hot<max(20,w*h//10000):
            raise RuntimeError('Black or missing flame. Inspect the image and check Flow initialization.')

if __name__=='__main__':main()
