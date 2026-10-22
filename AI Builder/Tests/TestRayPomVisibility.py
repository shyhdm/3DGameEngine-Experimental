"""Manual POM primary-visibility regression in the existing POMTest window.

Temporarily makes the sphere red to measure its visible silhouette, independently
of ray/raster lighting differences. Does not test secondary-ray POM intersections.
Never creates an engine window; live control restores all temporary edits.
"""
import argparse
import copy
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'UtilitiesTools'))
import LiveProbe


def red_mask(path):
    width, height, pixels = LiveProbe.read_ppm(path)
    return {(k % width, k // width) for k in range(width * height)
            if pixels[k*3] > pixels[k*3+1]*1.6+20
            and pixels[k*3] > pixels[k*3+2]*1.6+20}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--pid', type=int, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=False)
    initial = LiveProbe.inspect_scene(args.pid)
    snapshot = initial['snapshot']
    if snapshot['scene'] != 'POMTest':
        raise AssertionError('POMTest must already be open')
    LiveProbe.atomic_json(out / 'before.json', initial)
    fixture = LiveProbe.read_json(ROOT / 'AI Builder/Profiles/pom-sphere.json')
    surface = next(t for t in snapshot['terrain_textures'] if t['id'] == 'rocky_sand')
    terrain = {k: surface[k] for k in ('tile_meters', 'height_meters', 'normal_strength',
                                      'roughness_scale', 'roughness_offset')}
    terrain.update(layer=14, position=[0, 0, 0], radius=20, pom=True,
                   tile_meters=4, height_meters=.154)
    objects = [dict(name='POM Ground', terrain=terrain),
               dict(name='POM Sphere', material=dict(color=[1, 0, 0], roughness=1, metallic=0))]
    checks = []
    for aa in ('off', 'taa'):
        def variant(name, ray, pom=True):
            edits = copy.deepcopy(objects)
            edits[0]['terrain']['pom'] = pom
            return dict(name=name, settings=dict(ray_tracing=ray), objects=edits,
                        expected_passes={'RayInputs': ray, 'AAInputs': aa == 'taa'})
        profile = dict(scene='@current', settings_base='current',
                       settings=dict(aa=aa, bloom=False, lens_flare=False, ao=False),
                       camera=fixture['camera'], sample_frames=24, warmup_frames=32,
                       warmup_seconds=1, timeout_seconds=150, fixed_time=0,
                       pause_simulation=True, require_stable_image=False,
                       variants=[variant('ray_pom', True), variant('raster_pom', False),
                                 variant('ray_flat', True, False), variant('ray_pom_repeat', True)])
        config = out / f'{aa}.json'
        LiveProbe.atomic_json(config, profile)
        destination = out / aa
        if LiveProbe.run_profile(config, destination, args.pid):
            raise AssertionError('Capture failed')
        ray, raster, flat, repeat = [red_mask(destination / f'{i}.ppm') for i in range(4)]
        if min(len(ray), len(raster), len(flat), len(repeat)) < 1000:
            raise AssertionError('Sphere mask too small to verify occlusion')
        mismatch = len(ray ^ raster) / len(ray | raster)
        drift = len(ray ^ repeat) / len(ray | repeat)
        effect = len(ray ^ flat)
        check = dict(aa=aa, ray_raster_mask_difference=mismatch,
                     repeat_mask_difference=drift, pom_flat_changed_pixels=effect)
        checks.append(check)
        if mismatch > .01 or drift > .01 or effect < 100:
            raise AssertionError(f'POM visibility mismatch: {check}')
        current = LiveProbe.inspect_scene(args.pid)
        LiveProbe.atomic_json(out / f'after-{aa}.json', current)
        if current['session'] != initial['session']:
            raise AssertionError('Module reloaded during the test')
        for field in ('scene', 'camera', 'objects', 'settings', 'terrain_textures'):
            if current['snapshot'][field] != snapshot[field]:
                raise AssertionError(f'Original {field} was not restored')
    LiveProbe.atomic_json(out / 'result.json', dict(status='passed', checks=checks,
                          scope='Primary raster visibility only; secondary rays still use BVH geometry',
                          engine_pid=args.pid, original_state_restored=True))
    print('PASS: ray/raster POM silhouettes, flat-depth negative control, repeated control and state restoration for AA off/TAA')


if __name__ == '__main__':
    main()
