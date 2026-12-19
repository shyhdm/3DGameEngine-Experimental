"""Headless dock and floating panel resize regression. Run in an x64 VS shell."""
import argparse
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--build-dir', type=Path, default=ROOT / 'out/build/windows-release')
    deps = parser.parse_args().build_dir.resolve() / 'vcpkg_installed/x64-windows-static'
    with tempfile.TemporaryDirectory(prefix='panel-layout-') as folder:
        exe = Path(folder) / 'layout.exe'
        subprocess.run(['cl', '/nologo', '/TP', '/std:c++20', '/EHsc', '/utf-8', '/MT',
                        '/I' + str(ROOT / 'src'), '/I' + str(deps / 'include'),
                        str(ROOT / 'AI Builder/Tests/PanelLayoutTest.h'), '/Fe' + str(exe),
                        '/link', str(deps / 'lib/imgui.lib'), 'user32.lib', 'gdi32.lib',
                        'imm32.lib', 'shell32.lib'], cwd=folder, check=True)
        subprocess.run([str(exe)], cwd=folder, check=True, timeout=30)


if __name__ == '__main__':
    main()
