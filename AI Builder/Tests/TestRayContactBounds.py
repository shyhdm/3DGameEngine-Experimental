"""CPU contact-query broad phase regression; MSVC x64, no engine window."""
from pathlib import Path
import argparse, subprocess
ROOT=Path(__file__).resolve().parents[2]
p=argparse.ArgumentParser(description=__doc__);p.add_argument('--output',required=True,type=Path);a=p.parse_args()
out=a.output.resolve()
if out.is_relative_to(ROOT):p.error('Use an external output directory')
out.mkdir(parents=True,exist_ok=True);exe=out/'contact-bounds.exe';obj=out/'contact-bounds.obj'
try:
 subprocess.run(['cl','/nologo','/TP','/std:c++20','/EHsc','/O2','/I'+str(ROOT/'src'),str(ROOT/'AI Builder/Tests/RayContactBoundsTest.h'),'/Fo'+str(obj),'/Fe'+str(exe)],cwd=out,check=True)
 subprocess.run([str(exe)],cwd=out,check=True)
finally:
 exe.unlink(missing_ok=True);obj.unlink(missing_ok=True)
