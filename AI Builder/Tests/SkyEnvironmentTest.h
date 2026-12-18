#include "Rendering/HdrPanorama.h"
#include "Rendering/Graphics/RenderSettingsLayers.h"
#include "Core/RuntimeProbeProtocol.h"
#include <iostream>
#include <functional>
using namespace engine;
int checks=0;
void check(bool ok){++checks;if(!ok)throw std::runtime_error("Check failed: "+std::to_string(checks));}
void rejects(const std::function<void()>& f){bool rejected=false;try{f();}catch(const std::exception&){rejected=true;}check(rejected);}
int main(int argc,char** argv){try{
    check(argc==5);
    for(int i=3;i<=4;++i){
        const auto sky=HdrPanorama::load(argv[i],true);
        check(sky.width==4096&&sky.height==2048);
        float peak=0;
        for(auto p:sky.pixels)peak=std::max({peak,p.x,p.y,p.z});
        check(i==3?peak==75264.f:peak>64.f);
    }
    const auto hdr=HdrPanorama::load(argv[1]);
    check(hdr.width==1774&&hdr.height==887);check(hdr.pixels.size()==1573538);
    float peak=0;for(const auto& p:hdr.pixels){check(glm::all(glm::greaterThanEqual(p,glm::vec3(0))));peak=std::max(peak,std::max(p.x,std::max(p.y,p.z)));}check(peak>1&&peak<=64);
    for(int j=0;j<hdr.height;++j)check(glm::length(hdr.pixels[j*hdr.width]-hdr.pixels[j*hdr.width+hdr.width-1])<1e-6f);
    for(int i=1;i<hdr.width;++i){check(hdr.pixels[i]==hdr.pixels[0]);check(hdr.pixels[(hdr.height-1)*hdr.width+i]==hdr.pixels[(hdr.height-1)*hdr.width]);}
    RenderSettings old;RenderSettingsCodec::apply(old,nlohmann::json{{"skybox",true}});check(old.skybox&&old.skyEnvironment==SkyEnvironment::Sky);
    auto custom=old;custom.skyEnvironment=SkyEnvironment::SpongeBob;auto encoded=RenderSettingsCodec::encode(custom);RenderSettings decoded;RenderSettingsCodec::apply(decoded,encoded);check(custom==decoded);
    RenderSettingsCodec::apply(decoded,nlohmann::json{{"skyEnvironment",2}});
    check(decoded.skyEnvironment==SkyEnvironment::Museum);
    rejects([&]{RenderSettingsCodec::apply(decoded,nlohmann::json{{"skyEnvironment",3}});});
    rejects([&]{RenderSettingsCodec::apply(decoded,nlohmann::json{{"skyEnvironment",-1}});});
    RenderSettingsLayers layers;layers.activate({{"skyEnvironment",1},{"skybox",true}});check(layers.effective.skyEnvironment==SkyEnvironment::SpongeBob);layers.effective.skyEnvironment=SkyEnvironment::Sky;layers.commitEdits();check(layers.overrides["skyEnvironment"]==0);check(layers.global.skyEnvironment==SkyEnvironment::Sky);
    probe::settings({{"sky_environment","sky"}});probe::settings({{"sky_environment","spongebob"}});
    for(const auto& v:std::vector<nlohmann::json>{2,true,"bad",nullptr})rejects([&]{probe::settings({{"sky_environment",v}});});
    const auto fixture=std::filesystem::path(argv[2]);
    const auto bad=[&](std::string bytes){std::ofstream out(fixture,std::ios::binary);out.write(bytes.data(),bytes.size());out.close();rejects([&]{HdrPanorama::load(fixture);});};
    bad("");bad("#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 4 +X 8\n");
    bad("#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 9999 +X 19998\n");
    bad("#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n+Y 4 +X 8\n");
    std::string base="#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 4 +X 8\n";base.append({2,2,0,8});bad(base+std::string(1,'\0'));bad(base+std::string(1,char(137))+"x");
    std::filesystem::remove(fixture);std::cout<<checks<<" sky environment checks passed\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
