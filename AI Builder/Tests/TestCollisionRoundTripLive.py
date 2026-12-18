"""Run with the existing Default editor and an external output folder."""
from pathlib import Path
import argparse,json,sys,time
sys.path.insert(0,str(Path(__file__).resolve().parents[2]/'UtilitiesTools'))
import LiveProbe as live
parser=argparse.ArgumentParser()
parser.add_argument('--pid',type=int,required=True)
parser.add_argument('--output',type=Path,required=True)
args=parser.parse_args()
pid=args.pid
root=args.output.resolve()
root.mkdir(parents=True,exist_ok=False)
def inspect():
 for _ in range(120):
  status=live.select_endpoint(pid)
  if not status['busy'] and status['scene']=='Default':
   scene=live.inspect_scene(pid)['snapshot']
   assert scene['physics']['gpu']
   return [obj['id'] for obj in scene['objects']]
  time.sleep(.25)
 raise RuntimeError('Waiting for idle Default scene')
def check(label,cases):
 before=inspect()
 items=[dict(name=n,position=[(i-1)*1.8,2,0],collision_roundtrip=m) for i,(n,m,_,_) in enumerate(cases)]
 profile=dict(scene='Default',settings_base='current',pause_simulation=True,require_stable_image=False,
  camera=dict(position=[1,2,7],yaw=-90,pitch=0,fov=55),temporary_prefabs=items,
  sample_frames=40,warmup_frames=8,warmup_seconds=.25,timeout_seconds=120,
  variants=[dict(name='roundtrip',settings=dict(ray_tracing=False))])
 path=root/(label+'.json')
 path.write_text(json.dumps(profile),encoding='utf8')
 if live.run_profile(path,root/label,pid):raise RuntimeError(label)
 report=json.loads((root/label/'result.json').read_text(encoding='utf8'))['variants'][0]['collision_roundtrip']
 print(report,flush=True)
 assert inspect()==before and len(report)==len(cases)
 for r,(name,mode,shape,count) in zip(report,cases):
  assert r['matches']==[True,True] and r['case']==mode and r['type']==shape and r['shapes']==count,r
check('primitives',[('Sphere','original','sphere',1),('Cube','original','box',1),('Capsule','original','capsule',1)])
check('custom',[('Sphere','box','box',1),('Sphere','convex','convex',1),('Cube','compound','convex',2)])
check('rotated',[('Sphere','rotated','sphere',1),('Capsule','rotated','capsule',1)])
check('states',[('Sphere','static','sphere',1),('Cube','none','none',0)])
check('imported',[('小钻石','original','convex',1)])
