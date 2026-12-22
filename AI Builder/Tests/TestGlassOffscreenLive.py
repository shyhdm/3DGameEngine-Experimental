"""Replay the registered WaterSandTest glass cameras against an external path-tracing capture.
The fixture directory contains one profile JSON per view, plus per-view pt.ppm, 0.ppm,
labels.bin and result.json. Labels encode TIR axes in bits 0:2, dark/light/sky in
bits 3:4, intervening glass in bit 5 and offscreen floor in bit 6.
"""
import argparse
import json
from pathlib import Path
import sys
import time
sys.path.insert(0,str(Path(__file__).resolve().parents[2]/'UtilitiesTools'))
import LiveProbe as live

def measure(folder, result):
    labels=(folder/'labels.bin').read_bytes()
    images=[live.read_ppm(p) for p in (folder/'0.ppm',result/'0.ppm',folder/'pt.ppm')]
    w,h,_=images[0]
    assert all((a,b)==(w,h) for a,b,_ in images) and len(labels)==w*h
    channels=[rgb[1::3] for _,_,rgb in images]
    indices=[i for i,k in enumerate(labels) if k in (65,73)]
    if not indices:return dict(count=0)
    def error(x):
        return sum(abs(x[i]-channels[2][i]) for i in indices)/len(indices)
    return dict(count=len(indices),previous=error(channels[0]),current=error(channels[1]))

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--pid',type=int,required=True)
    parser.add_argument('--reference',type=Path,required=True)
    parser.add_argument('--output',type=Path,required=True)
    args=parser.parse_args()
    args.output.mkdir(parents=True,exist_ok=False)
    report={}
    for name in 'diagonal scene left front high side reverse low turn'.split():
        base=args.reference/name
        profile=json.loads((args.reference/(name+'.json')).read_text(encoding='utf-8'))
        assert profile['scene']=='WaterSandTest' and profile['pause_simulation']
        profile['preview_prefab']=dict(name='Cube',position=[3.642328,3.729999,15.110501],
            scale=[10.56,7.65,7.46],rotation=[-90,78.467,360],material='material.glass.clear')
        profile['objects']=[dict(name='玻璃箱 · 顶盖',static_position=[-1.158747,3.76,-3.08418])]
        path=args.output/(name+'.json')
        path.write_text(json.dumps(profile),encoding='utf-8')
        dest=args.output/name
        for _ in range(100):
            if not live.select_endpoint(args.pid)['busy']:break
            time.sleep(.05)
        if live.run_profile(path,dest,args.pid):raise RuntimeError(name)
        ref,run=[json.loads((p/'result.json').read_text(encoding='utf-8'))['variants'][0] for p in (base,dest)]
        assert not run['hardware_ray_tracing'] and not run['settings']['ray_tracing']
        assert ref['camera_end']==run['camera_end'] and ref['scene_triangles']==run['scene_triangles']
        report[name]=measure(base,dest)
        print(name,report[name],flush=True)
    (args.output/'offscreen.json').write_text(json.dumps(report,indent=2))
    assert sum(v['count'] for v in report.values())>0
    assert sum((v['current']-v['previous'])*v['count'] for v in report.values() if v['count'])<0

if __name__=='__main__':main()
