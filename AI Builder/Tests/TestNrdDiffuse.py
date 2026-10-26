"""Run the NRD diffuse and specular GPU regressions from an x64 MSVC developer shell.

Build the engine first. Generated shaders, objects and executables stay in the
system temporary directory and are removed after the test completes.
"""
from pathlib import Path
import argparse
import os
import subprocess
import tempfile

repo = Path(__file__).resolve().parents[2]
parser = argparse.ArgumentParser()
parser.add_argument('--build-dir', type=Path, default=repo/'out/build/windows-release')
args = parser.parse_args()
sdk = Path(os.environ['VULKAN_SDK'])
build = args.build_dir.resolve()
libraries = [build/'engine_nrd.lib', build/'ThirdParty/NRD/NRD.lib',
             build/'ThirdParty/ShaderMake/ShaderMakeBlob.lib', sdk/'Lib/vulkan-1.lib']
for library in libraries:
    if not library.is_file():
        raise SystemExit(f'Build the NRD-enabled engine first; missing {library}')
with tempfile.TemporaryDirectory(prefix='engine-nrd-') as directory:
    out = Path(directory)
    exe = out/'nrd-test.exe'
    subprocess.run(['cl', '/nologo', '/EHsc', '/TP','/std:c++20', '/MT', '/O2', '/utf-8',
                    '/I'+str(repo/'src'), '/I'+str(sdk/'Include'),
                    '/I'+str(build/'vcpkg_installed/x64-windows-static/include'),
                    str(repo/'AI Builder/Tests/RayNrdDenoiserTest.h'), '/Fe:'+str(exe),
                    '/Fo:'+str(out/'test.obj'), '/Fd:'+str(out/'test.pdb'), '/link',
                    *map(str, libraries)], check=True, cwd=out)
    for extra in ([], ["specular"], ["transmission"], ["rc-fallback"]):
        subprocess.run([str(exe), str(repo/'Assets/Shaders'), *extra], check=True, cwd=out)
