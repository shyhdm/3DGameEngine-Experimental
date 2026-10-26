"""Verify STBN provenance and the production GLSL sampler on an actual GL GPU.
Run from an x64 MSVC developer shell after configuring the engine Release build.
Generated executables and objects live only in a temporary directory.
"""
from pathlib import Path
import hashlib
import json
import subprocess
import tempfile

repo=Path(__file__).resolve().parents[2]
asset=repo/'Assets/Textures/STBN'
source=json.loads((asset/'SOURCE.json').read_text())
assert hashlib.sha256((asset/source['asset']).read_bytes()).hexdigest()==source['asset_sha256']
build=repo/'out/build/windows-release'
with tempfile.TemporaryDirectory(prefix='engine-stbn-') as directory:
    out=Path(directory);exe=out/'stbn.exe'
    subprocess.run(['cl','/nologo','/EHsc','/TP','/std:c++20','/MT','/O2','/utf-8',
                    '/I'+str(repo/'src'),'/I'+str(build/'vcpkg_installed/x64-windows-static/include'),
                    str(repo/'AI Builder/Tests/StbnGpuTest.h'),'/Fe:'+str(exe),'/Fo:'+str(out/'test.obj'),
                    '/link',str(build/'vcpkg_installed/x64-windows-static/lib/glfw3.lib'),
                    'opengl32.lib','user32.lib','gdi32.lib','shell32.lib','ole32.lib'],check=True,cwd=out)
    subprocess.run([str(exe),str(repo/'Assets')],check=True,cwd=out)
