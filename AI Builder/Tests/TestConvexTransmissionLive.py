"""Compare scene/HDR exits for isolated real diamond meshes in an existing window.

Temporary catalog registration only; never save the user's scene. Explicit
--allow-scene-rebuild acknowledges losing unsaved runtime objects on switching.
"""
from pathlib import Path
import argparse, json, os, shutil, subprocess, sys, time, uuid

ROOT = Path(__file__).resolve().parents[2]
p = argparse.ArgumentParser(description=__doc__)
p.add_argument('--pid', type=int, required=True)
p.add_argument('--output', type=Path, required=True)
p.add_argument('--allow-scene-rebuild', action='store_true')
a = p.parse_args()
if not a.allow_scene_rebuild:
    p.error('Scene rebuild authorization required')
out = a.output.resolve()
if out.is_relative_to(ROOT):
    p.error('Use an external output directory')
out.mkdir(parents=True, exist_ok=False)
name = '__ConvexTransmission_' + uuid.uuid4().hex[:10]
folder = ROOT/'Assets/Scripts/Scene/Test'/name
catalog = ROOT/'Assets/Scripts/Config/Game.lua'
original = catalog.read_bytes()
line = f'        {{name = "{name}", file = "Scene/Test/{name}/data/scene.json"}},\n'
records = []

def call(function, args, result=None):
    value = dict(call=function, args=args)
    if result:
        value['result'] = result
    records.append(value)

def ref(value):
    return {'$object': value}

call('create_camera', ['Camera', 0, 4, 16], 'camera')
call('set_camera', [ref('camera'), dict(position=[0, 4, 16], yaw=-90, pitch=-3, fov=45)])
call('set_active_camera', [ref('camera')])
call('create_light', ['Sun', 0, 0, 0], 'sun')
call('set_active_light', [ref('sun')])
for label, prefab, position, scale in [
        ('floor', 'Ground', [0, 0, 0], [40, 1, 40]),
        ('receiver', 'Cube', [0, 4, -5], [15, 8, .2]),
        ('large', '大钻石', [-2, 3, 0], [1.5, 1.5, 1.5]),
        ('small', '小钻石', [2, 3, 0], [1.5, 1.5, 1.5])]:
    call('spawn', [prefab, *position, 1, True], label)
    call('set_scale', [ref(label), *scale])
    call('set_static', [ref(label), True])
call('set_material', [ref('receiver'), 'material.standard', dict(color=[.8, .03, .02], roughness=.5)])
generated = b''
try:
    (folder/'data').mkdir(parents=True, exist_ok=False)
    (folder/'data/scene.json').write_text(json.dumps(dict(
        format='scene-definition', version=1, sceneGroup='Test', construction=records),
        ensure_ascii=False), encoding='utf-8')
    source = original.decode('utf-8').replace('\r\n', '\n')
    assert source.count('    scenes = {') == 1
    generated = source.replace('    scenes = {\n', '    scenes = {\n'+line).encode('utf-8')
    catalog.write_bytes(generated)
    time.sleep(1.5)
    profile = dict(scene=name, settings_base='current', pause_simulation=True,
                   require_stable_image=False, warmup_frames=48, warmup_seconds=1,
                   sample_frames=48, timeout_seconds=180,
                   settings=dict(ray_tracing=True, sky_environment='museum'),
                   camera=dict(position=[0, 4, 16], yaw=-90, pitch=-3, fov=45),
                   variants=[dict(name='scene_exit', settings=dict(sample_hdr=False),
                                  expected_passes=dict(RayInputs=True)),
                             dict(name='hdr_exit', settings=dict(sample_hdr=True),
                                  expected_passes=dict(RayInputs=True))])
    path = out/'profile.json'
    path.write_text(json.dumps(profile), encoding='utf-8')
    subprocess.run([sys.executable, str(ROOT/'UtilitiesTools/AIBuilder.py'), 'live',
                    '--pid', str(a.pid), '--profile', str(path), '--report-dir', str(out/'capture')],
                   cwd=ROOT, env=dict(os.environ, PYTHONIOENCODING='utf-8'), check=True)
    data = json.loads((out/'capture/result.json').read_text(encoding='utf-8'))
    assert data['status'] == 'completed'
    for v in data['variants']:
        assert v['hardware_ray_tracing']
        assert 'convex eligible 2 instances | isolated accelerated 2' in v['ray_status'], v['ray_status']
        expected = 'scene tracing' if v['name'] == 'scene_exit' else 'HDR'
        assert 'Transmission exit: '+expected in v['ray_status']
        print(v['name'], 'PASS real meshes eligible independently of HDR', flush=True)
finally:
    current = catalog.read_bytes()
    if generated and current == generated:
        catalog.write_bytes(original)
    elif generated:
        catalog.write_text(current.decode('utf-8').replace('\r\n', '\n').replace(line, ''), encoding='utf-8')
    assert folder.resolve().parent == (ROOT/'Assets/Scripts/Scene/Test').resolve()
    if folder.exists():
        shutil.rmtree(folder)
