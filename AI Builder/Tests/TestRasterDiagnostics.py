"""Compile CPU-only raster diagnostics tests outside the project; requires MSVC x64 environment."""
from pathlib import Path
import argparse,subprocess
ROOT=Path(__file__).resolve().parents[2]
def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--output',required=True,type=Path);args=parser.parse_args();out=args.output.resolve()
    if out.is_relative_to(ROOT):raise ValueError('Use a directory outside the project')
    out.mkdir(parents=True,exist_ok=True);exe=out/'raster-diagnostics.exe'
    try:
        subprocess.run(['cl','/nologo','/TP','/std:c++20','/EHsc','/utf-8','/MT','/O2',str(ROOT/'AI Builder/Tests/RasterDiagnosticsTest.h'),'/I'+str(ROOT/'src'),'/Fo'+str(out/'raster-diagnostics.obj'),'/Fe'+str(exe)],cwd=out,check=True)
        subprocess.run([str(exe)],cwd=out,check=True)
    finally:exe.unlink(missing_ok=True)
if __name__=='__main__':main()
