"""No-window .tex/brush/WIC regression. Run in an x64 VS developer shell.

Builds the standalone check outside the project and removes its EXE on exit.
Does not configure CMake or create an engine startup target.
"""
import argparse
from pathlib import Path
import shutil
import subprocess
import tempfile


def main():
    root = Path(__file__).resolve().parents[2]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--vcpkg-installed', type=Path,
                        default=root / 'out/build/windows-release/vcpkg_installed')
    args = parser.parse_args()
    compiler = shutil.which('cl.exe')
    if not compiler:
        parser.error('Use the x64 Visual Studio developer shell (cl.exe is required).')
    triplet = args.vcpkg_installed / 'x64-windows-static'
    with tempfile.TemporaryDirectory(prefix='terrain-textures-') as temporary:
        folder = Path(temporary)
        executable = folder / 'TerrainTextureTests.exe'
        command = [compiler, '/nologo', '/std:c++20', '/EHsc', '/utf-8', '/O2', '/MT',
                   '/I' + str(root / 'src'), '/I' + str(triplet / 'include'),
                   str(Path(__file__).with_name('TerrainTextureTests.cpp')),
                   '/Fe' + str(executable), '/Fo' + str(folder / 'test.obj'),
                   '/link', '/LIBPATH:' + str(triplet / 'lib'),
                   'lua.lib', 'ole32.lib', 'windowscodecs.lib']
        subprocess.run(command, cwd=folder, check=True)
        subprocess.run([str(executable), str(root / 'Assets'), str(root / 'Assets')],
                       cwd=folder, check=True, timeout=120)


if __name__ == '__main__':
    main()
