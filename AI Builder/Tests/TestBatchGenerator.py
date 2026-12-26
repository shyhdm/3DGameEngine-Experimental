"""Compile and run batch generator packing/creation/history/serialization with CPU PhysX and CPU ImGui.
Use --gas-cloth-air for silk density and relative velocity, --gas-mesh for deformable coupling, --gas-profile to record GPU stages, --gas-volume for unified gas rendering and pressure coupling, --gas-rigid for Flow/PhysX, --gas-cross for gas interaction or --gas for isolated Flow GPU lifecycle checks with a private GL context.
Requires an MSVC x64 developer shell and an existing Release Ninja engine build.
Artifacts must be outside the project; does not configure or build the engine.
"""
from pathlib import Path
import argparse,ctypes,json,os,re,subprocess
ROOT=Path(__file__).resolve().parents[2]
def windows_args(command):
    count=ctypes.c_int();parse=ctypes.windll.shell32.CommandLineToArgvW
    parse.argtypes=[ctypes.c_wchar_p,ctypes.POINTER(ctypes.c_int)];parse.restype=ctypes.POINTER(ctypes.c_wchar_p)
    values=parse(command,ctypes.byref(count))
    if not values:raise OSError('Cannot parse compiler configuration')
    try:return [values[i] for i in range(count.value)]
    finally:ctypes.windll.kernel32.LocalFree(ctypes.cast(values,ctypes.c_void_p))
def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--build-dir',required=True,type=Path);parser.add_argument('--output',required=True,type=Path);modes=parser.add_mutually_exclusive_group()
    modes.add_argument('--special-types',action='store_true')
    modes.add_argument('--gas',action='store_true')
    modes.add_argument('--gas-cross',action='store_true')
    modes.add_argument('--gas-cloth-air',action='store_true')
    modes.add_argument('--gas-mesh',action='store_true')
    modes.add_argument('--gas-rigid',action='store_true')
    modes.add_argument('--gas-volume',action='store_true')
    modes.add_argument('--gas-profile',action='store_true')
    args=parser.parse_args()
    args.gas_rigid=args.gas_rigid or args.gas_mesh or args.gas_cloth_air
    args.gas_volume=args.gas_volume or args.gas_profile
    gas=args.gas or args.gas_cross or args.gas_rigid or args.gas_volume
    build=args.build_dir.resolve();out=args.output.resolve()
    if out.is_relative_to(ROOT):raise ValueError('Use an output directory outside the project')
    out.mkdir(parents=True,exist_ok=True)
    commands=json.loads((build/'compile_commands.json').read_text(encoding='utf-8'))
    main=next(row for row in commands if Path(row['file']).name=='main.h');configured=windows_args(main['command'])
    flags=[arg for arg in configured[1:] if arg.startswith(('-I','-external:I','-D')) and 'EXPORTS' not in arg]
    ninja=(build/'build.ninja').read_text(encoding='utf-8');start=ninja.index('build bin\\EngineRuntime.dll ');block=ninja[start:ninja.index('\n# ===',start)]
    libraries=windows_args('link '+re.search(r'^  LINK_LIBRARIES = (.*)$',block,re.M).group(1))[1:]
    libraries=[str(build/lib) if (build/lib).exists() else lib for lib in libraries]
    exe=out/'batch-generator.exe';obj=out/'batch-generator.obj';source=ROOT/('AI Builder/Tests/SpecialObjectTypesTest.h' if args.special_types else 'AI Builder/Tests/BatchGeneratorTest.h')
    if gas:
        import shutil
        source=ROOT/'AI Builder/Tests/GasLifecycleTest.h'
        if args.gas_cross or args.gas_rigid or args.gas_volume:
            source=ROOT/'AI Builder/Tests'/('GasRigidTest.h' if args.gas_rigid else 'GasInteractionTest.h')
            if args.gas_cloth_air:source=ROOT/'AI Builder/Tests/GasClothAirTest.h'
            elif args.gas_mesh:source=ROOT/'AI Builder/Tests/GasMeshTest.h'
            if args.gas_volume:
                source=ROOT/'AI Builder/Tests/GasVolumeTest.h'
                flag=out/'profile.flag'
                if args.gas_profile:flag.touch()
                else:flag.unlink(missing_ok=True)
            shutil.copyfile(ROOT/'Assets/Scripts/Scene/Test/GasTest/data/scene.json',out/'gas.json')
        target=out/'Assets/Shaders/Flow'
        target.mkdir(parents=True,exist_ok=True)
        shutil.copyfile(ROOT/'Assets/Shaders/Flow/flow_present.glsl',target/'flow_present.glsl')
    command=[configured[0],'/nologo','/TP','/std:c++20','/EHsc','/O2','/Gy','/Gw','/DNDEBUG','/MT','/utf-8','/bigobj','/external:W0','-I'+str(ROOT/'src'),*flags,str(source),'/Fo'+str(obj),'/Fe'+str(exe),'/link','/OPT:REF','/INCREMENTAL:NO',*libraries]
    try:
        subprocess.run(command,cwd=out,check=True)
        env=dict(os.environ);env['PATH']=str(build/'bin')+os.pathsep+env.get('PATH','')
        subprocess.run([str(exe)],cwd=out,env=env,check=True,timeout=360 if gas else None)
    finally:exe.unlink(missing_ok=True)
if __name__=='__main__':main()
