"""No-window .tex/brush/WIC regression. Run in an x64 VS developer shell.

Builds the standalone check outside the project and removes its EXE on exit.
Does not configure CMake or create an engine startup target.
"""
import argparse
from pathlib import Path
import shutil
import subprocess
import tempfile
import json
import struct
import zlib
import zipfile


def optional_map_fixtures(folder):
    roles = ('Diffuse', 'nor_gl', 'Rough', 'AO', 'Displacement')
    values = ((80,100,120), (128,128,255), (128,128,128), (200,200,200), (192,192,192))
    def png(rgb):
        def chunk(kind, data):
            return struct.pack('>I',len(data))+kind+data+struct.pack('>I',zlib.crc32(kind+data)&0xffffffff)
        return b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',2,2,8,2,0,0,0))+chunk(b'IDAT',zlib.compress((b'\0'+bytes(rgb)*2)*2))+chunk(b'IEND',b'')
    for case in range(36):
        assets=folder/str(case);config=assets/'Scripts/Config/TerrainTextures.lua';config.parent.mkdir(parents=True)
        config.write_text('return {gpu_resolution=256,textures={{id="fixture",name="fixture",file="fixture.tex",pom=true}}}',encoding='utf-8')
        mask=case if case<32 else 0 if case in (32,33) else 31
        maps={role:role+'.png' for bit,role in enumerate(roles) if mask&(1<<bit)}
        if case==33:maps={role:'missing-'+role+'.png' for role in roles}
        asset=dict(id='fixture',path='fixture',maps=maps)
        if case==32:del asset['maps']
        if case==34:asset['pom_height_available']=False
        with zipfile.ZipFile(assets/'fixture.tex','w',zipfile.ZIP_STORED) as archive:
            archive.writestr('manifest.json',json.dumps(dict(format='texture-bundle',version=1,assets=[asset])))
            for bit,role in enumerate(roles):
                if mask&(1<<bit):archive.writestr('fixture/'+role+'.png',b'not a PNG' if case==35 and role=='nor_gl' else png(values[bit]))


def main():
    root = Path(__file__).resolve().parents[2]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--vcpkg-installed', type=Path,
                        default=root / 'out/build/windows-release/vcpkg_installed')
    args = parser.parse_args()
    compiler = shutil.which('cl.exe')
    if not compiler:
        parser.error('Use the x64 Visual Studio developer shell (cl.exe is required).')
    triplet = args.vcpkg_installed.resolve() / 'x64-windows-static'
    with tempfile.TemporaryDirectory(prefix='terrain-textures-') as temporary:
        folder = Path(temporary)
        executable = folder / 'TerrainTextureTests.exe'
        command = [compiler, '/nologo', '/TP','/std:c++20', '/EHsc', '/utf-8', '/O2', '/MT',
                   '/I' + str(root / 'src'), '/I' + str(triplet / 'include'),
                   str(Path(__file__).with_name('TerrainTextureTests.h')),
                   '/Fe' + str(executable), '/Fo' + str(folder / 'test.obj'),
                   '/link', '/LIBPATH:' + str(triplet / 'lib'),
                   'lua.lib', 'ole32.lib', 'windowscodecs.lib']
        subprocess.run(command, cwd=folder, check=True)
        fixtures=folder/"optional-maps";optional_map_fixtures(fixtures)
        subprocess.run([str(executable), str(root / 'Assets'), str(root / 'Assets'),str(fixtures)],
                       cwd=folder, check=True, timeout=120)


if __name__ == '__main__':
    main()
