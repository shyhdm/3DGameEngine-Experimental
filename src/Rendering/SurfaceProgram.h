#pragma once
#include <array>
#include <string>
#include <string_view>
#include <stdexcept>

namespace engine {
// Program identities are independent of texture handles, instance values and display names.
// A glTF combination has a distinct program, shared only with the same extension set.
struct SurfaceProgram {
    enum Effect : unsigned {
        Coat=1, Velvet=2, Specular=4, Brushed=8, Film=16, Glass=32,
        Translucent=64, Retro=128, Scatter=256, Refraction=512,
        Diamond=1024,Jelly=2048,Unlit=4096,Bubble=8192,
        Silk=16384,Cotton=32768,Denim=65536,Leather=131072
    };
    static constexpr unsigned fabricMask=Silk|Cotton|Denim|Leather;
    static constexpr unsigned layers(unsigned program){
        if(program==Silk)return Brushed;
        if(program==Cotton||program==Denim)return Velvet;
        return program==Leather?0u:program;
    }
    static constexpr unsigned layerMask=Coat|Velvet|Specular|Brushed|Film|Glass|Translucent|Retro|Scatter|Refraction;
    struct Module { Effect bit; const char* name; const char* define; };
    inline static constexpr Module modules[]={
        {Coat,"Clearcoat","COAT"},{Velvet,"Sheen","SHEEN"},{Specular,"Specular","SPECULAR"},
        {Brushed,"Anisotropy","ANISOTROPY"},{Film,"Iridescence","FILM"},
        {Glass,"Glass","GLASS"},{Translucent,"DiffuseTransmission","DIFFUSE"},
        {Retro,"Retroreflection","RETRO"},{Scatter,"Volume","VOLUME"},{Refraction,"IOR","IOR"},
        {Diamond,"Diamond","DIAMOND"},{Jelly,"Jelly","JELLY"},{Bubble,"Bubble","BUBBLE"},{Unlit,"Unlit","UNLIT"},
        {Silk,"Silk","SILK"},{Cotton,"Cotton","COTTON"},{Denim,"Denim","DENIM"},{Leather,"Leather","LEATHER"}
    };
    // Prewarm only observed built-ins. Other glTF combinations jump the queue on demand.
    inline static constexpr unsigned common[]={
        Diamond,Jelly,Bubble,Silk,Cotton,Denim,Leather,Coat|Specular|Refraction,Velvet|Translucent,Glass,Coat,Velvet,
        Film,Film|Glass,Film|Refraction,Brushed,Coat|Brushed,Glass|Translucent|Scatter,
        Translucent,Retro,Scatter,Specular,Unlit
    };
    static unsigned parse(std::string_view name){
        if(name=="PBR"||name=="StandardLighting"||name=="Lit")return 0;
        for(auto module:modules)if(name==module.name)return module.bit;
        throw std::runtime_error("Unknown material shader: "+std::string(name));
    }
    static std::string pass(unsigned mask){
        std::string result="PASS_SURFACE";
        for(auto module:modules)if(mask&module.bit){result+="_";result+=module.define;}
        return result;
    }
    static std::string defines(unsigned mask){
        std::string result="#define ENGINE_SURFACE\n";
        if(mask&fabricMask){
            result+="#define SURFACE_FABRIC\n";
            mask|=layers(mask);
        }
        for(auto module:modules)if(mask&module.bit)
            result+="#define SURFACE_"+std::string(module.define)+"\n";
        return result;
    }
};
} // namespace engine
