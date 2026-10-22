"""Check selection-outline stability across TAA phases in the existing window.

Select a visible object first. Creates no engine window and restores live settings.
"""
import argparse
from pathlib import Path
import sys
ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT/'UtilitiesTools'))
import LiveProbe


def outline_mask(path):
    width, height, pixels = LiveProbe.read_ppm(path)
    return {i for i in range(width*height)
            if abs(pixels[i*3]-38)<=2 and abs(pixels[i*3+1]-217)<=2
            and pixels[i*3+2]>=253}


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--pid',type=int,required=True)
    parser.add_argument('--output',type=Path,required=True)
    args=parser.parse_args();out=args.output.resolve();out.mkdir(parents=True,exist_ok=False)
    initial=LiveProbe.inspect_scene(args.pid);LiveProbe.atomic_json(out/'before.json',initial)
    profile=dict(scene='@current',settings_base='current',settings={},
                 sample_frames=17,warmup_frames=9,warmup_seconds=.1,timeout_seconds=60,
                 fixed_time=0,pause_simulation=True,require_stable_image=False,
                 variants=[dict(name=f'taa-phase-{i}',settings=dict(aa='taa'),
                                expected_passes={'TAA reconstruction':True,'Mask':True}) for i in range(5)]
                          +[dict(name=mode,settings=dict(aa=mode),
                                 expected_passes={'TAA reconstruction':False,'Mask':True}) for mode in ('off','fxaa','smaa')])
    LiveProbe.atomic_json(out/'profile.json',profile)
    if LiveProbe.run_profile(out/'profile.json',out/'capture',args.pid):
        raise AssertionError('Capture failed; a visible object must already be selected')
    masks=[outline_mask(out/'capture'/f'{i}.ppm') for i in range(8)]
    if min(map(len,masks))<20:raise AssertionError('No measurable selection outline')
    changed=[len(mask^masks[0]) for mask in masks]
    after=LiveProbe.inspect_scene(args.pid);LiveProbe.atomic_json(out/'after.json',after)
    if after['session']!=initial['session']:raise AssertionError('Module reloaded during measurement')
    for field in ('scene','camera','objects','settings'):
        if after['snapshot'][field]!=initial['snapshot'][field]:raise AssertionError(f'{field} not restored')
    result=dict(status='passed' if max(changed[:5])==0 else 'failed',
                taa_changed_outline_pixels=changed[:5],spatial_mode_difference=changed[5:],
                outline_pixels=list(map(len,masks)),scope='Static selected-object outline at multiple TAA phases')
    LiveProbe.atomic_json(out/'result.json',result)
    if result['status']!='passed':raise AssertionError(result)
    print('PASS: identical selection outline over 5 TAA samples; captured off/FXAA/SMAA controls; settings restored')


if __name__=='__main__':main()
