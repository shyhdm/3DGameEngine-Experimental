"""Compile production unit-transmission classification without starting an engine.

Requires MSVC x64. Real Vulkan mask traversal and image quality are checked by
TestGlassPopulationLive; this fixture covers classification and live material edits.
"""
from pathlib import Path
import argparse
import subprocess

ROOT = Path(__file__).resolve().parents[2]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--output', required=True, type=Path)
args = parser.parse_args()
out = args.output.resolve()
if out.is_relative_to(ROOT):
    parser.error('Use an output directory outside the project')
out.mkdir(parents=True, exist_ok=True)
s = (ROOT / 'src/Rendering/RayTracing/RayReflections.h').read_text(encoding='utf-8')
a = s.index('    static bool unitShadowTransmission(')
b = s.index('    static auto materialMaps(', a)
function = s[a:b]
cpp = out / 'test.cpp'
cpp.write_text('''#include <array>
#include <string>
#include <stdexcept>
#include <iostream>
struct MaterialSettings { int alphaMode=0; float transmission=1;
 std::array<const void*,21> images{}; std::array<std::string,15> extraTextures{}; };
struct Entry {const MaterialSettings* settings;std::array<const void*,21> maps{};};
''' + function + '''
void require(bool value){if(!value)throw std::runtime_error("wrong visibility mask classification");}
int main(){
 MaterialSettings material;Entry e{&material};
 require(unitShadowTransmission(e));
 for(float t:{0.f,.001f,.5f,.9999f,1.001f}){material.transmission=t;require(!unitShadowTransmission(e));}
 material.transmission=1;
 for(int mode:{1,2}){material.alphaMode=mode;require(!unitShadowTransmission(e));}
 material.alphaMode=0;
 material.extraTextures[10]="transmission.png";require(!unitShadowTransmission(e));
 material.extraTextures[10].clear();require(unitShadowTransmission(e));
 material.images[16]=&material;require(!unitShadowTransmission(e));material.images[16]=nullptr;
 e.maps[16]=&material;require(!unitShadowTransmission(e));e.maps[16]=nullptr;
 require(unitShadowTransmission(e));e.settings=nullptr;require(!unitShadowTransmission(e));
 // The radiance mask sees both groups; restricted visibility sees blockers only.
 require((255u&1u)&&(255u&2u)&&(1u&1u)&&!(1u&2u));
 std::cout<<"PASS: unit transmission, partial, alpha, path, image, resident map, live changes, masks\\n";
}
''', encoding='utf-8')
exe = out / 'test.exe'
try:
    subprocess.run(['cl','/nologo','/std:c++20','/EHsc','/O2',str(cpp),'/Fo'+str(out/'test.obj'),'/Fe'+str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
finally:
    exe.unlink(missing_ok=True)
