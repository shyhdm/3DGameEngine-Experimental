"""Manual existing-window test of environment-filter shader cache invalidation.

Temporarily halves only diffuse lighting in the filter source; always restores the
exact shader bytes. Never launches/restarts an engine or deliberately changes scenes.
"""
from pathlib import Path
import argparse
import json
import sys
import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'UtilitiesTools'))
import LiveProbe


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--pid', type=int, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    out = args.output.resolve(); out.mkdir(parents=True, exist_ok=False)
    original = LiveProbe.inspect_scene(args.pid)
    LiveProbe.atomic_json(out / 'before.json', original)
    snapshot = original['snapshot']
    shader = ROOT / 'Assets/Shaders/Environment/EnvironmentFilter.glsl'
    source = shader.read_bytes()
    needle = b'radiance/max(total,.0001)'
    if source.count(needle) != 1:
        raise AssertionError('Expected diffuse-only filter expression')
    profile = dict(scene='@current', settings_base='current',
                   settings=dict(ray_tracing=False, ambient=.6, ao=False, ssr=False,
                                 ssgi=False, bloom=False, lens_flare=False, fog=False, aa='off'),
                   camera=snapshot['camera'], sample_frames=16, warmup_frames=32,
                   warmup_seconds=1.5, timeout_seconds=60, fixed_time=0,
                   pause_simulation=True, require_stable_image=False,
                   variants=[dict(name='current_scene', settings={})])
    config = out / 'profile.json'; LiveProbe.atomic_json(config, profile)

    def capture(name):
        if LiveProbe.run_profile(config, out / name, args.pid):
            raise AssertionError('Capture failed')
        current = LiveProbe.inspect_scene(args.pid)
        if current['session'] != original['session'] or current['snapshot']['scene'] != snapshot['scene']:
            raise AssertionError('Window module or scene changed')
        if current['snapshot']['settings'] != snapshot['settings']:
            raise AssertionError('Original render settings were not restored')
        return LiveProbe.read_ppm(out / name / '0.ppm')

    before = capture('original')
    try:
        shader.write_bytes(source.replace(needle, needle+b'*.5'))
        dimmed = capture('dimmed')
    finally:
        shader.write_bytes(source)
    restored = capture('restored')
    if before[:2] != dimmed[:2] or before[:2] != restored[:2]:
        raise AssertionError('Viewport changed')
    a = np.frombuffer(before[2], dtype=np.uint8).astype(float)
    effect = float(np.mean(np.abs(a-np.frombuffer(dimmed[2], dtype=np.uint8))))
    repeat = float(np.mean(np.abs(a-np.frombuffer(restored[2], dtype=np.uint8))))
    if effect < .1 or repeat > .1:
        raise AssertionError(f'Filter cache failed to update/restore: effect={effect}, repeat={repeat}')
    LiveProbe.atomic_json(out / 'result.json', dict(status='passed', effect_mae_8bit=effect,
                          restored_mae_8bit=repeat, shader_bytes_restored=shader.read_bytes()==source,
                          engine_pid=args.pid, scene=snapshot['scene']))
    print('PASS: filter-only hot reload updates and restores lighting without a sky/scene change')


if __name__ == '__main__':
    main()
