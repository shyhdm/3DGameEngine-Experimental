#include "Scene/TerrainDefinition.h"
#include <iostream>
using namespace engine;
static int checked=0;
static void require(bool value,const char* message){++checked;if(!value)throw std::runtime_error(message);}
int main()try {
    nlohmann::json config={{"type","rolling_hills"},{"seed",7921},{"sample_spacing",1.25},{"layers",nlohmann::json::array({{{"wavelength",60},{"amplitude",5}},{{"wavelength",18},{"amplitude",1.2}}})}};
    TerrainDefinition plain;plain.generator=std::make_shared<TerrainGenerator>(config,std::filesystem::path{});
    TerrainDefinition grass=plain;grass.baseSurfaceLayer=13;
    for(auto point:{glm::ivec2(-13,-13),glm::ivec2(0,0),glm::ivec2(12,12)})for(int size:{17,65,129}){
        const auto baseline=plain.generate(point.x,point.y,size),filled=grass.generate(point.x,point.y,size);const auto& data=*filled;
        require(data.heights==baseline->heights,"base texture changed elevations");require(data.colors==baseline->colors,"base texture changed vertex colors");
        require(data.isGenerated(),"uniform fill lost pristine generation state");require(data.surfaceMask==8192,"wrong grass mask");
        for(const auto& weights:data.surfaces){require(weights[13]==1.f,"grass coverage hole");for(int i=0;i<16;++i)if(i!=13)require(weights[i]==0.f,"unexpected material layer");}
        require(baseline->surfaceMask==0,"default-off world was changed");
    }
    auto detailed=grass.generate(0,0,1025);const auto& original=*detailed;auto edited=original;
    const auto pages=(original.surfaces.size()+255)/256;edited.surfaces[500][13]=.5f;edited.surfaces[500][0]=.5f;
    require(!edited.isGenerated(),"painted tile still marked pristine");require(original.isGenerated(),"editing touched original tile");
    require(edited.surfaces.sharedPages(original.surfaces)==pages-1,"one paint edit copied more than one weight page");
    require(original.surfaces[500][13]==1.f,"paint edit leaked into source");
    const auto coarse=original.resampled(65);require(coarse.surfaceMask==8192,"LOD lost grass mask");for(const auto& w:coarse.surfaces)require(w[13]==1.f,"LOD lost uniform coverage");
    TerrainDefinition fallback;fallback.baseSurfaceLayer=13;auto flat=fallback.generate(-4,7,35);require(flat->surfaceMask==8192&&flat->isGenerated(),"non-generator fallback lost fill");
    for(const auto& w:std::as_const(flat->surfaces))require(w[13]==1.f,"fallback coverage hole");
    TerrainData root(17);fallback.applyBaseSurface(root);require(root.surfaceMask==8192,"root mask missing");
    bool rejected=false;try{fallback.baseSurfaceLayer=16;fallback.applyBaseSurface(root);}catch(const std::invalid_argument&){rejected=true;}require(rejected,"out of range layer accepted");
    std::cout<<"PASS "<<checked<<" base-texture height/coverage/LOD/copy-on-write checks; no engine window\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
