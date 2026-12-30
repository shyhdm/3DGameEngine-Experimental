"""Manual regression in a running Default test scene. Never starts an engine."""
import argparse
import csv
import json
import math
from pathlib import Path
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'UtilitiesTools'))
import LiveProbe as live


def settled_debris(folder, count):
    """Validate the 60 Hz floor test using simulation steps, not rendered frames."""
    tracks = {}
    with (folder / 'debris.csv').open(encoding='utf8') as stream:
        for row in csv.DictReader(stream):
            item = {key: float(value) for key, value in row.items()}
            if not all(math.isfinite(v) for v in item.values()) or item['max_y'] < 0:
                return False
            tracks.setdefault(item['id'], []).append(item)
    if len(tracks) != count:
        return False
    for track in tracks.values():
        first = next((i for i, r in enumerate(track) if r['min_y'] <= .005), None)
        if first is None or len(track) <= first + 180:
            return False
        end = track[first + 180]
        if end['step'] != track[first]['step'] + 180:
            return False
        if math.hypot(end['vx'], end['vz']) > .05 or not track[-1]['sleeping']:
            return False
    return True


def continuous_ok(folder, case, report):
    shots = report.get('shots', [])
    if len(shots) != 5 or report['steps'] < shots[-1]['step'] + 20:
        return False
    counts = [s['pieces'] for s in shots[1:]] + [len(report['pieces'])]
    if counts != sorted(counts):
        return False
    if case == 'series-car':
        return counts[0] > 0 and counts[-1] > counts[0]
    if case == 'series-cycle':
        # The same object must regain an actor from its own subset, not a fresh 16-piece cut.
        restored = any(s['target'] == shots[1]['target'] and 1 < s.get('chunks', 0) < 16
                       and s.get('generation', 0) > 0 for s in shots[2:])
        if not restored and shots[1]['target'] in {piece['id'] for piece in report['pieces']}:
            return False
    if case == 'series-weak':
        # Broken bonds can still leave a connected graph. Require partial damage
        # before separation and decreasing health while the original actor survives.
        first = next((i for i, count in enumerate(counts) if count), -1)
        health = [s.get('min_health', -1) for s in shots[1:first+1]]
        return (first >= 1 and 2 <= counts[first] <= counts[-1] <= 16
                and 0 < health[0] < 1 and all(0 <= b <= a for a, b in zip(health, health[1:]))
                and (first == 1 or health[-1] < health[0]))
    with (folder / 'debris.csv').open(encoding='utf8') as stream:
        data = list(csv.DictReader(stream))
    if not data or not all(all(math.isfinite(float(v)) for v in row.values())
                           and float(row['max_y']) >= 0 for row in data):
        return False
    # The targeted actor must vanish, not just a different object nearby.
    retired = any(1 < s.get('chunks', 0) <= (8 if case == 'series-branch' else 16)
                  and s.get('generation', 0) > 0
                  and s['target'] not in {piece['id'] for piece in report['pieces']}
                  for s in shots[1:])
    if case == 'series-cycle':
        retired = shots[1]['target'] not in {piece['id'] for piece in report['pieces']}
    return retired and 1 < counts[0] < counts[-1] <= 16


def verify_grabs(reports):
    # Require evidence on the exact object held, not just a rising total.
    coverage = set()
    for report in reports:
        if report.get('error') or report['editing']:
            raise RuntimeError('Grab failed or ran in edit mode')
        survivors = {piece['id'] for piece in report['pieces']}
        for grip in report['grabs']:
            if not grip.get('held_split') or not grip.get('split'):
                continue
            if grip['id'] in survivors or grip['down'] <= 0 or grip['after'] <= grip['before']:
                raise RuntimeError('No matching fracture for held object')
            if grip['generation'] == 0:
                coverage.add('initial')
            elif grip['chunks'] > 8:
                coverage.add('main')
            elif grip['chunks'] > 1:
                coverage.add('branch')
    missing = {'initial', 'main', 'branch'} - coverage
    if missing:
        raise RuntimeError('Missing held fracture coverage: ' + str(missing))


def verify_history(report):
    """Compare identities, physical types, assembly and Blast graph sizes, not only counts."""
    log = report['history']
    undo, redo = log.get('undo', []), log.get('redo', [])
    n = len(undo) // 2
    if report.get('error') or not n or len(undo) != 2*n or len(redo) != 2*n:
        raise RuntimeError('Incomplete history replay')
    if undo[:n] != undo[n:] or redo[:n] != redo[n:]:
        raise RuntimeError('Repeated replay changed the result')
    if len(undo[n-1]) != 1 or next(iter(undo[n-1].values()))[0] != 2:
        raise RuntimeError('Undo did not recover exactly one breakable source')
    if redo[:n] != list(reversed(undo[:n-1])) + [log['initial']]:
        raise RuntimeError('Redo changed the object IDs or topology')
    if any(len(a) < len(b) for a, b in zip([log['initial']] + undo[:n-1], undo[:n])):
        raise RuntimeError('Unexpected debris created during undo')


