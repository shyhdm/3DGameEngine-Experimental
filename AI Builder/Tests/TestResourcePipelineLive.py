"""Check the shared resource path on the user's existing idle Default window."""
from pathlib import Path
import argparse
import json
import sys
import time
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'UtilitiesTools'))
import LiveProbe as live


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--pid',required=True,type=int)
    parser.add_argument('--output',required=True,type=Path)
    args=parser.parse_args()
    out=args.output.resolve()
    if out.is_relative_to(ROOT) or out.exists():
        parser.error('Provide a new external output folder')
    status=live.select_endpoint(args.pid)
    if status['busy'] or status['scene']!='Default':
        parser.error('Requires an idle Default window')
    out.mkdir(parents=True)
    before=live.inspect_scene(args.pid)['snapshot']
    def wait_idle():
        for _ in range(100):
            endpoint=live.select_endpoint(args.pid)
            if endpoint['scene']!='Default' or endpoint['session']!=status['session']:
                raise RuntimeError('Live window changed')
            if not endpoint['busy']:return
            time.sleep(.1)
        raise RuntimeError('Probe has not released the window')
    for tag,name,hint,only in [('cold','AnisotropyBarnLamp',False,True),
                              ('hint','GlassHurricaneCandleHolder',True,True),
                              ('scene','AnisotropyBarnLamp',False,False),
                              ('repeat','AnisotropyBarnLamp',False,True)]:
        wait_idle()
        profile=dict(scene='Default',settings_base='defaults',pause_simulation=True,
                     camera=dict(position=[5,1.6,2.2],yaw=-124,pitch=-17,fov=60),
                     preview_prefab=dict(name=name,position=[3.5,.5,0],panel=True,panel_only=only,prefetch=hint),
                     sample_frames=64,warmup_frames=25,warmup_seconds=.7,timeout_seconds=120,
                     require_stable_image=False,variants=[dict(name=tag,settings=dict(ray_tracing=False))])
        path=out/(tag+'.json')
        path.write_text(json.dumps(profile),encoding='utf8')
        if live.run_profile(path,out/tag,args.pid):raise RuntimeError(tag)
        v=json.loads((out/tag/'result.json').read_text(encoding='utf8'))['variants'][0]
        r=v['resources']
        if r['failed'] or v['surface_cache']['failed'] or v['preview_geometry']['parses']:
            raise RuntimeError(str(v))
        if tag=='hint':prior=r
        if tag=='scene' and (r['direct']!=prior['direct'] or r['streamed']!=prior['streamed']):
            raise RuntimeError('Scene reloaded the preview texture')
        if tag=='repeat':
            if v['preview_geometry']['mesh_uploads'] or r['waiting_frames']:
                raise RuntimeError('Repeat preview missed a resident resource')
            if (out/'cold/0-panel.png').read_bytes()!=(out/'repeat/0-panel.png').read_bytes():
                raise RuntimeError('Preview changed after visiting the scene')
        print(tag,v['program_cache'],r,v['preview_timing'],flush=True)
    wait_idle()
    after=live.inspect_scene(args.pid)['snapshot']
    if [o['id'] for o in before['objects']]!=[o['id'] for o in after['objects']]:
        raise RuntimeError('Scene membership changed')
    print('PASS streamed, shared and repeated material preview')


if __name__=='__main__':
    main()
