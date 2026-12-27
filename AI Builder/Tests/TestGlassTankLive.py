"""Existing-window glass tank regression. Run in WaterSandTest with no live particles."""
import math,sys,json,time,argparse
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[2]/"UtilitiesTools"))
import LiveProbe as l
parser=argparse.ArgumentParser()
parser.add_argument('--output',type=Path,required=True)
parser.add_argument('--pid',type=int,required=True)
parser.add_argument('--angles',nargs='+')
parser.add_argument('--empty',type=Path,help='Matched empty-tank run used to check particle visibility')
parser.add_argument('--mixed',action='store_true')
parser.add_argument('--rt',action='store_true')
parser.add_argument('--block-center',type=float,nargs=3,metavar=('X','Y','Z'),
                    help='Also inspect an existing one-metre glass cube, without editing the scene')
args=parser.parse_args()
dest=args.output
dest.mkdir(parents=True,exist_ok=False)
views=dict(front=(0,2,9),corner=(5,3,7),low=(-5,1,7),above=(4,7,4),top=(.1,9,.3),back=(-5,4,-7),side=(8,1,.2),inside=(0,1,0),edge=(3.5,4.15,3.2),grazing=(6,3.8,2.4),below=(4,.1,6),cube=(11.318,4.519,3.144))
# Opt in with --angles waterLeft waterRight on a populated tank.
# Aim through a pane at grazing incidence, with water at the frame edge.
water_edges={"waterLeft":((-1.9,.91,3.2),-49,-6),"waterRight":((1.6,1.1,3.45),-128,-10)}
# Optional views with the same live water and Flow layers on both passes.
# A strip of flat Ground colour must not replace the flame at the horizon.
water_edges.update(horizonFire=((4.755372524,2.97212696,-4.89236307),124.97975,-3.84),
                   horizonReverse=((3.053471,2.727656,6.678952),-107.3402,-4.44),
                   horizonLevel=((0,2,8),-90,0))
block={}
if args.block_center:
    cx,cy,cz=args.block_center
    block={n:(cx+x,cy+y,cz+z) for n,x,y,z in [
        ("oblique",2.45,1.25,2.95),
        ("close",1.35,.65,1.75),
        ("level",0,.04,3),
        ("high",1.2,2.6,1.5),
        ("left",-2,.9,2.4),
        ("right",3,.45,.1),
        ("reverse",-1.5,1.2,-2.3),
        ("lowblock",1.8,-.42,2.5),
        ("turn1",1.36,.65,1.74),
        ("turn2",1.37,.65,1.73)]}
views.update(block)
for name in args.angles or list(views):
    x,y,z=water_edges[name][0] if name in water_edges else views[name]
    tx,ty,tz=args.block_center if name in block else (3.524,2.401,14.924) if name=='cube' else (1,1.2,2) if name=='inside' else (0,1.8,0)
    camera=dict(position=[x,y,z],yaw=math.degrees(math.atan2(tz-z,tx-x)),pitch=math.degrees(math.atan2(ty-y,math.hypot(tx-x,tz-z))),fov=48)
    if name in water_edges:
        _,camera["yaw"],camera["pitch"]=water_edges[name]
    j=dict(scene="WaterSandTest",settings_base="current",camera=camera,pause_simulation=True,require_stable_image=False,warmup_frames=14,warmup_seconds=.2,sample_frames=20,timeout_seconds=90,variants=[dict(name=name,settings=dict(ray_tracing=args.rt))])
    if name=='cube':
        j['preview_prefab']=dict(name='Cube',position=[3.524,2.401,14.924],material='material.glass.clear')
        camera.update(position=[4.5,3.42,13.6],pitch=-29,yaw=126)
    elif args.mixed:
        j.update(pause_simulation=False,particle_test="mixed",warmup_seconds=1.5,sample_frames=55)
    p=dest/(name+'.json');p.write_text(json.dumps(j))
    for _ in range(80):
        if not l.select_endpoint(args.pid)["busy"]:break
        time.sleep(.05)
    if l.run_profile(p,dest/name,args.pid):raise RuntimeError(name)
    r=json.loads((dest/name/"result.json").read_text())['variants'][0]
    # An outward view can cull the whole tank and leave just the block and ground.
    assert r['scene_triangles']>=(14 if name=='cube' or name in block else 26)
    assert r['hardware_ray_tracing']==args.rt
    if args.mixed and name!='cube':
        bodies=r['particles']
        assert bodies['particles.fluid']['count']==33852 and bodies['particles.solid']['count']==11700
    if args.empty and args.mixed and name in ("front","above","corner"):
        ref=args.empty/name
        control=json.loads((ref/'result.json').read_text())['variants'][0]
        assert control["camera_end"]==r["camera_end"] and control["hardware_ray_tracing"]==args.rt
        a,b=[(p/"0.ppm").read_bytes().split(b"\n",3)[-1] for p in (ref,dest/name)]
        assert len(a)==len(b)==r["width"]*r["height"]*3
        # Catch a ray transmission layer replacing the entire rasterized population.
        # Ignore sub-15 channel variation from temporal filtering and ray noise.
        fraction=sum(abs(x-y)>=15 for x,y in zip(a,b))/len(a)
        (dest/name/"visibility.json").write_text(json.dumps(dict(changed_fraction=fraction)))
        if fraction<.01:
            raise AssertionError(f"{name} particle contrast too low ({fraction:.3%})")
    assert (dest/name/'0.ppm').is_file()
    print(name,r['scene_triangles'],r['hardware_ray_tracing'],flush=True)
