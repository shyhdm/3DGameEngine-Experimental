"""Exercise live ClothMaterials on the existing editor. No second process/window."""
import argparse
import json
import math
from pathlib import Path
import sys
import time

sys.path.insert(0,str(Path(__file__).resolve().parents[2]/'UtilitiesTools'))
import LiveProbe as live

def capture(pid, root, paused, drag=None, throwing=False, folding=False, stack=False):
    tag=drag or ('rest' if paused else 'drape')
    profile=dict(scene='ClothMaterials',camera=dict(position=[0,5.1,5.15],yaw=-90,pitch=-42.62,fov=35),
                 settings_base='current',pause_simulation=paused,require_stable_image=False,
                 warmup_frames=30,warmup_seconds=1 if paused else 5,sample_frames=360,timeout_seconds=105,
                 variants=[dict(name=tag,settings=dict(ray_tracing=False))])
    if drag:
        profile.update(cloth_drag=drag,warmup_seconds=9,sample_frames=480)
    if folding:
        profile.update(cloth_fold=True,warmup_seconds=.15,sample_frames=1050)
    if throwing:
        profile.update(cloth_throw=True,warmup_seconds=10,sample_frames=500,
                       camera=dict(position=[0,7.6,8],yaw=-90,pitch=-42,fov=42))
    if stack:
        tag='stack'
        profile.update(camera=dict(position=[-5,3.5,8.5],yaw=-90,pitch=-42,fov=43),
                       cloth_stack='geometry',warmup_seconds=8,sample_frames=100)
    path=root/(tag+'.json')
    path.write_text(json.dumps(profile),encoding='utf8')
    dest=root/tag
    if live.run_profile(path,dest,pid):
        raise RuntimeError(tag)
    report=json.loads((dest/'result.json').read_text('utf8'))
    v=report['variants'][0]
    print(tag,round(1000/v['timings']['frame']['mean_ms'],1),'FPS',flush=True)
    if stack:
        check=v['cloth_stack']
        samples=check['samples']
        assert check['released'] and len(samples)>=80
        assert all(len(r['self'])==4 and not any(r['self']) for r in samples),[r for r in samples if any(r['self'])]
        assert [b['preset'] for b in check['bodies']]==['Silk','Cotton','Denim','Leather']
        for body in check['bodies']:
            assert not body['geometry']['crossings'] and not body['stats']['frozen_steps'],body
        assert check['bodies'][-1]['stats']['drag_steps']>=170
        for lo,hi in [(0,150),(150,270),(270,330),(330,450)]:
            rows=[r['pairs'] for r in samples if lo<r['tick']<=hi]
            assert rows and all(len(row)==6 for row in rows)
            print(lo,hi,'crossing samples',sum(any(row) for row in rows),'peaks',list(map(max,zip(*rows))))
        assert all(not any(r['pairs']) for r in samples if r['tick']>=400),samples[-10:]
        return
    bodies=v.get('cloth_bodies',[])
    for b in bodies:
        print(b['preset'],b['material'],b['geometry'],flush=True)
    assert len(bodies)==4
    assert {b['preset'] for b in bodies}=={'Silk','Cotton','Denim','Leather'}
    for b in bodies:
        assert b['material']=='material.cloth.'+b['preset']
        g=b['geometry']
        assert all(math.isfinite(q) for q in g['extent'])
        assert g['crossings']==0
        if not folding and not paused and (not drag or b['preset']==drag):
            transition=b['test']
            assert g['sleep'] and 68 < transition['sleep_tick'] <= g['ticks'],b
            assert 0 <= transition['sleep_peak_mm'] < .5,b
            print(b['preset'],'sleep tick',transition['sleep_tick'],'last step (mm)',transition['sleep_peak_mm'])
        if drag:
            if b['preset']==drag:
                test=b['test']
                assert test['released'] and test['max_travel']>.15
                assert not test['held']['sleep'] and test['held']['crossings']==0
                if folding:
                    checks=test['fold_crossings']
                    assert len(checks)>=20 and not any(checks),checks
                    assert test['drag_steps']>=115 and not test['frozen_steps'],test
                    assert test['grip_peak_mm']<10 and not test['unresolved_steps'],test
                    print(drag, 'peak grip correction (mm)',test['grip_peak_mm'],flush=True)
                else:
                    assert test['sleep_tick']>test['held']['ticks']+68
                if throwing:
                    sample=test['after_throw']
                    assert 30<=sample['ticks']-test['held']['ticks']<=31 and sample['crossings']==0
                    # No release impulse. Compare horizontal velocity either side of release.
                    before,held,after=test['before_release'],test['held'],test['after_release']
                    assert before and after and held['mean_y']>1,test
                    def velocity(a,b):
                        steps=b['ticks']-a['ticks']
                        assert 1<=steps<=2
                        return (b['mean_x']-a['mean_x'])*60/steps
                    incoming,outgoing=velocity(before,held),velocity(held,after)
                    assert incoming*outgoing>0 and abs(outgoing-incoming)<.5,test
                    assert test['distance_30']>.1,test
                    print(drag,'release velocity (m/s)',incoming,outgoing,flush=True)
                    print(drag,'distance (m) at 30 steps and settled',test['distance_30'],test['distance_end'],flush=True)
        elif paused:
            assert g['extent'][1]<.01
        else:
            assert g['sleep'] and g['ticks']>30 and -.08<g['low_y']<.6 and .68<g['high_y']<.95
    assert len({b['geometry']['bending'] for b in bodies})==4

if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('--pid',type=int,required=True)
    parser.add_argument('--output',type=Path,required=True)
    motion=parser.add_mutually_exclusive_group()
    motion.add_argument('--stack',action='store_true',help='Stack four cloths, drag and compress leather, check all six pairs.')
    motion.add_argument('--fold',action='store_true',help='Stress repeated folds; use a fresh layout. Changes the live drape.')
    motion.add_argument('--throw',action='store_true',help='Throw each cloth outwards from a fresh layout. Changes the live drape.')
    motion.add_argument('--drag',action='store_true',help='Drag each cloth in turn. Changes the live drape.')
    args=parser.parse_args()
    start=live.select_endpoint(args.pid)
    args.output.mkdir(parents=True,exist_ok=False)
    cases=[(False,k) for k in ('Silk','Cotton','Denim','Leather')] if args.drag or args.throw or args.fold else [(True,None),(False,None)]
    if args.stack: cases=[(False,None)]
    for paused,drag in cases:
        capture(args.pid,args.output,paused,drag,args.throw,args.fold,args.stack)
        for _ in range(200):
            time.sleep(.1)
            s=live.select_endpoint(args.pid)
            if not s['busy'] and s['scene']==start['scene']:
                break
        else:
            raise RuntimeError('Editor scene did not restore')
