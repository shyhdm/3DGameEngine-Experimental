"""Run in an x64 VS developer shell. No engine window or graphics context."""
from pathlib import Path
import subprocess
import tempfile
import os

root = Path(__file__).resolve().parents[2]
build = root / 'out/build/windows-release'
lines = (build / 'build.ninja').read_text(encoding='utf8').splitlines()
includes = next(line.split(' = ', 1)[1].split() for line in lines
                if line.startswith('  INCLUDES = ') and 'physx' in line.lower()
                and 'ThirdParty' in line and 'vcpkg_installed' in line)
foundation = next(token for line in lines if 'LINK_LIBRARIES =' in line
                  for token in line.split() if token.endswith('PhysXFoundation_64.lib'))
lib = build / 'vcpkg_installed/x64-windows-static/lib'
with tempfile.TemporaryDirectory(prefix='material-panel-') as folder:
    exe = Path(folder) / 'panel.exe'
    subprocess.run(['cl', '/nologo', '/std:c++20', '/EHsc', '/utf-8', '/O1', '/Gy', '/MT',
                    '/DNDEBUG', '/bigobj', '/TP', *includes, str(Path(__file__).with_name('MaterialPanelTest.h').resolve()),
                    '/Fe'+str(exe), '/link', '/OPT:REF', foundation, str(lib / 'imgui.lib'), str(lib / 'lua.lib'), str(lib / 'glfw3.lib'), 'shell32.lib',
                    'imm32.lib', 'user32.lib', 'gdi32.lib', 'ole32.lib', 'windowscodecs.lib'], cwd=folder, check=True)
    subprocess.run([str(exe)], cwd=root, check=True, env={**os.environ, 'PATH': str(build / 'bin') + os.pathsep + os.environ['PATH']})
