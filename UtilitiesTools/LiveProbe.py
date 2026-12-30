"""Replay declarative profiles through the current engine's local mailbox."""
from pathlib import Path
import json
import math
import os
import shutil
import struct
import time
import uuid
import zlib

ROOT = Path(__file__).resolve().parents[1]


def read_json(path):
    for attempt in range(8):
        try:
            return json.loads(path.read_text(encoding='utf-8'))
        except OSError:
            if attempt==7:raise
            time.sleep(.01)



def atomic_json(path, value):
    temporary = path.with_name(path.name + '.' + uuid.uuid4().hex + '.tmp')
    try:
        temporary.write_text(json.dumps(value, ensure_ascii=False), encoding='utf-8')
        for attempt in range(8):
            try:
                os.replace(temporary, path)
                break
            except PermissionError:
                if attempt==7:raise
                time.sleep(.01)
    finally:
        temporary.unlink(missing_ok=True)


def discover(base=None, now=None):
    base = base or ROOT/'out/runtime-probe'
    now = time.time()*1000 if now is None else now
    results = []
    for file in base.glob('*/status.json'):
        try:
            status = read_json(file)
            if status.get('protocol') == 2 and 0 <= now-status['heartbeat_ms'] < 4000:
                results.append(dict(status, pid=int(file.parent.name), endpoint=str(file.parent)))
        except (OSError, ValueError, KeyError, TypeError):
            continue
    return results


BOOL_SETTINGS={'ao','ssr','ssgi','bloom','fog','fog_reference','fog_adaptive','lens_flare','skybox','ray_tracing','depth_test','depth_write','cull_back_faces','terrain_pom_shadows','ray_diagnostics'}
NUMERIC_SETTINGS={'fog_sun':(0,128),'fog_local':(0,128),'fog_ambient':(0,4),'fog_sky':(0,1),'fog_density':(0,0.2),'ray_resolution':(.25,1),'exposure':(-10,10),'ambient':(0,10),'shadow_distance':(1,70000),'ssr_distance':(.1,10000),'ao_radius':(.01,1000),'ssgi_radius':(.01,1000),'ao_strength':(0,10),'ssr_strength':(0,10),'ssgi_strength':(0,10)}

def bounded(value, low, high):
    if isinstance(value,bool) or not isinstance(value,(int,float)) or not math.isfinite(value) or not low<=value<=high:
        raise ValueError('Invalid bounded number')

def validate_camera(camera):
    if not isinstance(camera,dict) or not isinstance(camera.get('position'),list) or len(camera['position'])!=3:
        raise ValueError('Expected camera and three coordinates')
    for value in camera['position']:bounded(value,-1e6,1e6)
    for key,low,high in [('yaw',-360,360),('pitch',-89,89),('fov',1,120)]:bounded(camera[key],low,high)

def validate_settings(settings):
    if not isinstance(settings,dict):raise ValueError('Expected settings object')
    for key,value in settings.items():
        if key in BOOL_SETTINGS:
            if type(value) is not bool:raise ValueError('Setting must be boolean')
        elif key in NUMERIC_SETTINGS:bounded(value,*NUMERIC_SETTINGS[key])
        elif key in {'ao_quality','ssr_quality','ssgi_quality'}:
            if type(value) is not int:raise ValueError('Quality must be integer')
            bounded(value,0,2)
        elif key in {'ray_samples','ray_bounces','ray_gi_samples'}:
            if type(value) is not int:raise ValueError('Ray count must be integer')
            bounded(value,1,4 if key=='ray_bounces' else 32)
        elif key=='anisotropic_filtering':
            if type(value) is not int or value not in {1,2,4,8,16}:raise ValueError('Invalid anisotropic filtering')
        elif key=='gi_mode':
            if value not in ('per_pixel','radiance_cascades'):raise ValueError('Invalid GI mode')
        elif key=='sky_environment':
            if value not in ('sky','spongebob','museum'):raise ValueError('Invalid sky environment')
        elif key=='aa':
            if value not in {'off','fxaa','smaa','taa'}:raise ValueError('Invalid AA')
        else:raise ValueError('Unsupported render setting: '+key)

