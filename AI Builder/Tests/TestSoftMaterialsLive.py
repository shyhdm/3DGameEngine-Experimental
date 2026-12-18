"""Verify two SoftMaterials live reports: paused, then running after settling."""
import json
import math
from pathlib import Path
import sys

expected = {'橡胶': ('Rubber', .5, .45, .03), '果冻': ('Jelly', .006, .42, .01),
            '普通海绵': ('Sponge', .03, .1, .1), '记忆海绵': ('Sponge', .03, .1, .5)}


def sample(folder, paused):
    report = json.loads((Path(folder)/'result.json').read_text('utf8'))
    assert report['status'] == 'completed' and report['profile']['scene'] == 'SoftMaterials'
    assert report['profile']['pause_simulation'] == paused
    bodies = report['variants'][0]['soft_bodies']
    assert len(bodies) == len(expected) and {b['name'] for b in bodies} == expected.keys()
    slots = {body['name']: body['slot'] for body in bodies}
    assert slots['普通海绵'] == slots['记忆海绵']
    for body in bodies:
        model, *coefficients = expected[body['name']]
        assert body['imported'] and not body['material'].startswith('material.soft.'), body
        assert model+'.glb' in body['slot'] and body['slot'].endswith('#0'), body
        for key, value in zip(('stiffness','poisson','damping'),coefficients):
            assert math.isclose(body[key],value,abs_tol=1e-6), body
        for lo,hi in zip(body['low'],body['high']):
            assert math.isfinite(lo) and math.isfinite(hi) and .5 < hi-lo < 1.8, body
    return {b['name']:b['low'][1] for b in bodies}


if __name__ == '__main__':
    start = sample(sys.argv[1],True)
    settled = sample(sys.argv[2],False)
    for key in expected:
        print(key,round(start[key],4),round(settled[key],4))
        assert -.09 < settled[key] < .05 and start[key]-settled[key] > .03
