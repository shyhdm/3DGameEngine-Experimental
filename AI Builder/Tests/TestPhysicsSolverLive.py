"""Measure PhysX modes sequentially on the existing AI Builder window."""
import argparse
import contextlib
import json
from pathlib import Path
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[2]/'UtilitiesTools'))
import LiveProbe as live


def profile(scene, mode):
    cloth = scene == 'ClothMaterials'
    camera = dict(position=[9, 6, 14], yaw=-122, pitch=-10, fov=60)
    if cloth:
        camera = dict(position=[-5, 3.5, 8.5], yaw=-90, pitch=-42, fov=43)
    p = dict(scene=scene, physics_mode=mode, camera=camera, pause_simulation=False,
             require_stable_image=False, warmup_frames=30,
             warmup_seconds=8 if cloth else (3 if scene == 'SoftPenetrationTest' else 1),
             sample_frames=900 if scene == 'Default' else 480, timeout_seconds=120,
             variants=[dict(name=mode, settings=dict(ray_tracing=False))])
    if cloth:
        p['cloth_stack'] = 'geometry'
    return p


def run(pid, root, scene, mode):
    key = scene+'_'+mode
    path, dest = root/(key+'.json'), root/key
    path.write_text(json.dumps(profile(scene, mode)), encoding='utf8')
    print('Testing', key, flush=True)
    with contextlib.redirect_stdout(sys.stderr):
        if live.run_profile(path, dest, pid):
            raise RuntimeError('Capture failed: '+key)
    v = json.loads((dest/'result.json').read_text(encoding='utf8'))['variants'][0]
    p = v['physics']
    assert ('GPU' if p['gpu'] else 'CPU')+'_'+p['solver'] == mode
    assert p['steps'] > 0
    print(key, round(profile(scene,mode)['sample_frames']*1000/p['wall_ms'],1),'FPS',
          round(p['steps']*1000/p['wall_ms'],2),'Hz',
          round(p['step_total_ms']/p['steps'],3),'ms/step',flush=True)
    if scene == 'Default':
        assert len(p['rigid_stack']) == 8
        print('stack', [round(x[1],3) for x in p['rigid_stack']],flush=True)
    if scene == 'SoftPenetrationTest':
        assert p['soft_count'] > 1
        print('soft', p['soft_count'], 'embedded', p['embedded_vertices'],flush=True)
    if scene == 'ClothMaterials':
        c = v['cloth_stack']
        rows = c['samples']
        print('cloth',len(rows),'released',c['released'],'crossings',
              sum(any(r['pairs']) for r in rows),'late',
              sum(any(r['pairs']) for r in rows if r['tick']>=400),flush=True)
        assert c['released'] and rows and all(len(r['pairs'])==6 for r in rows)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--pid',type=int,required=True)
    parser.add_argument('--output',type=Path,required=True)
    args = parser.parse_args()
    args.output.mkdir(parents=True,exist_ok=False)
    start = live.select_endpoint(args.pid)
    for scene in ('Default','SoftPenetrationTest','ClothMaterials'):
        for device in (('CPU','GPU') if scene=='Default' else ('GPU',)):
            for solver in ('PGS','TGS'):
                run(args.pid,args.output,scene,device+'_'+solver)
                for _ in range(120):
                    time.sleep(.25)
                    state = live.select_endpoint(args.pid)
                    if not state['busy'] and state['scene']==start['scene']:
                        break
                else:
                    raise RuntimeError('Scene not restored')