def validate_objects(objects):
    if not isinstance(objects,list) or len(objects)>128:raise ValueError('Invalid object edits')
    names=set()
    for obj in objects:
        if obj.keys()-{'name','material','terrain','static_position'}:raise ValueError('Unsupported object edit')
        name=obj['name']
        if not isinstance(name,str) or not 0<len(name)<256 or name in names:raise ValueError('Invalid object selector')
        names.add(name)
        if 'static_position' in obj:validate_camera(dict(position=obj['static_position'],yaw=0,pitch=0,fov=60))
        if 'terrain' in obj:
            t=obj['terrain']
            if not isinstance(t,dict) or t.keys()-{'layer','position','radius','pom','height_meters','tile_meters','roughness_scale','roughness_offset','normal_strength'}:raise ValueError('Invalid terrain edit')
            if type(t['layer']) is not int:raise ValueError('Invalid terrain layer')
            bounded(t['layer'],0,15);bounded(t['radius'],.1,64)
            if 'height_meters' in t:bounded(t['height_meters'],0,2)
            if 'tile_meters' in t:bounded(t['tile_meters'],0.1,1000)
            if 'roughness_scale' in t:bounded(t['roughness_scale'],0,2)
            if 'roughness_offset' in t:bounded(t['roughness_offset'],-1,1)
            if 'normal_strength' in t:bounded(t['normal_strength'],0,4)
            if not isinstance(t['position'],list) or len(t['position'])!=3:raise ValueError('Invalid terrain point')
            for part in t['position']:bounded(part,-1e6,1e6)
            for key in ('pom',):
                if key in t and type(t[key]) is not bool:raise ValueError('Invalid terrain flag')
        material=obj.get('material',{})
        if not isinstance(material,dict):raise ValueError('Invalid material')
        for key,value in material.items():
            if key=='color':
                if not isinstance(value,list) or len(value)!=3:raise ValueError('Invalid color')
                for part in value:bounded(part,0,100)
            elif key in {'roughness','metallic','opacity','transmission','volume_scatter','clearcoat'}:bounded(value,0,1)
            else:raise ValueError('Unsupported material field')

