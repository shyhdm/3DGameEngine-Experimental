"""Exercise the real scene panel with CPU ImGui, a registry adapter, and real temporary files."""
from pathlib import Path
import argparse,subprocess
ROOT=Path(__file__).resolve().parents[2]
def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--output',required=True,type=Path);p.add_argument('--build-dir',type=Path,default=ROOT/'out/build/windows-release');a=p.parse_args()
    out=a.output.resolve();out.mkdir(parents=True,exist_ok=True)
    if out.is_relative_to(ROOT):raise ValueError('Use an output directory outside the project')
    stub=out/'stubs/Scene';stub.mkdir(parents=True,exist_ok=True);(stub/'SceneManager.h').write_bytes((ROOT/'AI Builder/Tests/ScenePanelTestRegistry.h').read_bytes())
    deps=a.build_dir/'vcpkg_installed/x64-windows-static';exe=out/'scene-panel.exe'
    try:
        subprocess.run(['cl','/nologo','/TP','/std:c++20','/EHsc','/utf-8','/MT','/O2',str(ROOT/'AI Builder/Tests/ScenePanelFilesTest.h'),'/I'+str(out/'stubs'),'/I'+str(ROOT/'src'),'/I'+str(deps/'include'),'/Fo'+str(out/'scene-panel.obj'),'/Fe'+str(exe),'/link',str(deps/'lib/lua.lib'),str(deps/'lib/imgui.lib')],check=True)
        subprocess.run([str(exe),str(out/'fixtures')],check=True)
    finally:exe.unlink(missing_ok=True)
if __name__=='__main__':main()
