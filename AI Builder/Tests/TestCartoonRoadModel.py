"""Run the generated cartoon road through the engine GLB importer in an MSVC x64 developer shell.
Uses an existing build's GLM headers; never configures or starts the engine.
"""
from pathlib import Path
import argparse, subprocess
ROOT=Path(__file__).resolve().parents[2]

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build-dir',required=True,type=Path)
    parser.add_argument('--output',required=True,type=Path)
    args=parser.parse_args()
    out=args.output.resolve()
    if out.is_relative_to(ROOT):raise ValueError('Use a test output directory outside the project')
    out.mkdir(parents=True,exist_ok=True)
    exe=out/'cartoon-road.exe'
    obj=out/'cartoon-road.obj'
    includes=args.build_dir.resolve()/'vcpkg_installed/x64-windows-static/include'
    try:
        subprocess.run(['cl','/nologo','/TP','/std:c++20','/EHsc','/utf-8','/MT','/I'+str(ROOT/'src'),'/I'+str(includes),str(ROOT/'AI Builder/Tests/CartoonRoadModelTest.h'),'/Fo'+str(obj),'/Fe'+str(exe)],cwd=out,check=True)
        subprocess.run([str(exe),str(ROOT/'Assets/Models/SpongeBobRoad/SpongeBobRoad.glb')],cwd=out,check=True)
    finally:
        exe.unlink(missing_ok=True)
        obj.unlink(missing_ok=True)

if __name__=='__main__':main()
