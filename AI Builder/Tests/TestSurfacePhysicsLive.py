"""Manual checks against an already running Default window. No engine launch or save."""
import argparse
from pathlib import Path
import sys,time,json,statistics
sys.path.insert(0,str(Path(__file__).resolve().parents[2]/'UtilitiesTools'))
import LiveProbe as live
parser=argparse.ArgumentParser()
parser.add_argument('--pid',type=int,required=True)
parser.add_argument('--output',type=Path,required=True)
args=parser.parse_args()
pid=args.pid
root=args.output.resolve()
root.mkdir(parents=True,exist_ok=False)
assert live.select_endpoint(pid)['scene']=='Default'
def idle():
 for _ in range(240):
  try:
   s=live.select_endpoint(pid)
   if s['scene']=='Default' and not s['busy']:return
  except ValueError:pass
  time.sleep(.5)
 raise RuntimeError('Default not ready')
def test(tag,count=1,squeeze=False,pressure=1.,volume=.85,warm=.6,n=240,runs=2,tension=.03,interaction=None,**params):
 idle()
 before=live.inspect_scene(pid)['snapshot']
 assert before['physics']['gpu']
 p=dict(scene='Default',settings_base='current',pause_simulation=False,require_stable_image=False,
 camera=dict(position=[2.8,2.5,5.2],yaw=-90,pitch=-11,fov=57),
 surface_test=dict(count=count,squeeze=squeeze,sheet=False,tension=tension,pressure=pressure,volume=volume),
 sample_frames=n,warmup_frames=8,warmup_seconds=warm,timeout_seconds=120,
 variants=[dict(name=f'run{i}',settings=dict(ray_tracing=False)) for i in range(runs)])
 # Keep the calibrated impact and drag fixtures independent of prefab edits.
 # Density checks above the baseline use the live prefab coefficients.
 if not tag.startswith('density_'):
  p['surface_test'].update(linearDamping=1.2,collisionLoss=.8,filmStiffness=1.2,damping=2.4)
 p['surface_test'].update(params)
 if interaction:
  p['camera']=dict(position=[2.8,2.4,3.1],yaw=-90,pitch=0,fov=48)
  p['surface_test']['interaction']=interaction
 dest=root/tag;path=dest.with_suffix('.json');path.write_text(json.dumps(p))
 if live.run_profile(path,dest,pid):raise RuntimeError(tag)
 vs=json.loads((dest/'result.json').read_text())['variants']
 print(tag,round(1000/statistics.mean(v['timings']['frame']['mean_ms'] for v in vs),1),'FPS',flush=True)
 for v in vs:
  assert len(v['surfaces'])==count
  for surface in v['surfaces']:
   assert surface['ticks']>0 and surface['triangles']==512
   assert surface['diagnostic_read_bytes']==88*(vs.index(v)+1)
   if interaction=='freeze':
    assert surface['gpu_launches']==0 and surface['sleep_steps']>0
    continue
   assert surface['gpu_launches']>0
   assert .5<surface['min_volume']<=surface['max_volume']<1.5
   if squeeze:
    assert surface['min_aspect']<.95
    if v is vs[-1]:assert abs(surface['aspect']-1)<.05
 idle()
 assert [o['id'] for o in before['objects']]==[o['id'] for o in live.inspect_scene(pid)['snapshot']['objects']]
 return vs

def density_check(tag,**params):
 b=test(tag,warm=1.8,n=110,runs=1,**params)[0]['surfaces'][0]
 print(tag,{k:round(b[k],6) for k in ('gas_density','neutral_density','seconds','center_y','vy','volume_ratio')},flush=True)
 return b
fall=density_check('density_default')
assert abs(fall['gas_density']-1.204)<.0001 and fall['vy']<0
hover=density_check('density_hover',gasDensity=round(fall['neutral_density'],3))
rise=density_check('density_rise',gasDensity=1.1)
heavy=density_check('density_heavy',gasDensity=1.25)
assert abs(hover['center_y']-2.4)<.02 and abs(hover['vy'])<.015
assert rise['center_y']>2.4 and rise['vy']>0 and heavy['vy']<fall['vy']

test('baseline',0,n=120,runs=3)
test('one',squeeze=True,n=120,runs=3)
test('four',4,squeeze=True,n=120,runs=3)
drop=test('drop',warm=10.,n=2800,runs=1)[0]['surfaces'][0]
assert -.04<drop['lowest']<.04 and drop['min_aspect']<.99 and drop['near_ground_s']>0
assert 1.7<drop['y_at_1s']<2.39 and drop['min_volume']>.85
rest=test('rest',warm=1.8,n=100,runs=1)[0]['surfaces'][0]
assert 0<rest['center_y']<2.4 and abs(rest['x']-2.8)<.005
assert .98<rest['volume_ratio']<1.02 and .12<rest['pressure_pa']<.25
assert abs(drop['film_kpa']-1.2)<.01 and drop['peak_after_contact']<.85
glide=test('glide',launch=2,warm=3.8,n=120,runs=1)[0]['surfaces'][0]
assert 3.2<glide['x']<5 and abs(glide['vx'])<.06
test('repeat',0,n=120,runs=3)

for mode in ['drag','edit','drift']:
 surface=test(mode,warm=2.4,n=120,runs=1,interaction=mode)[0]['surfaces'][0]
 check=surface['interaction']
 assert check['pivot_sync_error']<1e-4 and check['geometry']['pivot_error']<.005,check
 assert not surface['dragging']
 if mode=='drag':
  assert check['pressed'] and check['released'] and surface['pick_reads']==1,check
  assert check['held_travel']>.35,check
  assert check['held']['pivot_error']<.01 and check['geometry']['pin_error']<.001,check
  assert .95<surface['volume_ratio']<1.05 and abs(surface['aspect']-1)<.05,check
 else:
  assert surface['pick_reads']==0
  if mode=='edit':
   assert check['edited'] and abs(check['yaw']-30)<.01 and abs(check['scale']-1.1)<.001
   x,y,z=surface['pivot']
   assert abs(x-3.25)<.01 and 1.7<y<2.65 and abs(z)<.01,check
   assert all(abs(size-1.1)<.025 for size in check['geometry']['extent']),check
  else:
   x,y,z=surface['pivot']
   assert abs(x-2.8)<.005 and abs(z)<.005 and 1.7<y<2.4,check

for mode in ['freeze','release']:
 bubble=test(mode,warm=2.4,n=100,runs=1,interaction=mode)[0]['surfaces'][0]
 state=bubble['interaction']
 assert state['edited'] and state['single'] and state['fixed']==(mode=='freeze'),state
 assert state['geometry']['pivot_error']<.005,state
 if mode=='freeze':
  assert abs(bubble['pivot'][1]-2.4)<.01,bubble
  assert all(abs(a-b)<.015 for a,b in zip(state['geometry']['extent'],[1.1,1.3,1.5])),state
 else:
  assert bubble['pivot'][1]<2.32 and bubble['vy']<0,bubble
