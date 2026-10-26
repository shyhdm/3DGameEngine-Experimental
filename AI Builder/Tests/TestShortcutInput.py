"""Compile exact shortcut input regression without an engine window; use VS x64 environment."""
from pathlib import Path
import argparse,subprocess,tempfile,shutil
ROOT=Path(__file__).resolve().parents[2]
def main():
    parser=argparse.ArgumentParser();parser.add_argument('--build-dir',type=Path,default=ROOT/'out/build/windows-release');parser.add_argument('--output',type=Path);args=parser.parse_args()
    out=args.output or Path(tempfile.mkdtemp(prefix='shortcut-input-'));out.mkdir(parents=True,exist_ok=True)
    exe=out/'shortcut-input.exe'
    try:
        subprocess.run(['cl','/nologo','/TP','/std:c++20','/EHsc','/utf-8','/I'+str(ROOT/'AI Builder/Tests/ShortcutInputStub'),'/I'+str(ROOT/'src'),'/I'+str(args.build_dir/'vcpkg_installed/x64-windows-static/include'),str(ROOT/'AI Builder/Tests/ShortcutInputTest.h'),'/Fo'+str(out/'shortcut-input.obj'),'/Fe'+str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
    finally:
        exe.unlink(missing_ok=True)
        if not args.output:shutil.rmtree(out)
if __name__=='__main__':main()