def verify_surfaces(report, fixture):
    """Validate actual fragment slots, including both stored history cycles."""
    verify_history(report)
    expected = {
        'material.checkerboard': ['checker.png', '', ''],
        'material.marble.grid': ['albedo.png', 'normal.png', 'roughness.png']
    }
    def check(surfaces):
        seen = set()
        for surface in surfaces:
            if fixture == 'multi':
                parts = surface.get('parts', [])
                if not parts or len(parts) != len(surface['slots']) or sum(parts) != surface['triangles']:
                    raise RuntimeError('Fragment has no matching material ranges')
                for name, *textures in surface['slots']:
                    if expected.get(name) != textures:
                        raise RuntimeError('Missing texture or wrong slot')
                    seen.add(name)
            else:
                gem = fixture == 'diamond'
                if (surface['id'] != ('material.diamond' if gem else 'material.glass.clear') or
                        surface['gem'] != gem or surface['transmission'] != 1):
                    raise RuntimeError('Transmission material lost')
        if fixture == 'multi' and seen != set(expected):
            raise RuntimeError('An exterior material disappeared')
    check([item['surface'] for item in report['pieces']])
    for state in report['history']['undo'] + report['history']['redo']:
        check([item[3] for item in state.values()])


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--pid', required=True, type=int)
    parser.add_argument('--output', required=True, type=Path)
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument('--grab', action='store_true', help='Drag Cube and both fragment sizes into the floor')
    modes.add_argument('--continuous', action='store_true', help='Exercise follow-up hits, fatigue and branch splits')
    parser.add_argument('--history', action='store_true', help='Replay the temporary target edits twice')
    modes.add_argument('--surfaces', action='store_true', help='Impact diamond, clear glass and a two-slot textured model')
    modes.add_argument('--hybrid', action='store_true', help='Impact fixed skins and track released parts')
    modes.add_argument('--inspector', action='store_true', help='Rebuild child 2 and parent, detach and replay on two assemblies')
    opts = parser.parse_args()
    status = live.select_endpoint(opts.pid)
    if status['scene'] != 'Default' or status['busy']:
        raise RuntimeError('Expected idle Default test window')
    initial = live.inspect_scene(opts.pid)['snapshot']
    if initial['physics']['paused']:
        raise RuntimeError('Expected unpaused simulation')
    opts.output.mkdir(parents=True, exist_ok=False)
    rows = []

    def run(model, enabled, case, node=None):
        time.sleep(.55)
        state = live.select_endpoint(opts.pid)
        if state['session'] != status['session'] or state['scene'] != 'Default':
            raise RuntimeError('Engine session changed')
        car = model == 'CarConcept'
        name = f"{model}-{int(enabled)}-{case}"
        offset = {'door': [5, 1.18, -.32], 'wheel': [5, .65, 1.52],
                  'hood': [.5, 5, 1.65]}.get(case, [5, .85, 0] if car else [0, .25, 5])
        if case in ('child','miss'):
            offset = [5, 1.18, -.32]
        velocity = [0, 0, 0] if case.startswith('idle') else (
            [0, -18, 0] if case == 'hood' else ([-18, 0, 0] if car else [0, 0, -18]))
        if case == 'slide':
            offset, velocity = [5, .24, 0], [-20, 0, 0]
        test = dict(target=model, enabled=enabled, position=[10, 2 if car else 3, 0],
                    offset=offset, velocity=velocity)
        if opts.history and enabled and not case.startswith('idle') and case != 'miss':
            test['history'] = True
        series = case.startswith('series-')
        if series:
            test.update(shots=5, branch=case == 'series-branch', cycle=case == 'series-cycle')
            if car:
                test['offset'] = [5, 1.18, -.32]
            else:
                speed = {'series-weak': 2.1, 'series-branch': 8.5}.get(case, 5.6)
                test.update(position=[10, .58, 0], offset=[.14, 1.14, 0], velocity=[0, -speed, 0])
        if node is not None:
            test['node'] = node
        camera = dict(position=[14, 5, 7] if car else [12, 4, 5],
                      yaw=-120 if car else -112, pitch=-18 if car else -14, fov=50)
        profile = dict(scene='Default', camera=camera, pause_simulation=False,
                       blast_test=test, require_stable_image=False,
                       sample_frames={'slide': 3000, 'hood': 1350}.get(case, 240 if car else 450),
                       warmup_frames=45, warmup_seconds=.5,
                       timeout_seconds=60, variants=[dict(name='impact')])
        if series:
            profile['sample_frames'] = 1050 if car else 2500
            profile['camera'] = dict(position=[14, 4.1, 5] if car else [11.8, 3.4, 3.7],
                                     yaw=-128 if car else -116, pitch=-15 if car else -32, fov=49)
        if opts.grab:
            test.update(grab=True, position=[10, .53, 0], offset=[0, 0, 0], velocity=[0, 0, 0],
                        shots=4, lift=float(case), branch=case != '2.3')
            profile.update(camera=dict(position=[10, 1.45, 5.1], yaw=-90, pitch=-2, fov=61),
                           sample_frames=3000, warmup_seconds=.65)
        if opts.surfaces:
            fixture = case.split('-')[0]
            gem = fixture == 'diamond'
            repeat = case.endswith('-seq')
            test.update(surface=fixture, history=True, position=[30, .85 if gem else .58, 0],
                        offset=[.18, 1.58, 0], velocity=[0, -8, 0], shots=4 if repeat else 1,
                        freeze_step=139 if repeat else 15)
            profile.update(camera=dict(position=[31.32, 1.75, 2.37] if gem else [31.04, 1.46, 1.95],
                                       yaw=-119, pitch=-21, fov=45),
                           sample_frames=1950 if repeat else 480, warmup_seconds=1.05)
        if opts.inspector or opts.hybrid:
            test.update(inspector=True, history=True, position=[30, 2 if car else .25, 0],
                        offset=[5, 1.18, -.32] if car else [6, 3.7, 0],
                        velocity=[-18, 0, 0], shots=3 if car else 1)
            profile.update(camera=dict(position=[34, 4.1, 5] if car else [38, 6.5, 13],
                                       yaw=-128 if car else -121, pitch=-15 if car else -9, fov=49),
                           sample_frames=720 if car else 500, warmup_seconds=.65, timeout_seconds=100)
        if opts.hybrid:
            test.pop('inspector')
            test.update(branch=True, shots=1 if case=='skin' else 3)
            if case=='skin':
                test['mass']=8
            elif not car:
                test.update(offset=[0,1.25,5],velocity=[0,0,-18])
            profile.update(sample_frames=920)
            if model=='Rock_House':
                test.update(position=[30,0,0],offset=[7,1.6,0],velocity=[-18,0,0],
                            mass={'release':.25,'skin':8,'arrow':8,'follow':.87}[case],
                            shots=3 if case=='follow' else 1)
                if case=='follow':
                    # First free the hinge as a group, then strike its rock again.
                    profile['sample_frames']=1050
                    test.update(offset=[7,2.85,2.2],velocity=[-18,-3,-5])
                if case=='arrow':
                    test.update(offset=[0,7,0],velocity=[0,-18,0])
                profile['camera'].update(position=[38,5,10],pitch=-14,yaw=-129)
        folder = opts.output / name
        path = folder.with_suffix('.json')
        path.write_text(json.dumps(profile), encoding='utf8')
        live.run_profile(path, folder, opts.pid)
        data = json.loads((folder / 'result.json').read_text(encoding='utf8'))['variants'][0]
        report = data['blast']
        pieces = report['pieces']
        if opts.surfaces:
            verify_surfaces(report, fixture)
            if report['steps'] < test['freeze_step'] or len(report['shots']) != test['shots']:
                raise RuntimeError('Impact sequence incomplete')
        elif test.get('history') and pieces:
            verify_history(report)
        expected = 0 if not enabled or case.startswith('idle') or case == 'miss' else (1 if car else None)
        # A hit may leave a connected remnant of the 16 authored chunks.
        count_ok = len(pieces) == expected if expected is not None else 2 <= len(pieces) <= 16
        ok = (not report['editing'] and report.get('error') == '' and
              (continuous_ok(folder, case, report) if series else count_ok))
        if opts.grab:
            ok = (not report.get('error') and not report['editing'] and bool(report['grabs'])
                  and len(pieces) <= 16)
        roots = {piece['name'].split(' · ')[0] for piece in pieces}
        # A partial fracture still has a named member on the parent.
        retained = set(report['target'].get('parts', []))
        detached = roots - retained
        if car:
            ok &= report['target']['nodes'] + len(detached) == 97
        if opts.hybrid:
            original = next(iter(report['history']['undo'][-1].values()))[3]['slots']
            ok = (not report['editing'] and len(pieces)>len(roots)
                  and report['target']['nodes']+len(detached)==(97 if car else 5)
                  and len(report['shots'])==test['shots']
                  and all(o['surface']['slots'] and all(slot in original for slot in o['surface']['slots']) for o in pieces))
            if model=='Rock_House':
                groups = [p['member_types'] for p in pieces if p.get('member_types')]
                ok = (not report['editing'] and not report.get('error') and len(report['shots'])==test['shots']
                      and all(p['surface']['slots'] and all(s in original for s in p['surface']['slots']) for p in pieces))
                if case=='release':
                    ok &= any(g.get('Rock_Hinge')==g.get('Wood_Arrow')==2 for g in groups)
                else:
                    expected_part = 'Wood_Arrow' if case=='arrow' else 'Rock_Hinge'
                    ok &= any(p['name'].startswith(expected_part+' · ') for p in pieces)
                    if case=='follow':
                        hits=report['shots']
                        released={o['id'] for o in pieces if o.get('member_types',{}).get('Rock_Hinge')==2}
                        ok &= (hits[1]['pieces']==1 and hits[1]['target'] in released
                               and hits[2]['pieces']>hits[1]['pieces'])
            elif case=='follow':
                ok &= any(hit['target']!=report['shots'][0]['target'] and
                          str(hit['target']) not in report['history']['initial'] for hit in report['shots'][1:])
        if opts.inspector:
            actions = report['inspector']
            sequence = [(node, op) for node in (2, -1)
                        for op in (['static']*4 + ['rigid', 'fracture'])] + [(2, 'detach')]
            if sequence != [(r['node'], r['action']) for r in actions]:
                raise RuntimeError('Incomplete inspector replay')
            ok = (not report['editing'] and not report['error'] and len(pieces) >= 1
                  and len(report['shots']) == test['shots']
                  and report['target']['nodes'] + len(detached) == actions[0]['before'][0])
        if case in ('slide', 'hood'):
            ok &= settled_debris(folder, len(pieces))
        if case == 'child':
            ok &= bool(pieces) and roots == {'BodyDoorLColor1'}
        if case == 'miss':
            ok &= report['target']['type'] == -1
        if case.startswith('idle') and enabled:
            ok &= report['target']['type'] == 2 and (car or report.get('ready', False))
        for item in pieces:
            ok &= all(math.isfinite(v) for v in item['position']) and item.get('max_y', 0) >= -.05
        timing = data['timings']
        row = dict(case=name, ok=ok, count=len(pieces),
                   part=pieces[0]['name'] if car and pieces else '',
                   frame_ms=timing['frame']['mean_ms'], p95_ms=timing['frame']['p95_ms'],
                   max_ms=timing['frame']['max_ms'], update_ms=timing['scene_update']['mean_ms'],
                   gpu_ms=timing['scene_gpu']['mean_ms'])
        print(row, flush=True)
        rows.append(row)
        with (opts.output / 'measurements.csv').open('w', newline='', encoding='utf-8-sig') as f:
            writer = csv.DictWriter(f, fieldnames=list(row))
            writer.writeheader()
            writer.writerows(rows)
        return report

    if opts.hybrid:
        for case in ('release','skin','arrow','follow'):
            run('Rock_House', True, case)
        for model in ('Pineapple_House','CarConcept'):
            for mode in ('skin','follow'):
                run(model, True, mode)
    elif opts.inspector:
        for model in ('Pineapple_House', 'CarConcept'):
            run(model, True, 'inspector')
    elif opts.surfaces:
        for fixture in ('diamond', 'glass', 'multi'):
            for suffix in ('', '-seq'):
                run('Cube', True, fixture + suffix)
    elif opts.grab:
        reports = [run('Cube', True, height) for height in ('2.45', '2.5', '2.3', '2.6')]
    elif opts.continuous:
        for model in ('Cube', 'Sphere'):
            for case in ('series-main', 'series-weak', 'series-branch', 'series-cycle'):
                run(model, True, case)
        run('CarConcept', True, 'series-car')
    else:
        run('Cube', True, 'slide')
        run('CarConcept', True, 'hood')
        base = run('CarConcept', False, 'side')
        hit = run('CarConcept', True, 'side')
        parts = base['target']['parts']
        if hit['pieces']:
            node = parts.index('BodyDoorLColor1')
            run('CarConcept', True, 'child', node)
            run('CarConcept', True, 'miss', parts.index('BodyHood'))
        for case in ('door', 'wheel'):
            run('CarConcept', True, case)
        for model in ('Cube', 'Sphere'):
            for enabled in (False, True):
                run(model, enabled, 'shot')
        for model in ('Cube', 'CarConcept'):
            for i in range(2):
                for enabled in (bool(i), not bool(i)):
                    run(model, enabled, 'idle'+str(i))
    time.sleep(.6)
    final = live.inspect_scene(opts.pid)['snapshot']
    if {o['id'] for o in initial['objects']} != {o['id'] for o in final['objects']}:
        raise RuntimeError('Scene object IDs changed')
    if opts.grab:
        verify_grabs(reports)
    if not all(r['ok'] for r in rows) or len(rows) != (8 if opts.hybrid else 2 if opts.inspector else 6 if opts.surfaces else 4 if opts.grab else 9 if opts.continuous else 20):
        raise RuntimeError('Check measurements.csv and the individual reports')


if __name__ == '__main__':
    main()
