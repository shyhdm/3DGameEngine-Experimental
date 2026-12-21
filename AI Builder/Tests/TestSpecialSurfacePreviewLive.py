"""Capture the real prefab panel renderer and in-scene object in a running Default window."""
from pathlib import Path
import argparse, json, math, sys, time, re

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT/'UtilitiesTools'))
import LiveProbe as live

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--pid',required=True,type=int)
    parser.add_argument('--output',required=True,type=Path)
    parser.add_argument('--baseline',type=Path,help='Previous capture directory for exact PNG comparisons')
    parser.add_argument('--cloth',action='store_true',help='Inspect the four local fabrics in ClothMaterials without spawning actors')
    parser.add_argument('--materials',action='store_true',help='Include material variants and collect longer frame samples')
    parser.add_argument('--library',action='store_true',help='Capture each public material on the same temporary cube')
    parser.add_argument('--frames',type=int,default=0)
    parser.add_argument('--require-binaries',action='store_true',help='Require fully warmed binaries after reload')
    args=parser.parse_args()
    if args.require_binaries and not args.materials:parser.error('--require-binaries requires --materials')
    out=args.output.resolve()
    if out.is_relative_to(ROOT):
        parser.error('Use a new external report directory')
    endpoint=live.select_endpoint(args.pid)
    scene='ClothMaterials' if args.cloth else 'Default'
    if endpoint['scene']!=scene or endpoint['busy']:
        parser.error(f'A free {scene} window is required')
    out.mkdir(parents=True,exist_ok=False)
    cases=[('large','大钻石',1.536,.598),('small','小钻石',.778,.325),('jelly','果冻',.88,.52),
                                    ('large_again','大钻石',1.536,.598)]
    if args.materials:
        cases.extend([('pbr','Cube',.88,.5),('rubber','橡胶',.88,.52),('sponge','普通海绵',.88,.52),
                      ('memory','记忆海绵',.88,.52),('glass','GlassHurricaneCandleHolder',.88,.5),
                      ('film','IridescenceSuzanne',1.4,.8),('sheen','SheenChair',.9,.5),
                      ('anisotropy','AnisotropyBarnLamp',.9,.5),('volume','ScatteringSkull',.88,.5)])
    if args.library:
        config=(ROOT/'Assets/Scripts/Config/Materials.lua').read_text(encoding='utf8')
        cases.extend((key,'Cube',.88,.5) for key in re.findall(r'id\s*=\s*"([^"]+)"',config))
    linked={}
    expected={'large':'DIAMOND','small':'DIAMOND','large_again':'DIAMOND','jelly':'JELLY',
              'rubber':'COAT_SPECULAR_IOR','sponge':'SHEEN_DIFFUSE','memory':'SHEEN_DIFFUSE',
              'glass':'GLASS','film':'FILM','sheen':'SHEEN','anisotropy':'COAT_ANISOTROPY',
              'volume':'GLASS_DIFFUSE_VOLUME'}
    if args.cloth:
        cases=[('silk','丝绸',1.7,0.),('cotton','棉布',1.7,0.),('denim','牛仔布',1.7,0.),('leather','皮革',1.7,0.)]
        expected={tag:tag.upper() for tag,*_ in cases}
    for tag,name,radius,bottom in cases:
        # Match the panel orbit and keep the test object clear of the default cube.
        distance=radius*3.3
        center=[3.5,bottom,0.]
        eye=[center[0]+math.cos(.3)*math.sin(.6)*distance,
             bottom+math.sin(.3)*distance,math.cos(.3)*math.cos(.6)*distance]
        profile=dict(scene=scene,settings_base='defaults',pause_simulation=True,
            preview_prefab=dict(name=name,position=center,panel=True,panel_only=args.cloth),
            camera=dict(position=eye,yaw=-90-math.degrees(.6),pitch=-math.degrees(.3),fov=60),
            require_stable_image=False,warmup_frames=25,warmup_seconds=.65,sample_frames=args.frames or (360 if args.materials else 32),
            timeout_seconds=180,variants=[dict(name=tag.replace(".","_"),settings=dict(ray_tracing=False))])
        if args.cloth:
            profile.update(camera=dict(position=[0,5.1,5.15],yaw=-90,pitch=-42.62,fov=35),warmup_seconds=1.5)
        if tag.startswith('material.'):
            profile['preview_prefab']['material']=tag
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
        variant=report['variants'][0]
        timing=variant['preview_timing']
        geometry=variant['preview_geometry']
        if geometry['imported'] and (geometry['parses'] or not geometry['source_reused']):
            raise RuntimeError(f'{tag} reparsed registered geometry: {geometry}')
        if tag in ('memory','large_again') and not timing['cold']:
            if geometry['mesh_uploads'] or not geometry['mesh_reuses']:
                raise RuntimeError(f'{tag} failed to reuse preview mesh: {geometry}')
        print('GEOMETRY',tag,geometry,flush=True)
        if args.materials or args.cloth:
            programs={k:v for k,v in variant['lighting_programs'].items() if k.startswith('PASS_SURFACE_')}
            cache=variant.get('surface_cache',{})
            if args.require_binaries and (not cache or not cache['async'] or cache['compiled'] or
                    cache['binary_hits']!=cache['requested'] or cache['ready']!=cache['requested'] or
                    cache['fallback_draws'] or cache['tool_error']):
                raise RuntimeError(f'Expected ready cached shader programs: {cache}')
            if cache:
                print('CACHE',tag,cache,flush=True)
                if cache['failed']:raise RuntimeError(f'Compiler failure: {cache}')
            pending=cache and cache['fallback_draws'] and cache['requested']>cache['ready']
            if tag in expected and not programs.get('PASS_SURFACE_'+expected[tag]) and (args.cloth or not pending):
                raise RuntimeError(f'Missing program for {tag}: {programs}')
            if len(set(programs.values()))!=len(programs) or not linked.items()<=programs.items():
                raise RuntimeError(f'Program collision or cache invalidation at {tag}: {programs}')
            linked=programs
        if not 0<=timing['prepare_ms']<=timing['submitted_ms']<=timing['readback_complete_ms']:
            raise RuntimeError(f'Invalid preview timing {timing}')
        print(f'{tag} end-to-end {total:.3f}s, panel {timing}',flush=True)
        for image in ['0.png','0-panel.png']:
            assert (out/tag/image).stat().st_size>2048,image
            if args.baseline and (args.baseline/tag/image).read_bytes()!=(out/tag/image).read_bytes():
                raise RuntimeError(f'Image changed: {tag}/{image}')
        print(tag,'both images captured; compare shape, refraction and caustics visually',flush=True)
    if args.cloth:
        print('PASS four cloth programs and preview captures')
        return
    if (out/'large/0-panel.png').read_bytes() != (out/'large_again/0-panel.png').read_bytes():
        raise RuntimeError('Diamond panel changed after switching to jelly and back')
    print('PASS repeat diamond preview after material changes')

if __name__=='__main__':
    main()
