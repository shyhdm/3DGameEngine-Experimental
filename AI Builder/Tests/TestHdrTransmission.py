"""Scene transmission: model convexity and pipeline routing; no window."""
from pathlib import Path
import argparse, subprocess, os
ROOT = Path(__file__).resolve().parents[2]
p = argparse.ArgumentParser(description=__doc__)
p.add_argument('--output', required=True, type=Path)
p.add_argument('--build-dir', required=True, type=Path)
a = p.parse_args()
out = a.output.resolve()
if out.is_relative_to(ROOT):
    p.error('Use an external output directory')
out.mkdir(parents=True, exist_ok=True)
exe = out/'geometry.exe'
try:
    subprocess.run(['cl', '/nologo', '/TP','/std:c++20', '/EHsc', '/O2',
        '/I'+str(ROOT/'src'), '/I'+str(a.build_dir.resolve()/'vcpkg_installed/x64-windows-static/include'),
        str(ROOT/'AI Builder/Tests/HdrTransmissionGeometryTest.h'),
        '/Fo'+str(out/'geometry.obj'), '/Fe'+str(exe)], check=True, cwd=out)
    for model in ('BrilliantDiamond', 'LowPolyDiamond'):
        subprocess.run([str(exe), str(ROOT/f'Assets/Models/{model}.obj'),
                        str(out/f'{model}-planes.txt')], check=True)
finally:
    exe.unlink(missing_ok=True)
# Test the actual production selector independently of a Vulkan context.
hardware = (ROOT/'src/Rendering/RayTracing/HardwareRayTracing.h').read_text(encoding='utf-8')
start = hardware.index('    int MainPipelineIndex(')
end = hardware.index('    std::vector<int> RequiredPipelines(', start)
router = out/'routing.cpp'
router.write_text('#include <stdexcept>\n#include <iostream>\nstruct Router {\n'+hardware[start:end]+'\n};\nint main(){for(bool basic:{false,true})for(bool classic:{false,true}){\n Router r;\n if(r.MainPipelineIndex(0,basic,classic)!=(classic?5:basic?3:0))throw std::runtime_error("reflection changed");\n if(r.MainPipelineIndex(1,basic,classic)!=(classic?6:basic?4:1))throw std::runtime_error("GI changed");\n if(r.MainPipelineIndex(2,basic,false)!=(basic?25:2))throw std::runtime_error("transmission scene leak");\n }std::cout<<"PASS production pipeline routing: scene transmission; reflection/GI selectors unchanged\\n";}\n', encoding='utf-8')
exe = out/'routing.exe'
try:
    subprocess.run(['cl','/nologo','/TP','/std:c++20','/EHsc',str(router),'/Fo'+str(out/'routing.obj'),'/Fe'+str(exe)],check=True,cwd=out)
    subprocess.run([str(exe)],check=True)
finally:
    exe.unlink(missing_ok=True)