def validate_profile(profile):
    if not isinstance(profile,dict):raise ValueError('Profile must be object')
    fields={'scene','camera','settings','settings_base','objects','sample_frames','warmup_frames','warmup_seconds','timeout_seconds','variants','comparison','fixed_time','pause_simulation','require_stable_image','sample_luma','preview_prefab','temporary_prefabs','temporary_generator','surface_test','cloth_drag','cloth_throw','cloth_fold','cloth_stack','cloth_tuning','cloth_drop','placement_test','physics_mode','cuda_diagnostics','particle_test','jet','blast_test'}
    if 'blast_test' in profile:
        t=profile['blast_test']
        if 'grab' in t and (t['grab'] is not True or t.get('target') != 'Cube'
                            or not t.get('enabled') or t.get('velocity') != [0,0,0]
                            or 'node' in t or not 1 <= t.get('lift',2.3) <= 3.5):
            raise ValueError('Invalid mouse fracture test')
        if type(t.get('shots',1)) is not int or not 1<=t.get('shots',1)<=12 or type(t.get('branch',False)) is not bool or type(t.get('cycle',False)) is not bool:
            raise ValueError('Invalid impact series')
        if (profile.get('scene')!='Default' or profile.get('pause_simulation',True)
                or t['target'] not in ('Cube','Sphere','CarConcept','Pineapple_House','Rock_House') or type(t['enabled']) is not bool
                or set(profile)&{'temporary_prefabs','preview_prefab','temporary_generator','particle_test','physics_mode','surface_test'}
                or len(profile['variants'])!=1):
            raise ValueError('Invalid rigid impact test')
        for key in ('position','offset','velocity'):
            if len(t[key])!=3:raise ValueError('Expected 3-vector')
            for x in t[key]:bounded(x,-50,50)
    if 'physics_mode' in profile:
        mode=profile['physics_mode']
        if (mode not in ('CPU_PGS','CPU_TGS','GPU_PGS','GPU_TGS')
                or profile.get('scene') not in (('Default','SoftPenetrationTest','ClothMaterials') if mode.startswith('GPU') else ('Default',))
                or profile.get('pause_simulation',True) or len(profile.get('variants',[]))!=1
                or set(profile)&{'temporary_prefabs','temporary_generator','preview_prefab','surface_test','objects'}):
            raise ValueError('Invalid physics benchmark')
    if 'placement_test' in profile:
        if (profile.get('scene')!='Default' or profile['placement_test'] not in ('cloth','bubble','volume')
                or len(profile.get('variants',[]))!=1 or set(profile)&{'surface_test','temporary_prefabs','preview_prefab','temporary_generator','physics_mode'}):
            raise ValueError('Invalid placement test')
    if 'cloth_drop' in profile:
        if (profile.get('scene')!='ClothMaterials' or profile['cloth_drop'] not in ('reference','flight','controls','reference_time','flight_time')
                or profile.get('pause_simulation',True) or len(profile.get('variants',[]))!=1
                or set(profile)&{'temporary_prefabs','temporary_generator','preview_prefab','surface_test','cloth_drag','cloth_stack','physics_mode'}):
            raise ValueError('Invalid cloth drop')
    if 'cloth_tuning' in profile:
        if 'cloth_stack' not in profile or profile['cloth_tuning'] not in ('12x2','8x2','8x1','6x1','8x1-native'):
            raise ValueError('Invalid cloth tuning')
    if 'cloth_stack' in profile:
        if (profile.get('scene')!='ClothMaterials' or profile['cloth_stack'] not in ('geometry','timing')
                or profile.get('pause_simulation',True) or len(profile.get('variants',[]))!=1
                or set(profile)&{'temporary_prefabs','temporary_generator','preview_prefab','surface_test','cloth_drag'}):
            raise ValueError('Invalid cloth stack')
    if 'cloth_fold' in profile and ('cloth_drag' not in profile or type(profile['cloth_fold']) is not bool or profile.get('cloth_throw')):
        raise ValueError('Invalid cloth fold')
    if 'cloth_throw' in profile and ('cloth_drag' not in profile or type(profile['cloth_throw']) is not bool):
        raise ValueError('Invalid cloth throw')
    if 'cloth_drag' in profile:
        if (profile.get('scene')!='ClothMaterials' or profile['cloth_drag'] not in ('Silk','Cotton','Denim','Leather')
                or profile.get('pause_simulation',True) or len(profile.get('variants',[]))!=1
                or set(profile)&{'temporary_prefabs','temporary_generator','preview_prefab','surface_test'}):
            raise ValueError('Invalid cloth drag')
    if 'surface_test' in profile:
        test=profile['surface_test']
        if (not isinstance(test,dict) or set(test)-{'tension','gasDensity','interaction','linearDamping','collisionLoss','filmStiffness','damping','launch'}!={'count','squeeze','sheet','pressure','volume'}
                or type(test['count']) is not int or not 0<=test['count']<=16
                or test['sheet'] is not False or type(test['squeeze']) is not bool
                or profile.get('pause_simulation',True) or set(profile)&{'temporary_prefabs','temporary_generator','preview_prefab'}):
            raise ValueError('Invalid surface test')
        if 'interaction' in test and (test['count'] != 1 or test['interaction'] not in ('drag','edit','drift','freeze','release')):
            raise ValueError('Invalid surface interaction')
        bounded(test.get('tension',.03),.005,.09)
        for key,lo,hi in [('gasDensity',.01,5),('linearDamping',0,8),('collisionLoss',0,1),('filmStiffness',.05,500),('damping',0,8),('launch',0,5)]:
            if key in test:bounded(test[key],lo,hi)
        bounded(test['pressure'],0,6);bounded(test['volume'],0,1)
    if 'temporary_generator' in profile:
        g=profile['temporary_generator']
        if ('temporary_prefabs' in profile or 'preview_prefab' in profile or not profile.get('pause_simulation',True)
                or not isinstance(g,dict) or set(g)!={'type','position','size','count','seed','options'}
                or not isinstance(g['type'],str) or not 0<len(g['type'].encode())<128
                or type(g['count']) is not int or not 1<=g['count']<=1024
                or type(g['seed']) is not int or not 0<=g['seed']<=2147483647 or not isinstance(g['options'],dict)):
            raise ValueError('Invalid temporary generator')
        for field in ('position','size'):
            validate_camera(dict(position=g[field],yaw=0,pitch=0,fov=60))
        if any(not 0<x<=1000 for x in g['size']):raise ValueError('Invalid generator size')
    if 'particle_test' in profile and (profile.get('scene')!=('GasTest' if profile['particle_test'] in ('gasboth','gasswap','gasverify','gasjet','waternear','waterfar','gasfar') else 'WaterSandTest') or profile.get('pause_simulation',True)!=(profile['particle_test'] in ('waternear','waterfar'))
            or profile['particle_test'] not in ('water','sand','mixed','points','spray','beach','placement','shot','thresholds','densewater','sparsemix','sparseoutside','gasboth','gasswap','gasverify','gasjet','waternear','waterfar','gasfar') or len(profile['variants'])!=1):
        raise ValueError('Invalid particle test')
    cuda_test='cuda_diagnostics' in profile
    if cuda_test and (profile['cuda_diagnostics'] not in ('sync','sync_no_pairs','async','async_no_pairs')
                      or profile.get('pause_simulation',True) or profile.get('scene')!='Default'
                      or len(profile.get('variants',[]))!=1 or set(profile)&{'physics_mode','temporary_generator','preview_prefab'}):
        raise ValueError('Invalid CUDA diagnostics')
    if 'temporary_prefabs' in profile:
        items=profile['temporary_prefabs']
        if 'preview_prefab' in profile or not (cuda_test or profile.get('pause_simulation',True)) or not isinstance(items,list) or not 1<=len(items)<=1024:
            raise ValueError('Expected 1..1024 temporary prefabs with paused simulation')
        if cuda_test and (len(items)>32 or any(not isinstance(x,dict) or set(x)!={'name','position'} for x in items)):
            raise ValueError('Expected simple CUDA test prefabs')
        for item in items:
            if not isinstance(item,dict) or set(item)-{'pbr','collision_roundtrip'}!={'name','position'} or not isinstance(item['name'],str) or not 0<len(item['name'].encode())<128:
                raise ValueError('Invalid temporary prefab')
            validate_camera(dict(position=item['position'],yaw=0,pitch=0,fov=60))
            if 'collision_roundtrip' in item and (len(items)>12 or item['collision_roundtrip'] not in ('original','rotated','box','convex','compound','none','static')):
                raise ValueError('Invalid collision check')
            if 'pbr' in item:
                if not isinstance(item['pbr'],list) or len(item['pbr'])!=5:
                    raise ValueError('Expected [r,g,b,roughness,metallic]')
                for x in item['pbr']:bounded(x,0,1)
    if 'preview_prefab' in profile:
        preview=profile['preview_prefab']
        if not profile.get('pause_simulation',True) or not isinstance(preview,dict) or set(preview)-{'panel','panel_only','prefetch','material','ground_size','scale','rotation'}!={'name','position'} or type(preview.get('panel',False)) is not bool:
            raise ValueError('Preview requires paused simulation, name and position')
        if not isinstance(preview['name'],str) or not 0<len(preview['name'].encode())<128:raise ValueError('Invalid preview prefab')
        if 'prefetch' in preview and (type(preview['prefetch']) is not bool or not preview.get('panel')):raise ValueError('prefetch requires panel')
        if 'panel_only' in preview and (type(preview['panel_only']) is not bool or not preview.get('panel')):raise ValueError('panel_only requires panel')
        if 'scale' in preview or 'rotation' in preview:
            if preview['name']!='Cube' or preview.get('panel'):raise ValueError('Transform requires a scene Cube preview')
            for key in ('scale','rotation'):
                if key in preview:validate_camera(dict(position=preview[key],yaw=0,pitch=0,fov=60))
            for x in preview.get('scale',[]):bounded(x,.001,1000)
        if 'ground_size' in preview and (preview['name']!='Ground' or type(preview['ground_size']) not in (int,float) or not .1<=preview['ground_size']<=2000):raise ValueError('Invalid Ground size')
        if 'material' in preview and (not isinstance(preview['material'],str) or not 0<len(preview['material'].encode())<128):raise ValueError('Invalid preview material')
        validate_camera(dict(position=preview['position'],yaw=0,pitch=0,fov=60))
    if profile.keys()-fields:raise ValueError('Unsupported profile field')
    if not isinstance(profile['scene'],str) or not 0<len(profile['scene'])<128:raise ValueError('Invalid scene')
    if 'camera' in profile:validate_camera(profile['camera'])
    for key,low,high in [('sample_frames',16,3000),('warmup_frames',8,3000)]:
        if type(profile[key]) is not int:raise ValueError(key+' must be integer')
        bounded(profile[key],low,high)
    bounded(profile['warmup_seconds'],.1,10);bounded(profile['timeout_seconds'],2,180)
    if profile.get('settings_base','current') not in {'current','defaults'}:raise ValueError('Invalid settings_base')
    for key in ['pause_simulation','require_stable_image','sample_luma']:
        if key in profile and type(profile[key]) is not bool:raise ValueError('Invalid boolean option')
    if profile.get('fixed_time') is not None:bounded(profile['fixed_time'],0,1e6)
    validate_settings(profile.get('settings',{}));validate_objects(profile.get('objects',[]))
    variants=profile['variants']
    if not isinstance(variants,list) or not 1<=len(variants)<=8:raise ValueError('Expected 1 to 8 variants')
    names=set()
    for variant in variants:
        if variant.keys()-{'name','settings','camera','camera_path','objects','expected_passes'}:raise ValueError('Unsupported variant field')
        name=variant['name']
        if not isinstance(name,str) or not 0<len(name)<40 or any(c not in 'abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-' for c in name) or name in names:raise ValueError('Invalid variant name')
        names.add(name);validate_settings(variant.get('settings',{}));validate_objects(variant.get('objects',[]))
        if 'camera' in variant:validate_camera(variant['camera'])
        expected=variant.get('expected_passes',{})
        if not isinstance(expected,dict) or any(len(k)>=128 or type(v) is not bool for k,v in expected.items()):raise ValueError('Invalid pass assertions')
        if 'camera_path' in variant:
            points=variant['camera_path']
            if not isinstance(points,list) or not 2<=len(points)<=64:raise ValueError('Invalid camera path')
            previous=-1
            for point in points:
                validate_camera(point);bounded(point['t'],0,1)
                if point['t']<=previous:raise ValueError('Camera path times must increase')
                previous=point['t']
            if points[0]['t']!=0 or points[-1]['t']!=1:raise ValueError('Path must span 0 to 1')
    comparison=profile.get('comparison')
    if comparison:
        for key in ['reference','candidate','repeat']:
            value=comparison.get(key,0 if key=='reference' else 1 if key=='candidate' else None)
            if value is not None and (type(value) is not int or not 0<=value<len(variants)):raise ValueError('Comparison index out of range')
        for key in ['min_effect_mae','max_effect_mae','max_control_mae']:
            if key in comparison:bounded(comparison[key],0,255)
        if 'expect_change' in comparison and type(comparison['expect_change']) is not bool:raise ValueError('Invalid comparison assertion')


