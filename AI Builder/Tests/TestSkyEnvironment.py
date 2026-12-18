"""No-window HDR reader/settings regression. Requires VS x64 C++ environment."""
from pathlib import Path
import tempfile,subprocess,shutil,argparse
ROOT=Path(__file__).resolve().parents[2]
def main():
    p=argparse.ArgumentParser();p.add_argument('--build-dir',type=Path,default=ROOT/'out/build/windows-release');a=p.parse_args()
    with tempfile.TemporaryDirectory(prefix='sky-environment-') as folder:
        out=Path(folder);exe=out/'sky.exe'
        subprocess.run(['cl','/nologo','/TP','/std:c++20','/EHsc','/utf-8','/I'+str(ROOT/'src'),'/I'+str(a.build_dir/'vcpkg_installed/x64-windows-static/include'),str(ROOT/'AI Builder/Tests/SkyEnvironmentTest.h'),'/Fo'+str(out/'sky.obj'),'/Fe'+str(exe)],check=True)
        subprocess.run([str(exe),str(ROOT/'Assets/Environments/SpongeBob/spongebob.hdr'),str(out/'bad.hdr'),
                        str(ROOT/'Assets/Environments/Sky/kloofendal_48d_partly_cloudy_puresky_4k.hdr'),
                        str(ROOT/'Assets/Environments/Sky/kloofendal_48d_partly_cloudy_4k.hdr')],check=True)
if __name__=='__main__':main()
