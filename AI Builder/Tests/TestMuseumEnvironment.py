"""Check Museum HDR radiance and production scene/probe settings without an engine window."""
from pathlib import Path
import argparse
import json
import subprocess

ROOT = Path(__file__).resolve().parents[2]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--output', required=True, type=Path)
args = parser.parse_args()
out = args.output.resolve()
if out.is_relative_to(ROOT):
    parser.error('Use an output directory outside the project')
out.mkdir(parents=True, exist_ok=True)
scene = json.loads((ROOT/'Assets/Scripts/Scene/Test/Museum/data/scene.json').read_text(encoding='utf-8'))
assert scene['sceneGroup']=='Test' and scene['settingsOverrides']=='settings-overrides.json'
objects=scene['objects']
assert sum(o['name']=='大钻石' for o in objects)==1
assert not (ROOT/'Assets/Scripts/Scene/Test/Museum/main.lua').exists()
floor=next(o for o in objects if (o.get('mesh') or {}).get('groundSlab'))
assert floor['transform']['position'][1]==0
from PIL import Image
import numpy as np
maps = [np.asarray(Image.open(ROOT/'Assets/Textures/MarbleGrid'/name).convert('RGB')) for name in ['albedo.png', 'normal.png', 'roughness.png']]
assert maps[0].shape == maps[1].shape == maps[2].shape
assert maps[1][:,:,2].mean() > 240
assert .10 < .12*maps[2][:,:,0].mean()/255 < .12

rigids=[o['rigidBody']['desc'] for o in objects if o.get('rigidBody')]
assert len(rigids)==3 and all(d['isStatic'] for d in rigids)
metadata = json.loads((ROOT/'Assets/Environments/Museum/provenance.json').read_text())
import hashlib
active=metadata['active']
assert active['file']=='st_fagans_interior_4k.hdr'
assert hashlib.sha256((ROOT/'Assets/Environments/Museum'/active['file']).read_bytes()).hexdigest()==active['sha256']
for name, source in [('museum.hdr', 'museum-lighting-source.png'), ('museum-sky.hdr', 'museum-sky-source.png')]:
    assert metadata['assets'][name]['source'] == source
    assert metadata['assets'][name]['source_sha256'] == hashlib.sha256((ROOT/'Assets/Environments/Museum'/source).read_bytes()).hexdigest()