def read_ppm(path):
    data = path.read_bytes()
    header, width_height, maximum, pixels = data.split(b'\n', 3)
    if header != b'P6' or maximum != b'255':
        raise ValueError('Unexpected PPM format')
    width, height = map(int, width_height.split())
    if width <= 0 or height <= 0 or len(pixels) != width*height*3:
        raise ValueError('Incomplete PPM image')
    return width, height, pixels


def png(path, width, height, pixels):
    def chunk(name, data):
        return struct.pack('>I', len(data))+name+data+struct.pack('>I', zlib.crc32(name+data) & 0xffffffff)
    rows = b''.join(b'\0'+pixels[y*width*3:(y+1)*width*3] for y in range(height))
    path.write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, 2, 0, 0, 0))+
                     chunk(b'IDAT', zlib.compress(rows))+chunk(b'IEND', b''))


def compare(result, report_dir):
    variants=result['variants'];profile=result['profile']
    if len(variants)!=len(profile['variants']):raise ValueError('Missing variant results')
    images=[]
    for i,variant in enumerate(variants):
        expected=profile['variants'][i]
        if variant.get('name')!=expected['name'] or variant.get('settings',{})!=expected.get('settings',{}) or variant['samples']!=profile['sample_frames']:raise ValueError('Variant did not match profile')
        for name,present in expected.get('expected_passes',{}).items():
            if (name in variant.get('observed_passes',[]))!=present:raise ValueError('Render pass assertion did not match')
        image=read_ppm(report_dir/(str(i)+'.ppm'))
        if images and image[:2]!=images[0][:2]:raise ValueError('Resolution changed')
        images.append(image);png(report_dir/(str(i)+'.png'),*image)
    limits=profile.get('comparison')
    if not limits:return dict(status='captured',scope='Observation only; no correctness assertions configured')
    reference=limits.get('reference',0);candidate=limits.get('candidate',1);repeat=limits.get('repeat')
    def mae(a,b):return sum(abs(x-y) for x,y in zip(images[a][2],images[b][2]))/len(images[a][2])
    effect=mae(reference,candidate);control=mae(reference,repeat) if repeat is not None else None
    signal=effect>=limits.get('min_effect_mae',.02) if limits.get('expect_change',True) else effect<=limits.get('max_effect_mae',.1)
    stable=control<=limits.get('max_control_mae',.1) if control is not None else None
    width,height,_=images[0]
    combined=b''.join(images[reference][2][y*width*3:(y+1)*width*3]+images[candidate][2][y*width*3:(y+1)*width*3] for y in range(height))
    png(report_dir/'comparison.png',width*2,height,combined)
    performance=dict(status='unavailable',reason='Need repeated reference and sufficient GPU samples',gpu_delta_ms=None)
    gpu=[v.get('timings',{}).get('scene_gpu') for v in variants]
    if repeat is not None and all(gpu[i] and gpu[i].get('count',0)>=profile['sample_frames']*.5 for i in [reference,candidate,repeat]):
        first,last=gpu[reference]['mean_ms'],gpu[repeat]['mean_ms'];drift=abs(first-last)/max(first,last,.1)
        acceptable=drift<=.2
        performance=dict(status='measured' if acceptable else 'inconclusive',reason='Repeated GPU references agree within 20%' if acceptable else 'GPU references drifted by more than 20%',control_drift_fraction=drift,gpu_delta_ms=gpu[candidate]['mean_ms']-(first+last)*.5 if acceptable else None,shared_gpu_load_isolated=False)
    return dict(status='passed' if signal and stable is not False else 'inconclusive',effect_mae_8bit=effect,repeat_reference_mae_8bit=control,effect_detected=signal,repeated_control_stable=stable,scope='Configured image assertions only; performance is separate',performance=performance,interpretation='Evidence for this experiment, not automatic proof of root cause or visual correctness')

