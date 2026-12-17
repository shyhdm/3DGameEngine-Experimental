"""Compile and run GPU FEM terrain collision without graphics or a window.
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
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--build-dir',required=True,type=Path);parser.add_argument('--output',required=True,type=Path);parser.add_argument('--rebound',action='store_true',help='Run soft material rebound trials and write rebound.csv');args=parser.parse_args()
    build=args.build_dir.resolve();out=args.output.resolve()
    if out.is_relative_to(ROOT):raise ValueError('Use an output directory outside the project')
    out.mkdir(parents=True,exist_ok=True)
    commands=json.loads((build/'compile_commands.json').read_text(encoding='utf-8'))
    main=next(row for row in commands if Path(row['file']).name=='main.h');configured=windows_args(main['command'])
    flags=[arg for arg in configured[1:] if arg.startswith(('-I','-external:I','-D')) and 'EXPORTS' not in arg]
    ninja=(build/'build.ninja').read_text(encoding='utf-8');start=ninja.index('build bin\\EngineRuntime.dll ');block=ninja[start:ninja.index('\n# ===',start)]
    libraries=windows_args('link '+re.search(r'^  LINK_LIBRARIES = (.*)$',block,re.M).group(1))[1:]
    libraries=[str(build/lib) if (build/lib).exists() else lib for lib in libraries]
    exe=out/'soft-terrain-collision.exe';obj=out/'soft-terrain-collision.obj';source=ROOT/'AI Builder/Tests/SoftTerrainCollisionTest.h'
    command=[configured[0],'/nologo','/TP','/std:c++20','/EHsc','/Od','/Gy','/Gw','/DNDEBUG','/MT','/utf-8','/bigobj','/external:W0','-I'+str(ROOT/'src'),*flags,str(source),'/Fo'+str(obj),'/Fe'+str(exe),'/link','/OPT:REF','/INCREMENTAL:NO',*libraries]
    try:
        subprocess.run(command,cwd=out,check=True)
        env=dict(os.environ);env['PATH']=str(build/'bin')+os.pathsep+env.get('PATH','')
        subprocess.run([str(exe)]+(["--rebound"] if args.rebound else []),cwd=out,env=env,check=True)
    finally:exe.unlink(missing_ok=True)
if __name__=='__main__':main()
