"""No-window filtering policy checks; temporary executable is removed on exit."""
from pathlib import Path
import shutil
import subprocess
import tempfile
root=Path(__file__).resolve().parents[2]
compiler=shutil.which('cl.exe')
if not compiler:raise SystemExit('Use the x64 Visual Studio developer shell')
with tempfile.TemporaryDirectory(prefix='texture-filtering-') as directory:
    folder=Path(directory)
    subprocess.run([compiler,'/nologo','/TP','/std:c++20','/EHsc','/utf-8','/I'+str(root/'src'),'/I'+str(root/'out/build/windows-release/vcpkg_installed/x64-windows-static/include'),str(Path(__file__).with_name('TextureFilteringTests.h')),'/Fe'+str(folder/'check.exe'),'/Fo'+str(folder/'check.obj')],cwd=folder,check=True)
    subprocess.run([str(folder/'check.exe')],cwd=folder,check=True)
print('PASS: five levels, 2D/array textures, samplers, nearest preservation, hardware cap, unsupported fallback')