def select_endpoint(pid=None):
    # An explicit PID may be between two status-file publications.
    # Retry discovery only, never replay an already submitted command.
    for _ in range(5):
        candidates=[s for s in discover() if pid is None or s['pid']==pid]
        if candidates or pid is None:break
        time.sleep(.04)
    if len(candidates)!=1:raise ValueError('Expected one live engine endpoint; use --pid. Found: '+str([s['pid'] for s in candidates]))
    return candidates[0]

def inspect_scene(pid=None):
    status=select_endpoint(pid);endpoint=Path(status['endpoint']);lock=endpoint/'client.lock'
    try:descriptor=os.open(lock,os.O_CREAT|os.O_EXCL|os.O_WRONLY)
    except FileExistsError:raise ValueError('Runtime endpoint is owned by another client')
    try:
        os.close(descriptor);request=dict(id=uuid.uuid4().hex,session=status['session'],command='inspect');atomic_json(endpoint/'request.json',request)
        deadline=time.monotonic()+10
        while time.monotonic()<deadline:
            file=endpoint/'response.json'
            if file.exists():
                response=read_json(file)
                if response.get('id')==request['id']:
                    if response.get('status')!='inspected':raise RuntimeError(response.get('error','Inspection failed'))
                    return response
            if read_json(endpoint/'status.json')['session']!=status['session']:raise RuntimeError('Runtime session changed')
            time.sleep(.05)
        raise TimeoutError('Scene inspection timed out')
    finally:lock.unlink(missing_ok=True)


