"""Create a standalone Windows x64 ZIP from a completed Release build."""
import argparse
from pathlib import Path
import os
import zipfile

ROOT = Path(__file__).resolve().parents[1]


def package(output, crt):
    binary = ROOT / 'out/build/windows-release/bin'
    files = {name: binary/name for name in (
        '3DGameEngine.exe','EngineRuntime.dll','EditorCode.dll','EngineSurfaceCompiler.exe','PhysX_64.dll',
        'PhysXCooking_64.dll','PhysXFoundation_64.dll','PhysXCommon_64.dll','PhysXGpu_64.dll')}
    files['vcruntime140.dll'] = crt
    files['P.cmd'] = ROOT/'P.cmd'
    # Allow-list deployed resources. Do not distribute runtime state or live DLLs.
    for folder in ('assets','Licenses'):
        for src in (binary/folder).rglob('*'):
            if src.is_file() and not src.is_symlink():
                files[src.relative_to(binary).as_posix()] = src
    for key in ('assets/Scripts/Config/Game.lua','Licenses/ThirdParty/PhysX/LICENSE.md'):
        if key not in files:
            raise FileNotFoundError(key)
    import re
    config = files['assets/Scripts/Config/Game.lua'].read_text('utf8')
    for path in re.findall(r'file\s*=\s*"(Scene/[^"]+/data/scene\.json)"',config):
        if 'assets/Scripts/'+path not in files:
            raise FileNotFoundError(path)
    for key,src in files.items():
        if not src.is_file() or (key.endswith('.tex') and src.stat().st_size < 1024):
            raise ValueError(f'Missing or incomplete file {key}')
    output.parent.mkdir(parents=True,exist_ok=True)
    with zipfile.ZipFile(output,'x',compression=zipfile.ZIP_DEFLATED,compresslevel=1,allowZip64=True) as z:
        z.writestr('3DGameEngine/portable.flag','Use adjacent assets only.\n')
        z.writestr('3DGameEngine/使用说明.txt',(
            '请先完整解压到可写的本地文件夹，再双击 P.cmd 或 3DGameEngine.exe。\r\n'
            '保留所有 DLL、portable.flag、assets 和 Licenses。请使用 Windows x64 和最新 NVIDIA 显卡驱动。\r\n'
            '这是免编译版，不需要开发工具。修改场景前请备份 assets。\r\n').encode('utf-8-sig'))
        for name,src in sorted(files.items()):
            z.write(src,'3DGameEngine/'+name,compress_type=zipfile.ZIP_STORED if name.endswith('.tex') else zipfile.ZIP_DEFLATED)
    print(output,output.stat().st_size,'bytes')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output',type=Path)
    parser.add_argument('--crt',type=Path,help='x64 release vcruntime140.dll from Visual Studio Redist')
    args=parser.parse_args()
    crt=args.crt
    if not crt:
        redist=Path(os.environ['VCToolsRedistDir'])
        crt=next((redist/'x64').glob('Microsoft.VC*.CRT/vcruntime140.dll'))
    package(args.output,crt)