cpp = out/'check.cpp'
cpp.write_text(r'''#include "Rendering/HdrPanorama.h"
#include "Rendering/MaterialLibrary.h"
#include "Rendering/Graphics/RenderSettingsLayers.h"
#include "Core/RuntimeProbeProtocol.h"
#include <iostream>
#include <algorithm>
#define require(v) do { if(!(v))throw std::runtime_error("Museum regression failed at line "+std::to_string(__LINE__)); } while(false)
int main(int argc,char** argv) try {
 using namespace engine;require(argc==2);std::filesystem::path root=argv[1];
 auto materials=MaterialLibrary::read(root/"Assets/Scripts/Config/Materials.lua",root/"Assets");
 const auto marble=MaterialLibrary::find("material.marble.grid",materials);require(marble);
 const auto index=std::size_t(marble-materials.data());require(index>0&&materials[index-1].settings.id=="material.checkerboard");
 const auto& material=marble->settings;
 require(MaterialLibrary::find("material.checkerboard",materials)->settings.tiling==glm::vec2(1));
 require(material.roughness==.12f&&material.normalScale==.1f&&material.metallic==0&&material.tiling==glm::vec2(1)&&material.groundRepeatMeters==4.f);
 require(material.texture.filename()=="albedo.png"&&material.normalTexture.filename()=="normal.png"&&material.roughnessTexture.filename()=="roughness.png");
 std::ifstream doc(root/"Assets/Scripts/Scene/Test/Museum/data/scene.json");nlohmann::json scene;doc>>scene;
 std::ifstream res(root/"Assets/Scripts/Scene/Test/Museum/data"/scene.at("resourcesFile").get<std::string>(),std::ios::binary);
 const auto resources=nlohmann::json::from_cbor(res);
 for(const auto& o:scene.at("objects"))if(o.at("mesh").is_object()&&o.at("mesh").value("groundSlab",false)){
  const auto& m=resources.at("materials").at(std::to_string(o.at("mesh").at("material").at("materialRef").get<int>()));
  require(m.at("id")=="material.marble.grid"&&std::abs(m.at("roughness").get<float>()-.12f)<1e-5f);
 }
 {
  auto hall=HdrPanorama::load(root/"Assets/Environments/Museum/st_fagans_interior_4k.hdr");
  require(hall.width==4096&&hall.height==2048);
  float peak=0.f;for(auto c:hall.pixels)peak=std::max({peak,c.x,c.y,c.z});
  require(peak==1768.f);std::cout<<"St. Fagans 4K peak "<<peak<<"\n";
 }
 // Keep checks for the archived studio and gradient assets.
 auto a=HdrPanorama::load(root/"Assets/Environments/Museum/museum.hdr");
 auto b=HdrPanorama::load(root/"Assets/Environments/Museum/museum-sky.hdr");
 require(a.width==4096&&a.height==2048&&b.width==4096&&b.height==2048&&a.pixels!=b.pixels);
 float peak=0,low=1e6;for(auto c:a.pixels){peak=std::max({peak,c.x,c.y,c.z});low=std::min(low,glm::dot(c,glm::vec3(.2126f,.7152f,.0722f)));}
 require(peak>40&&peak<65504&&low>0&&peak/low>1000);
 std::size_t brightShell=0;for(auto c:a.pixels)if(std::min({c.x,c.y,c.z})>.45f)++brightShell;
 require(brightShell>a.pixels.size()*.1); // Approved gallery still has bright architectural surfaces.
 for(auto c:b.pixels)require(std::isfinite(c.x)&&std::isfinite(c.y)&&std::isfinite(c.z)&&c.x>=0&&c.y>=0&&c.z>=0);
 require(b.pixels.front().x>b.pixels.back().x);
 for(int y=0;y<b.height;++y){const auto row=b.pixels[std::size_t(y)*b.width];
  require(row.x==row.y&&row.y==row.z);
  if(y)require(row.x<=b.pixels[std::size_t(y-1)*b.width].x);
  for(int x=1;x<b.width;++x)require(b.pixels[std::size_t(y)*b.width+x]==row);
 }


 RenderSettings settings;require(settings.skyEnvironment==SkyEnvironment::Sky);
 for(int i:{0,1,2}){RenderSettingsCodec::apply(settings,{{"skyEnvironment",i}});require(int(settings.skyEnvironment)==i);}
 bool rejected=false;try{RenderSettingsCodec::apply(settings,{{"skyEnvironment",3}});}catch(...){rejected=true;}require(rejected);
 std::ifstream in(root/"Assets/Scripts/Scene/Test/Museum/data/settings-overrides.json");nlohmann::json patch;in>>patch;
 const auto& overrides=patch.at("render");
 require(overrides.size()==2&&overrides.at("skybox")==true&&overrides.at("skyEnvironment")==2);
 RenderSettingsLayers layers;
 RenderSettingsCodec::apply(layers.global,{{"rayTracing",false},{"volumetricFog",{{"enabled",true}}},{"bloom",{{"enabled",true}}},{"lensFlare",{{"enabled",true}}},{"cookTorranceGGX",{{"exposureEV",-1.25},{"environmentStrength",.57}}}});
 const auto originalGlobal=layers.global;auto expected=originalGlobal;expected.skybox=true;expected.skyEnvironment=SkyEnvironment::Museum;
 layers.activate(overrides);
 require(layers.effective==expected&&layers.global==originalGlobal);
 layers.global.rayTracing=true;layers.global.volumetricFog.enabled=false;layers.global.bloom.enabled=false;layers.global.lensFlare.enabled=false;
 expected=layers.global;expected.skybox=true;expected.skyEnvironment=SkyEnvironment::Museum;
 layers.activate(overrides);require(layers.effective==expected);

 require(RenderSettingsCodec::encode(layers.effective).at("skyEnvironment")==2);
 for(const char* name:{"sky","spongebob","museum"})engine::probe::settings({{"sky_environment",name}});
 std::cout<<"PASS: archived paired HDR "<<a.width<<"x"<<a.height<<", peak "<<peak<<", contrast "<<peak/low<<", scene-local settings and all sky enums\n";
} catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
''', encoding='utf-8')
exe = out/'check.exe'
try:
    subprocess.run(['cl','/nologo','/std:c++20','/EHsc','/O2',str(cpp),'/I'+str(ROOT/'src'),
                    '/I'+str(ROOT/'out/build/windows-release/vcpkg_installed/x64-windows-static/include'),
                    '/MT','/utf-8','/Fo'+str(out/'check.obj'),'/Fe'+str(exe),str(ROOT/'out/build/windows-release/vcpkg_installed/x64-windows-static/lib/lua.lib')],check=True)
    subprocess.run([str(exe),str(ROOT)],check=True)
finally:
    exe.unlink(missing_ok=True)