def run_profile(profile_path, report_dir, pid=None):
    profile = read_json(profile_path)
    validate_profile(profile)
    status = select_endpoint(pid)
    if profile['scene']=='@current':profile['scene']=status.get('scene','')
    if 'camera' not in profile:profile['camera']=status.get('camera')
    validate_profile(profile)
    if status['busy']:
        raise ValueError('Engine is already running a probe')
    endpoint = Path(status['endpoint'])
    lock = endpoint/'client.lock'
    try:
        descriptor = os.open(lock, os.O_CREAT|os.O_EXCL|os.O_WRONLY)
    except FileExistsError:
        raise ValueError('Another client owns the runtime endpoint; inspect stale lock before removing it')
    request = dict(id=uuid.uuid4().hex, session=status['session'], command='run', profile=profile)
    if len(json.dumps(request,ensure_ascii=False).encode('utf8'))>=256*1024:
        os.close(descriptor)
        lock.unlink(missing_ok=True)
        raise ValueError('Runtime request must be smaller than 256 KiB')
    report_dir = report_dir.resolve()
    report_created = False
    request_sent = False
    try:
        with os.fdopen(descriptor, 'w') as file:
            file.write(str(os.getpid()))
        report_dir.mkdir(parents=True, exist_ok=False)
        report_created = True
        atomic_json(report_dir/'request.json', request)
        atomic_json(report_dir/'connection.json', status)
        atomic_json(endpoint/'request.json', request)
        request_sent = True
        deadline = time.monotonic()+profile['timeout_seconds']+10
        result = None
        while time.monotonic() < deadline:
            current = read_json(endpoint/'status.json')
            if current['session'] != request['session']:
                raise RuntimeError('Engine module reloaded during probe; results are invalid')
            response = endpoint/'response.json'
            if response.exists():
                candidate = read_json(response)
                if candidate.get('id') == request['id']:
                    result = candidate
                    break
            time.sleep(.05)
        if result is None:
            raise TimeoutError('Runtime probe timed out; engine may be minimized, stalled or unavailable')
        if result.get('status') != 'completed':
            raise RuntimeError(result.get('error', 'Runtime test failed'))
        source = endpoint/'runs'/request['id']
        for i in range(len(profile['variants'])):
            for extension in ('ppm', 'csv'):
                shutil.copyfile(source/(str(i)+'.'+extension), report_dir/(str(i)+'.'+extension))
            if profile.get('preview_prefab',{}).get('panel'):
                panel = source/(str(i)+'-panel.ppm')
                png(report_dir/(str(i)+'-panel.png'),*read_ppm(panel))
        if 'blast_test' in profile and (source/'debris.csv').is_file():
            shutil.copyfile(source/'debris.csv', report_dir/'debris.csv')
        if result.get('takeover_image')=='takeover.ppm':
            shutil.copyfile(source/'takeover.ppm',report_dir/'takeover.ppm')
            png(report_dir/'takeover.png',*read_ppm(report_dir/'takeover.ppm'))
        comparison = compare(result, report_dir)
        result['comparison'] = comparison
        result['connection'] = status
        atomic_json(report_dir/'result.json', result)
        print(json.dumps(comparison, ensure_ascii=False, indent=2))
        print('Report: ' + str(report_dir/'result.json'))
        return 0 if comparison['status'] in {'passed','captured'} else 1
    except BaseException as error:
        if report_created:
            atomic_json(report_dir/'failure.json', dict(status='failed', error=str(error), request_id=request['id']))
        try:
            if request_sent:
                atomic_json(endpoint/'request.json', dict(id=request['id'], session=request['session'], command='cancel'))
        except OSError:
            pass
        raise
    finally:
        lock.unlink(missing_ok=True)
