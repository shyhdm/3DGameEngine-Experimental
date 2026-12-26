"""Run GasTest vs the original OpenGL PhysX implementation on one GPU.
Use VS x64 tools and an existing release build. Requires the original source and matching
Flow SDK. Run in a dedicated output directory for isolated GL/Vulkan device lifetime.
"""
from pathlib import Path
import argparse,csv,json,os,re,shutil,subprocess
from TestBatchGenerator import windows_args
ROOT=Path(__file__).resolve().parents[2]

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build-dir',required=True,type=Path)
    parser.add_argument('--output',required=True,type=Path)
    parser.add_argument('--original',type=Path,default=ROOT.parent/'Opengl_Physx/Opengl_Physx')
    parser.add_argument('--sdk',type=Path,default=ROOT.parent/'_Library/PhysX-main/flow')
    args=parser.parse_args()
    build=args.build_dir.resolve();out=args.output.resolve()
    if out.is_relative_to(ROOT):raise ValueError('Use an output directory outside the project')
    out.mkdir(parents=True,exist_ok=True)
    commands=json.loads((build/'compile_commands.json').read_text(encoding='utf-8'))
    main=next(row for row in commands if Path(row['file']).name=='main.h');configured=windows_args(main['command'])
    flags=[arg for arg in configured[1:] if arg.startswith(('-I','-external:I','-D')) and 'EXPORTS' not in arg]
    ninja=(build/'build.ninja').read_text(encoding='utf-8');start=ninja.index('build bin\\EngineRuntime.dll ');block=ninja[start:ninja.index('\n# ===',start)]
    libraries=windows_args('link '+re.search(r'^  LINK_LIBRARIES = (.*)$',block,re.M).group(1))[1:]
    libraries=[str(build/lib) if (build/lib).exists() else lib for lib in libraries]

    orig=args.original.resolve()
    sdk=args.sdk.resolve()
    if any(out.is_relative_to(p) for p in (orig,sdk)):raise ValueError('Keep outputs outside the reference sources')
    for src,dest in [(orig/'src/Physics/Flow',out/'reference'),(ROOT/'src/Physics/Flow',out/'Physics/Flow')]:
        shutil.copytree(src,dest,dirs_exist_ok=True)
        h=dest/'FlowSimulation.h'
        code=h.read_text('utf-8-sig')
        hook='''    std::array<int,8> trace(){
        NvFlowGridRenderData d{};
        flowContext_.Loader().gridInterface.getRenderData(flowContext_.Context(),grid_,&d);
        // Each live shape supplies pre- and post-pressure records. Disabled slots remain allocated.
        int live=0;
        for(NvFlowUint64 i=0;i<colliders_.Count();i+=2){
            if(reinterpret_cast<NvFlowEmitterBoxParams*>(colliders_.Data()[i])->enabled)++live;
        }
        std::array<int,8> result{live};
        if(!d.sparseParams.layerCount)return result;
        auto& l=d.sparseParams.layers[0];
        return {result[0],int(l.numLocations),l.locationMin.x,l.locationMin.y,l.locationMin.z,l.locationMax.x,l.locationMax.y,l.locationMax.z};
    }
'''
        if dest==out/'Physics/Flow':
            hook=hook.replace('grid_,&d','domain_->grid_,&d').replace('colliders_.','domain_->colliders_.')
        assert code.count('    NvFlowUint64 LastSubmittedFrame()')==1
        h.write_text(code.replace('    NvFlowUint64 LastSubmittedFrame()',hook+'    NvFlowUint64 LastSubmittedFrame()'),encoding='utf8')
    for h in (out/'reference').glob('*.h'):
        code=h.read_text('utf-8-sig').replace('<nvflowext/','<Flow/').replace('<nvflow/../../shared/','<Flow/')
        h.write_text(code,encoding='utf8')
    for dep in (ROOT/'ThirdParty/Flow').rglob('*.h'):
        src=next((sdk/'include').rglob(dep.name),sdk/'shared'/dep.name)
        if src.read_bytes()!=dep.read_bytes():raise RuntimeError('SDK header mismatch: '+dep.name)
    for name in ['nvflow.dll','nvflowext.dll']:
        if (sdk/'_build/windows-x86_64/release'/name).read_bytes()!=(build/'bin'/name).read_bytes():raise RuntimeError('SDK DLL mismatch: '+name)
    (out/'Assets/Shaders/Flow').mkdir(exist_ok=True,parents=True)
    for src,dest in [(orig,'flow_present.glsl'),(ROOT,'Flow/flow_present.glsl')]:
        shutil.copyfile(src/'Assets/Shaders'/dest,out/'Assets/Shaders'/dest)
    exe=out/'gas-parity.exe';obj=out/'fire.obj'
    source=Path(__file__).with_name('GasParity.h')
    includes=[out,orig/'src/Platform',orig/'src/Graphics',orig/'src/Scene',ROOT/'src']
    command=[configured[0],'/nologo','/TP','/std:c++20','/EHsc','/O2','/Gy','/Gw','/DNDEBUG','/MT','/utf-8','/bigobj','/external:W0',*['-I'+str(f) for f in includes],*flags,str(source),'/Fo'+str(obj),'/Fe'+str(exe),'/link','/OPT:REF','/INCREMENTAL:NO',*libraries]
    env=dict(os.environ);env['PATH']=str(build/'bin')+os.pathsep+env.get('PATH','')
    try:
        if subprocess.run(command,cwd=out).returncode:raise SystemExit(1)
        scene=json.loads((ROOT/'Assets/Scripts/Scene/Test/GasTest/data/scene.json').read_bytes())
        objects=scene['objects']
        fire,smoke=[o for o in objects if o.get('particleGenerator')=='particles.gas']
        if [o['specialData']['preset'] for o in (fire,smoke)]!=['fire','smoke']:
            raise RuntimeError('Expected GasTest fire and smoke')
        objects.remove(smoke)
        fire['transform']['position']=[0,.32,0]
        next(o for o in objects if o.get('camera'))['camera'].update(position=[7,5,10],pitch=-18,yaw=-125)
        fixture=out/'single-fire.json'
        fixture.write_text(json.dumps(scene),encoding='utf8')
        rc=subprocess.run([exe,fixture],cwd=out,env=env,timeout=400).returncode
        if rc:raise SystemExit(rc)
        with (out/'trace.csv').open() as f:rows=list(csv.DictReader(f))
        if len(rows)!=480 or not all(int(row['pixelsA'])>0 and int(row['pixelsB'])>0 for row in rows[29:90]):
            raise RuntimeError('Missing simulation frames or empty render')
        if any(int(row['colliders'])!=(2 if 91<=i<=135 else 1) for i,row in enumerate(rows,1)):
            raise RuntimeError('Unexpected collider sequence')
        if not all(0<int(r['pixelsB'])<640*360 for r in rows[269:]):
            raise RuntimeError('Smoke missing or full-frame corruption')
        for name in ['original','port']:
            if (out/(name+'60.ppm')).read_bytes()!=(out/(name+'70.ppm')).read_bytes():
                raise RuntimeError('Pause changed the image: '+name)
        print('Matching grid bounds/counts:',sum(int(r['gridMatch']) for r in rows))
        print('Exact frames:',sum(int(r['diffPixels'])==0 for r in rows))
        print('Peak per-frame mean absolute RGB difference:',max(float(r['meanAbs']) for r in rows))
        print('Exact frames with matched camera:',sum(int(r['alignedDiff'])==0 for r in rows))
        print('Per-frame results:',out/'trace.csv')
    finally:exe.unlink(missing_ok=True);obj.unlink(missing_ok=True)
if __name__=='__main__':main()
