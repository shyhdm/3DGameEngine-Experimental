"""Native PhysX free fall using four temporary cloths on the active ClothMaterials window."""
from pathlib import Path
import argparse, json, sys, statistics, time
sys.path.insert(0, str(Path(__file__).resolve().parents[2]/'UtilitiesTools'))
import LiveProbe as live

def capture(root,pid,mode,tag):
    profile=dict(scene='ClothMaterials',cloth_drop=mode,
        camera=dict(position=[0,4.8,20],yaw=-90,pitch=-7,fov=43),
        pause_simulation=False,require_stable_image=False,
        warmup_seconds=.1,warmup_frames=8,timeout_seconds=90,
        sample_frames=900 if mode.endswith('_time') else 2600,
        variants=[dict(name=tag,settings=dict(ray_tracing=False))])
    path=root/(tag+'.json')
    path.write_text(json.dumps(profile),encoding='utf8')
    if live.run_profile(path,root/tag,pid):
        raise RuntimeError('Capture failed')
    v=json.loads((root/tag/'result.json').read_text(encoding='utf8'))['variants'][0]
    assert len(v['cloth_bodies'])==8
    if mode.endswith('_time'):
        ms=v['timings']['frame']['mean_ms']
        print(tag,round(1000/ms,1),'FPS',flush=True)
        return 1000/ms
    assert len(v['cloth_drop'])==4
    if mode=='controls':
        keys=('thickness','bend_damping','air_flutter','air_cupping','air_lateral')
        expected=(.0011,.035,.35,1.4,.2)
        changed={o['preset'] for o in v['cloth_bodies'] if
                 all(abs(o['test'][k]-x)<1e-6 for k,x in zip(keys,expected))}
        assert changed==set(v['cloth_drop']),changed
        print('PASS five cloth controls',sorted(changed))
    for name,rows in v['cloth_drop'].items():
        assert abs(rows[0]['y']-6)<.01
        assert all(b['tick']>a['tick'] for a,b in zip(rows,rows[1:]))
        stop=next((i for i,r in enumerate(rows) if r['low']<=.06),len(rows))
        flight=rows[:stop]
        assert len(flight)>10 and stop<len(rows), 'Incomplete drop'
        print(name,len(rows),next((r['tick'] for r in rows if r['low']<=.06),None),
              'span x',round(max(r['x'] for r in flight)-min(r['x'] for r in flight),3),
              'spread',round(max(r['normal_spread'] for r in flight),3),
              'flipped',round(max(r['flipped'] for r in flight),3),flush=True)

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--pid',type=int,required=True)
    parser.add_argument('--output',type=Path,required=True)
    parser.add_argument('--timing',action='store_true')
    parser.add_argument('--controls',action='store_true',help='Also verify non-default settings on temporary cloths')
    args=parser.parse_args()
    assert live.select_endpoint(args.pid)['scene']=='ClothMaterials'
    args.output.mkdir(parents=True,exist_ok=False)
    results=[]
    mode='flight_time' if args.timing else 'flight'
    for i in range(4 if args.timing else 1):
        results.append(capture(args.output,args.pid,mode,'native'+str(i)))
        for _ in range(80):
            time.sleep(.15)
            state=live.select_endpoint(args.pid)
            if not state['busy'] and state['scene']=='ClothMaterials':
                break
        else:
            raise RuntimeError('Scene did not return to idle')
    if args.controls:
        capture(args.output,args.pid,'controls','controls')
    if args.timing:
        print('native median FPS',statistics.median(results))

if __name__=='__main__':
    main()
