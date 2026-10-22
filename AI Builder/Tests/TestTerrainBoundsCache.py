"""Manual GPU cache regression in the existing POMTest window; never launches an engine.

Loads two previously unused materials in turn, returns to rocky_sand, and checks
every resident GPU bounds mip against CPU data after each growth. Temporary
terrain edits and camera/settings are restored by LiveProbe.
"""
from pathlib import Path
import argparse
import json
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'UtilitiesTools'))
import LiveProbe


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--pid', type=int, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=False)
    initial = LiveProbe.inspect_scene(args.pid)
    LiveProbe.atomic_json(out / 'before.json', initial)
    snapshot = initial['snapshot']
    if snapshot['scene'] != 'POMTest':
        raise AssertionError('Run in the existing POMTest scene')
    textures = snapshot['terrain_textures']
    selected = next(i for i, t in enumerate(textures) if t['id'] == 'rocky_sand')
    fresh = [i for i, t in enumerate(textures) if t['load_starts'] == 0][:2]
    if len(fresh) != 2:
        raise AssertionError('Need two unused materials to exercise real cache growth')
    audit = snapshot['terrain_height_bounds']
    if audit['layers'] < 1 or audit['mismatched_levels']:
        raise AssertionError(f'Initial GPU bounds are invalid: {audit}')

    def variant(name, layer):
        terrain = {k: textures[layer][k] for k in
                   ('pom', 'tile_meters', 'height_meters', 'normal_strength',
                    'roughness_scale', 'roughness_offset')}
        terrain.update(layer=layer, position=[0, 0, 0], radius=64)
        return dict(name=name, settings={}, objects=[dict(name='POM Ground', terrain=terrain)])

    audits = []
    for step, layer in enumerate(fresh):
        profile = dict(scene='@current', settings_base='current', settings={},
                       camera=snapshot['camera'], sample_frames=16, warmup_frames=32,
                       warmup_seconds=.5, timeout_seconds=150, pause_simulation=True,
                       fixed_time=0, require_stable_image=True,
                       variants=[variant('original', selected), variant('new_material', layer),
                                 variant('original_again', selected)],
                       comparison=dict(reference=0, candidate=1, repeat=2,
                                       expect_change=True, min_effect_mae=.1, max_control_mae=.2))
        config = out / f'profile-{step}.json'
        LiveProbe.atomic_json(config, profile)
        if LiveProbe.run_profile(config, out / f'growth-{step}', args.pid):
            raise AssertionError('Original POM picture changed after cache growth')
        after = LiveProbe.inspect_scene(args.pid)
        LiveProbe.atomic_json(out / f'after-{step}.json', after)
        if after['session'] != initial['session']:
            raise AssertionError('Module changed during regression')
        current = after['snapshot']
        audit = current['terrain_height_bounds']
        if audit['layers'] < snapshot['terrain_height_bounds']['layers'] + step + 1:
            raise AssertionError(f'No real cache growth: {audit}')
        if audit['levels'] != audit['layers'] * 9 or audit['mismatched_levels']:
            raise AssertionError(f'Resident GPU bounds not preserved: {audit}')
        for field in ('scene', 'camera', 'objects', 'settings', 'anisotropic_filtering'):
            if current[field] != snapshot[field]:
                raise AssertionError(f'Original {field} not restored')
        material_keys = ('pom', 'tile_meters', 'height_meters', 'normal_strength',
                         'roughness_scale', 'roughness_offset')
        for old, new in zip(textures, current['terrain_textures']):
            if any(old[k] != new[k] for k in material_keys):
                raise AssertionError('Material parameters not restored')
        audits.append(audit)
    LiveProbe.atomic_json(out / 'result.json', dict(status='passed', engine_pid=args.pid,
                          materials=[textures[i]['id'] for i in fresh], audits=audits,
                          original_state_restored=True))
    print('PASS: two real GPU cache growths, every resident height mip preserved, original picture and state restored')


if __name__ == '__main__':
    main()
