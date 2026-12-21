#pragma once
#include "Rendering/Material.h"
#include <string_view>

namespace engine {
struct MaterialShading {
    enum class Model { Unlit, Classic, Pbr, Jelly, Bubble, Diamond };
    Model model;
    unsigned effects;
    using M=MaterialSettings;

    static bool diamond(const M& m,bool soft){
        return m.diamond&&!soft&&!m.unlit&&m.alphaMode==0&&m.transmission>=.999f&&
            m.metallic<=.001f&&m.roughness<=.12f&&m.clearcoat<=.001f&&m.volumeScatter<=.001f&&
            m.ior>1&&!m.images[16]&&m.extraTextures[16-6].empty()&&!m.images[1]&&m.normalTexture.empty();
    }
    // Keep controls available at zero intensity, but only for the selected preset/variant.
    static MaterialShading resolve(const M& m,bool pbr,bool soft,const M* source){
        if(m.unlit)return {Model::Unlit,0};
        if(!pbr)return {Model::Classic,0};
        if(diamond(m,soft))return {Model::Diamond,0};
        if(m.useBubble())return {Model::Bubble,0};
        if(m.useJelly())return {Model::Jelly,0};
        unsigned active=m.effects();
        if(active&SurfaceProgram::fabricMask)return {Model::Pbr,active};
        if(source&&source->id==m.id)active|=source->effects();
        return {Model::Pbr,active};
    }
    std::string displayName()const{
        if(model!=Model::Pbr||!effects)return name();
        std::string title;
        for(auto module:SurfaceProgram::modules){
            if(!(effects&module.bit))continue;
            if(module.bit==M::Refraction&&(effects&M::Glass))continue;
            if(!title.empty())title+=" + ";
            title+=module.name;
        }
        return title;
    }
    const char* name()const{
        switch(model){
        case Model::Unlit:return "Unlit";
        case Model::Classic:return "Blinn-Phong";
        case Model::Bubble:return "Bubble";
        case Model::Jelly:return "Jelly";
        case Model::Diamond:return "Diamond";
        case Model::Pbr:break;
        }
        if(effects&SurfaceProgram::fabricMask)
            for(auto module:SurfaceProgram::modules)if(effects==module.bit)return module.name;
        if(effects&M::Scatter)return "Volume";
        if(effects&M::Glass)return "Glass";
        if(effects&M::Coat)return "Clearcoat";
        if(effects&M::Velvet)return "Sheen";
        if(effects&M::Brushed)return "Anisotropy";
        if(effects&M::Film)return "Iridescence";
        if(effects&M::Translucent)return "Diffuse Transmission";
        if(effects&M::Retro)return "Retroreflection";
        if(effects&M::Specular)return "Specular";
        return "PBR";
    }
};
} // namespace engine
