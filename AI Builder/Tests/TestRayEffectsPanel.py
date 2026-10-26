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
#include <vector>
#include <string>
#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <utility>
#include <cmath>
std::vector<std::string> checkboxes,nodes,sliders;
bool effectsOpen=true;
bool recordCheckbox(const char* label,bool* v){checkboxes.emplace_back(label);return ImGui::Checkbox(label,v);}
bool recordTreeNode(const char* label){nodes.emplace_back(label);std::string s(label);if(s=="光追效果")ImGui::SetNextItemOpen(effectsOpen,ImGuiCond_Always);else ImGui::SetNextItemOpen(s=="焦散参数",ImGuiCond_Always);return ImGui::TreeNode(label);}
template<class... A> bool recordSliderFloat(const char* l,A&&... a){sliders.emplace_back(l);return ImGui::SliderFloat(l,std::forward<A>(a)...);}
template<class... A> bool recordSliderInt(const char* l,A&&... a){sliders.emplace_back(l);return ImGui::SliderInt(l,std::forward<A>(a)...);}
#include "Panel.h"
void require(bool v){if(!v)throw std::runtime_error("ray effects panel regression");}
bool has(const std::vector<std::string>& v,const char* s){return std::find(v.begin(),v.end(),s)!=v.end();}
void frame(bool rt,bool open,bool caustic){
 checkboxes.clear();nodes.clear();sliders.clear();effectsOpen=open;
 ImGui::CreateContext();auto& io=ImGui::GetIO();io.IniFilename=nullptr;io.DisplaySize={1000,1600};io.DeltaTime=1.f/60;
 unsigned char* pixels;int w,h;io.Fonts->GetTexDataAsRGBA32(&pixels,&w,&h);
 engine::RenderSettings settings;settings.lightingModel=engine::LightingModel::CookTorranceGGX;settings.rayTracing=rt;settings.caustics.enabled=caustic;
 ImGui::NewFrame();ImGui::SetNextWindowSize({900,1500});ImGui::Begin("test");
 engine::RenderConfig::drawLighting(settings,true,"",{},nullptr);
 ImGui::End();ImGui::Render();
 require(has(checkboxes,"采样HDR")==(rt&&open));
 require(has(checkboxes,"玻璃焦散")==(rt&&open));
 require(has(nodes,"焦散参数")==(rt&&open&&caustic));
 require(has(sliders,"光子分辨率")==(rt&&open&&caustic));
 if(rt&&open)require(std::find(checkboxes.begin(),checkboxes.end(),"采样HDR")<std::find(checkboxes.begin(),checkboxes.end(),"玻璃焦散"));
 require(!settings.rayParameters.sampleHDR);
 ImGui::DestroyContext();
}
int main(){frame(false,true,true);frame(true,false,true);frame(true,true,false);frame(true,true,true);std::cout<<"PASS real ImGui: RT visibility, collapsed group, HDR-before-caustics ordering, conditional caustic parameters and HDR default off\n";}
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
