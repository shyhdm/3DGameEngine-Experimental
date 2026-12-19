"""Real ImGui headless test for the ray-effects group; no engine window."""
from pathlib import Path
import argparse, subprocess
ROOT=Path(__file__).resolve().parents[2]
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--output',required=True,type=Path)
p.add_argument('--build-dir',required=True,type=Path)
a=p.parse_args();out=a.output.resolve()
if out.is_relative_to(ROOT):p.error('Use an external output directory')
out.mkdir(parents=True,exist_ok=True)
source=(ROOT/'src/Imgui/RenderConfig.h').read_text(encoding='utf-8')
source=source.replace('private:','public:').replace('ImGui::Checkbox(','recordCheckbox(').replace('ImGui::TreeNode(','recordTreeNode(').replace('ImGui::SliderFloat(','recordSliderFloat(').replace('ImGui::SliderInt(','recordSliderInt(')
(out/'Panel.h').write_text(source,encoding='utf-8')
cpp=out/'panel.cpp'
cpp.write_text(r'''#include <imgui.h>
#include "Rendering/Graphics/RenderSettingsLayers.h"
#include <vector>
#include <string>
#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <utility>
#include <cmath>
std::vector<std::string> checkboxes,nodes,sliders;
bool effectsOpen=true,rcOpen=false;
bool recordCheckbox(const char* label,bool* v){checkboxes.emplace_back(label);return ImGui::Checkbox(label,v);}
bool recordTreeNode(const char* label){nodes.emplace_back(label);std::string s(label);if(s=="光追效果")ImGui::SetNextItemOpen(effectsOpen,ImGuiCond_Always);else ImGui::SetNextItemOpen(s=="光追参数"||s=="焦散参数"||(rcOpen&&s=="辐射级联参数"),ImGuiCond_Always);return ImGui::TreeNode(label);}
template<class... A> bool recordSliderFloat(const char* l,A&&... a){sliders.emplace_back(l);return ImGui::SliderFloat(l,std::forward<A>(a)...);}
template<class... A> bool recordSliderInt(const char* l,A&&... a){sliders.emplace_back(l);return ImGui::SliderInt(l,std::forward<A>(a)...);}
#include "Panel.h"
void require(bool v){if(!v)throw std::runtime_error("ray effects panel regression");}
bool has(const std::vector<std::string>& v,const char* s){return std::find(v.begin(),v.end(),s)!=v.end();}
void frame(bool rt,bool open,bool caustic,bool rc=false,bool expanded=false){
 rcOpen=expanded;
 checkboxes.clear();nodes.clear();sliders.clear();effectsOpen=open;
 ImGui::CreateContext();auto& io=ImGui::GetIO();io.IniFilename=nullptr;io.DisplaySize={1000,1600};io.DeltaTime=1.f/60;
 unsigned char* pixels;int w,h;io.Fonts->GetTexDataAsRGBA32(&pixels,&w,&h);
 engine::RenderSettings settings;settings.lightingModel=engine::LightingModel::CookTorranceGGX;settings.rayTracing=rt;settings.caustics.enabled=caustic;
 auto& ray=settings.rayParameters;
 ray.radianceCascades=rc;
 engine::RenderSettingsCodec::apply(ray,engine::RenderSettingsCodec::Json{
   {"denoise",false},{"reuse",false},{"roughReflectionReuse",false},{"spatialProbeLod",false}});
 using RT=engine::RayTracingSettings;
 static_assert(RT::denoise&&RT::reuse&&RT::roughReflectionReuse&&RT::spatialProbeLod);
 engine::RenderSettingsLayers layers;
 auto legacy=engine::RenderSettingsCodec::Json{{"samples",4},{"denoise",false},{"reuse",false},{"roughReflectionReuse",false},{"spatialProbeLod",false}};
 layers.activate(engine::RenderSettingsCodec::Json{{"rayParameters",legacy}});
 layers.effective.rayParameters.samples=6;
 layers.commitEdits();
 require(layers.overrides.at("rayParameters").size()==1&&layers.overrides.at("rayParameters").at("samples")==6);
 auto saved=engine::RenderSettingsCodec::encode(ray);
 for(auto k:{"denoise","reuse","roughReflectionReuse","spatialProbeLod"})require(!saved.contains(k));
 ImGui::NewFrame();ImGui::SetNextWindowSize({900,1500});ImGui::Begin("test");
 engine::RenderConfig::drawLighting(settings,true,"",{},nullptr);
 ImGui::End();ImGui::Render();
 require(!has(checkboxes,"采样HDR"));
 for(auto label:{"降噪","光照复用","粗糙反射复用","空间分辨率 LOD"})require(!has(checkboxes,label));
 require(has(nodes,"辐射级联参数")==(rt&&rc));
 require(has(sliders,"光追分辨率")==rt);
 require(has(sliders,"间接光采样")==(rt&&!rc));
 for(auto label:{"显示探针","LOD 彩色图块调试"})require(has(checkboxes,label)==(rt&&rc&&expanded));
 require(has(sliders,"回退采样")==(rt&&rc));
 if(rt){
  const auto name=rc?"回退采样":"间接光采样";
  const auto sample=std::find(sliders.begin(),sliders.end(),"采样");
  require(std::count(sliders.begin(),sliders.end(),name)==1);
  require(sliders.end()-sample>=3&&sample[1]==name&&sample[2]=="反弹");
 }
 for(auto label:{"级联层数","重建层级","距离倍率","探针间距倍率"})require(has(sliders,label)==(rt&&rc&&expanded));
 require(has(checkboxes,"玻璃焦散")==(rt&&open));
 require(has(nodes,"焦散参数")==(rt&&open&&caustic));
 require(has(sliders,"光子分辨率")==(rt&&open&&caustic));
 ImGui::DestroyContext();
}
int main(){frame(false,true,true);frame(true,false,true);frame(true,true,false);frame(true,true,true);frame(true,true,true,true,false);frame(true,true,true,true,true);std::cout<<"PASS real ImGui: forced defaults, RC subtree, RT visibility, collapsed group, removed HDR toggle and conditional caustic parameters\n";}
''',encoding='utf-8')
includes=a.build_dir.resolve()/'vcpkg_installed/x64-windows-static'
exe=out/'panel.exe'
try:
    subprocess.run(['cl','/nologo','/std:c++20','/EHsc','/utf-8','/O2','/MT',
        '/I'+str(ROOT/'src'),'/I'+str(includes/'include'),str(cpp),
        '/Fo'+str(out/'panel.obj'),'/Fe'+str(exe),'/link',str(includes/'lib/imgui.lib'),
        'imm32.lib'],check=True,cwd=out)
    subprocess.run([str(exe)],check=True)
finally:
    exe.unlink(missing_ok=True)
