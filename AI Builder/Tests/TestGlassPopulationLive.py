"""Fixed glass populations in an existing engine; never starts another window.

Temporarily registers generated scene archives, captures through RuntimeProbe,
then restores the catalog and removes the generated assets. Switching scenes
rebuilds unsaved objects: --allow-scene-rebuild is intentionally required.
"""
from pathlib import Path
import argparse
import copy
import json
import math
import os
import shutil
import subprocess
import sys
import time
import uuid

ROOT = Path(__file__).resolve().parents[2]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--pid', required=True, type=int)
    parser.add_argument('--output', required=True, type=Path)
    parser.add_argument('--counts', nargs='+', type=int, default=[40, 160, 1000])
    parser.add_argument('--frames', type=int, default=96)
    parser.add_argument('--allow-scene-rebuild', action='store_true')
    parser.add_argument('--motion', action='store_true', help='Move and rotate the camera during capture')
    args = parser.parse_args()
    if not args.allow_scene_rebuild:
        parser.error('Scene switching discards unsaved objects; authorize with --allow-scene-rebuild')
    if any(n < 1 or n > 2000 for n in args.counts) or not 16 <= args.frames <= 512:
        parser.error('Population must be 1..2000; frames must be 16..512')
    output = args.output.resolve()
    if output.is_relative_to(ROOT):
        parser.error('Use an output directory outside the project')
    output.mkdir(parents=True, exist_ok=False)
    env = dict(os.environ, PYTHONIOENCODING='utf-8')
    tool = ROOT / 'UtilitiesTools/AIBuilder.py'

    def inspect():
        result = subprocess.run([sys.executable, str(tool), 'live-inspect', '--pid', str(args.pid)],
                                check=True, capture_output=True, encoding='utf-8', env=env)
        return json.loads(result.stdout)

    before = inspect()
    (output / 'before.json').write_text(json.dumps(before, ensure_ascii=False, indent=2), encoding='utf-8')
    base = json.loads((ROOT / 'Assets/Scripts/Scene/Test/Default/data/scene.json').read_text(encoding='utf-8'))
    prototype = next(o for o in base['objects'] if o['name'] == 'Cube' and o.get('mesh'))
    catalog = ROOT / 'Assets/Scripts/Config/Game.lua'
    original = catalog.read_bytes()
    (output / 'catalog-original.lua').write_bytes(original)
    token = uuid.uuid4().hex[:10]
    names, folders, lines = [], [], []
    generated = b''
    reports = []
    try:
        for count in args.counts:
            nx, nz, ny = {40: (5, 4, 2), 160: (10, 8, 2), 1000: (10, 10, 10)}.get(
                count, (math.ceil(count ** (1 / 3)),) * 3)
            name = f'__GlassPerf_{token}_{count}'
            folder = ROOT / 'Assets/Scripts/Scene/Test' / name
            if folder.exists():
                raise RuntimeError('Temporary fixture already exists')
            folders.append(folder)
            (folder / 'data').mkdir(parents=True)
            scene = copy.deepcopy(base)
            scene['objects'] = [o for o in scene['objects'] if o['name'] != 'Cube']
            for i in range(count):
                x, z, y = i % nx, (i // nx) % nz, i // (nx * nz)
                position = [(x - (nx - 1) / 2) * 1.18, .5 + y * .9995, (z - (nz - 1) / 2) * 1.04]
                obj = copy.deepcopy(prototype)
                obj.update(id=100000 + i, index=len(scene['objects']), name=f'Glass_{i}', parentId=0,
                           persistentId=str(uuid.uuid5(uuid.NAMESPACE_URL, f'glass-population/{count}/{i}')),
                           rigidBody=None)
                obj['transform'] = dict(position=position, rotationDegrees=[0, 0, 0], scale=[1, 1, 1])
                obj['rigidSourceTransform'] = copy.deepcopy(obj['transform'])
                obj['mesh']['color'] = [1, 1, 1]
                obj['mesh']['material'].update(id='material.glass.clear', metallic=0, roughness=.04,
                                               transmission=1, ior=1.5, thickness=.5)
                scene['objects'].append(obj)
            (folder / 'data/scene.json').write_text(json.dumps(scene, ensure_ascii=False), encoding='utf-8')
            names.append((name, count, nx, nz, ny))
            lines.append(f'        {{name = "{name}", file = "Scene/Test/{name}/data/scene.json"}},\n')
        source = original.decode('utf-8').replace('\r\n', '\n')
        if source.count('    scenes = {') != 1:
            raise RuntimeError('Cannot identify catalog insertion point')
        generated = source.replace('    scenes = {\n', '    scenes = {\n' + ''.join(lines), 1).encode('utf-8')
        catalog.write_bytes(generated)
        time.sleep(1.25)  # Let the existing catalog file watcher observe the new fixtures.
        for name, count, nx, nz, ny in names:
            distance = nz * 1.04 / 2 + max(nx * 1.18 / (2 * math.tan(math.pi / 6) * 1.6),
                                          ny / (2 * math.tan(math.pi / 6))) * 1.2 + 2
            target_y = ny * .9995 / 2
            camera = dict(position=[0, target_y + distance * .22, distance], yaw=-90,
                          pitch=-math.degrees(math.atan(.22)), fov=60)
            profile = dict(scene=name, camera=camera, settings_base='current', pause_simulation=True,
                           require_stable_image=False, warmup_frames=64, warmup_seconds=1,
                           sample_frames=args.frames, timeout_seconds=180,
                           variants=[dict(name='glass_population', settings=dict(ray_tracing=True,
                                          gi_mode='radiance_cascades'), expected_passes=dict(RayInputs=True))])
            if args.motion:
                end = dict(camera, position=[nx*.16, camera['position'][1], distance*.8], yaw=-98)
                profile['variants'][0]['camera_path'] = [dict(camera, t=0), dict(end, t=1)]
            profile_file = output / f'profile-{count}.json'
            profile_file.write_text(json.dumps(profile, indent=2), encoding='utf-8')
            report_dir = output / f'count-{count}'
            subprocess.run([sys.executable, str(tool), 'live', '--pid', str(args.pid), '--profile',
                            str(profile_file), '--report-dir', str(report_dir)], check=True, env=env)
            result = json.loads((report_dir / 'result.json').read_text(encoding='utf-8'))
            variant = result['variants'][0]
            if not variant['hardware_ray_tracing'] or variant['scene_triangles'] < count * 12:
                raise RuntimeError('Population not visible or hardware tracing not active')
            reports.append(dict(count=count, frame=variant['timings']['frame'],
                                gpu=variant['timings']['scene_gpu'], ray_status=variant['ray_status']))
            (output / 'measurements.json').write_text(json.dumps(reports, indent=2), encoding='utf-8')
            print(f"GLASS {count}: frame={variant['timings']['frame']['mean_ms']:.3f} ms; "
                  f"GPU={variant['timings']['scene_gpu']['mean_ms']:.3f} ms", flush=True)
    finally:
        current = catalog.read_bytes()
        if current == generated:
            catalog.write_bytes(original)
        elif generated:
            # Preserve concurrent user edits; remove only our exact registration lines.
            text = current.decode('utf-8').replace('\r\n', '\n')
            for line in lines:
                text = text.replace(line, '')
            catalog.write_bytes(text.encode('utf-8'))
        for folder in folders:
            if folder.resolve().parent != (ROOT / 'Assets/Scripts/Scene/Test').resolve():
                raise RuntimeError('Temporary cleanup escaped the scene directory')
            shutil.rmtree(folder)


if __name__ == '__main__':
    main()
