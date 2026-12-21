"""Default scene: run real prefab preview/drop and check initial layer clearance."""
import argparse,json,sys,time
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[2]/'UtilitiesTools'))
import LiveProbe as live

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--pid',type=int,required=True)
    parser.add_argument('--output',type=Path,required=True)
    args=parser.parse_args()
    args.output.mkdir(parents=True,exist_ok=False)
    for mode in ('cloth','bubble','volume'):
        for _ in range(100):
            state=live.select_endpoint(args.pid)
            if not state['busy'] and state['scene']=='Default': break
            time.sleep(.15)
        else: raise RuntimeError('Default window is busy')
        p=dict(scene='Default',placement_test=mode,settings_base='current',
               camera=dict(position=[0,6,.175],yaw=-90,pitch=-88,fov=42),
               pause_simulation=False,require_stable_image=False,warmup_frames=80,
               warmup_seconds=3,sample_frames=180,timeout_seconds=80,
               variants=[dict(name=mode,settings=dict(ray_tracing=False))])
        f=args.output/(mode+'.json')
        f.write_text(json.dumps(p))
        dest=args.output/mode
        if live.run_profile(f,dest,args.pid): raise RuntimeError(mode)
        v=json.loads((dest/'result.json').read_text('utf8'))['variants'][0]
        first,second=v['placement']
        gap=second['low']-first['high']
        print(mode,first,second,'gap',gap,'crossings',v.get('placement_crossings'),flush=True)
        assert first['low']>.97 and 0<gap<.25
        if mode=='cloth':assert v['placement_crossings']==0
if __name__=='__main__':main()
