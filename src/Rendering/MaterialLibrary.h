#pragma once
#include "Rendering/Material.h"
#include <lua.hpp>
#include <algorithm>
#include <cmath>
#include <chrono>
#include <fstream>
#include <iterator>
#include <memory>
#include <string_view>

namespace engine {
struct MaterialDefinition {
    MaterialSettings settings;
    glm::vec3 color{1};
    glm::vec2 surface{.25f,32};
};
// Lua 定义只保存 CPU 数据；模板和对象复制参数，不共享可变实例状态。
class MaterialLibrary final {
public:
    // Shared by material definitions and per-prefab overrides. Empty paths clear maps.
    static void readSettings(lua_State* L,const std::filesystem::path& assets,MaterialSettings& value) {
        const auto map=[&](const char* key,std::filesystem::path& output) {
            const auto previous=output.generic_u8string();
            const auto text=string(L,key,reinterpret_cast<const char*>(previous.c_str()));
            if(text.empty()){output.clear();return;}
            auto candidate=std::filesystem::absolute(assets/std::filesystem::u8path(text)).lexically_normal();
            if(!std::filesystem::is_regular_file(candidate)) throw std::runtime_error(std::string("Texture not found: ")+key+" = "+text);
            output=std::move(candidate);
        };
        map("texture",value.texture);map("normalTexture",value.normalTexture);
        map("metallicTexture",value.metallicTexture);map("roughnessTexture",value.roughnessTexture);
        map("aoTexture",value.aoTexture);map("emissiveTexture",value.emissiveTexture);
        value.metallic=number(L,"metallic",value.metallic,0,1);
        value.roughness=number(L,"roughness",value.roughness,0,1);
        value.clearcoat=number(L,"clearcoat",value.clearcoat,0,1);
        value.clearcoatRoughness=number(L,"clearcoatRoughness",value.clearcoatRoughness,0,1);
        value.normalScale=number(L,"normalScale",value.normalScale,0,4);
        value.aoStrength=number(L,"aoStrength",value.aoStrength,0,1);
        value.emissiveStrength=number(L,"emissiveStrength",value.emissiveStrength,0,1000);
        vector(L,"emissiveColor",&value.emissiveColor.x,3,0,1);
        value.clearcoatNormalScale=number(L,"clearcoatNormalScale",value.clearcoatNormalScale,0,4);
        value.opacity=number(L,"opacity",value.opacity,0,1);
        value.alphaCutoff=number(L,"alphaCutoff",value.alphaCutoff,0,1);
        value.sheenRoughness=number(L,"sheenRoughness",value.sheenRoughness,0,1);
        value.specularFactor=number(L,"specularFactor",value.specularFactor,0,1);
        value.anisotropy=number(L,"anisotropy",value.anisotropy,0,1);
        value.anisotropyRotation=number(L,"anisotropyRotation",value.anisotropyRotation,-10000,10000);
        value.iridescence=number(L,"iridescence",value.iridescence,0,1);
        value.iridescenceIor=number(L,"iridescenceIor",value.iridescenceIor,1,3);
        value.iridescenceThicknessMin=number(L,"iridescenceThicknessMin",value.iridescenceThicknessMin,0,10000);
        value.iridescenceThicknessMax=number(L,"iridescenceThicknessMax",value.iridescenceThicknessMax,0,10000);
        value.transmission=number(L,"transmission",value.transmission,0,1);
        value.ior=number(L,"ior",value.ior,1,3);
        value.thickness=number(L,"thickness",value.thickness,0,10000);
        value.attenuationDistance=number(L,"attenuationDistance",value.attenuationDistance,0,1000000000.0);
        value.dispersion=number(L,"dispersion",value.dispersion,0,10);
        value.diffuseTransmission=number(L,"diffuseTransmission",value.diffuseTransmission,0,1);
        value.retroreflection=number(L,"retroreflection",value.retroreflection,0,1);
        value.volumeScatter=number(L,"volumeScatter",value.volumeScatter,0,1);
        value.scatterAnisotropy=number(L,"scatterAnisotropy",value.scatterAnisotropy,-.9,.9);
        vector(L,"multiscatterColor",&value.multiscatterColor.x,3,0,1);
        vector(L,"sheenColor",&value.sheenColor.x,3,0,1);
        vector(L,"specularColor",&value.specularColor.x,3,0,1000);
        vector(L,"attenuationColor",&value.attenuationColor.x,3,0,1);
        vector(L,"diffuseTransmissionColor",&value.diffuseTransmissionColor.x,3,0,1);
        const auto mode=string(L,"alphaMode",value.alphaMode==1?"MASK":value.alphaMode==2?"BLEND":"OPAQUE");if(mode!="OPAQUE"&&mode!="MASK"&&mode!="BLEND")throw std::runtime_error("Invalid alphaMode");value.alphaMode=mode=="MASK"?1:mode=="BLEND"?2:0;
        lua_getfield(L,-1,"unlit");if(!lua_isnil(L,-1)){if(!lua_isboolean(L,-1))throw std::runtime_error("unlit must be boolean");value.unlit=lua_toboolean(L,-1)!=0;}lua_pop(L,1);
        lua_getfield(L,-1,"doubleSided");if(!lua_isnil(L,-1)){if(!lua_isboolean(L,-1))throw std::runtime_error("doubleSided must be boolean");value.doubleSided=lua_toboolean(L,-1)!=0;}lua_pop(L,1);
        for(std::size_t slot=6;slot<materialMapCount;++slot)map(materialMapNames[slot],value.extraTextures[slot-6]);
    }
    static const std::vector<MaterialDefinition>& all() { return definitions_; }
    static const MaterialDefinition* find(std::string_view name,const std::vector<MaterialDefinition>& values) {
        for(const auto& value:values) if(value.settings.id==name) return &value;
        return nullptr;
    }
    static const MaterialDefinition* find(std::string_view name) { return find(name,definitions_); }
    static void replace(std::vector<MaterialDefinition> values) { definitions_=std::move(values); }
    static std::vector<MaterialDefinition> read(const std::filesystem::path& path,const std::filesystem::path& assets) {
        std::ifstream file(path,std::ios::binary);
        if(!file) throw std::runtime_error("Cannot open material definitions: "+path.string());
        const std::string source{std::istreambuf_iterator<char>(file),std::istreambuf_iterator<char>()};
        std::unique_ptr<lua_State,decltype(&lua_close)> state(luaL_newstate(),lua_close);
        if(!state) throw std::runtime_error("Cannot create material Lua state.");
        auto* L=state.get();luaL_openlibs(L);
        if(luaL_loadbuffer(L,source.data(),source.size(),"Materials.lua")!=LUA_OK || lua_pcall(L,0,1,0)!=LUA_OK) {
            const char* message=lua_tostring(L,-1);
            throw std::runtime_error(message?message:"Material Lua error.");
        }
        if(!lua_istable(L,-1)) throw std::runtime_error("Materials.lua must return a table.");
        std::vector<MaterialDefinition> values;
        const auto count=lua_rawlen(L,-1);
        lua_pushnil(L);
        while(lua_next(L,-2)) {
            if(!lua_isinteger(L,-2)||lua_tointeger(L,-2)<1||static_cast<lua_Unsigned>(lua_tointeger(L,-2))>count)
                throw std::runtime_error("Materials.lua must return an ordered list.");
            lua_pop(L,1);
        }
        for(std::size_t index=1;index<=count;++index) {
            lua_rawgeti(L,-1,static_cast<lua_Integer>(index));
            if(!lua_istable(L,-1))throw std::runtime_error("Each material list entry must be a table.");
            MaterialDefinition entry;
            try {
                entry.settings.name=string(L,"name","");
                if(entry.settings.name.empty() || entry.settings.name.find('\0')!=std::string::npos || entry.settings.name.find("##")!=std::string::npos)
                    throw std::runtime_error("Invalid material name.");
                if(std::any_of(values.begin(),values.end(),[&](const auto& value){return value.settings.name==entry.settings.name;}))
                    throw std::runtime_error("Duplicate material name: "+entry.settings.name);
                entry.settings.id=string(L,"id","");
                if(entry.settings.id.empty() || entry.settings.id.find("##")!=std::string::npos)
                    throw std::runtime_error("Material requires a non-empty stable id.");
                if(find(entry.settings.id,values)) throw std::runtime_error("Duplicate material id: "+entry.settings.id);
                const auto shader=string(L,"shader","StandardLighting");
                // Lit remains a compatibility alias for existing Lua material definitions.
                if(shader!="StandardLighting" && shader!="Lit") throw std::runtime_error("Only the StandardLighting shader is currently supported.");
                readSettings(L,assets,entry.settings);
                vector(L,"color",&entry.color.x,3,0,1);
                vector(L,"tiling",&entry.settings.tiling.x,2,.001f,10000);
                entry.surface={number(L,"specular",.25f,0,1),number(L,"shininess",32,1,1024)};
                entry.settings.ambient=number(L,"ambient",.2f,0,2);
                entry.settings.diffuse=number(L,"diffuse",.8f,0,2);
            } catch(const std::exception& e) { throw std::runtime_error("Material "+entry.settings.name+": "+e.what()); }
            values.push_back(std::move(entry));lua_pop(L,1);
        }
        if(values.empty()) throw std::runtime_error("Materials.lua contains no materials.");
        return values;
    }
private:
    inline static std::vector<MaterialDefinition> definitions_;
    static std::string string(lua_State* L,const char* key,const char* fallback) {
        lua_getfield(L,-1,key);
        if(lua_isnil(L,-1)){lua_pop(L,1);return fallback;}
        if(lua_type(L,-1)!=LUA_TSTRING) throw std::runtime_error(std::string("Expected string: ")+key);
        std::size_t size=0;const char* text=lua_tolstring(L,-1,&size);std::string value(text,size);lua_pop(L,1);
        if(value.find('\0')!=std::string::npos) throw std::runtime_error("Invalid string.");
        return value;
    }
    static float number(lua_State* L,const char* key,float fallback,float low,float high) {
        lua_getfield(L,-1,key);
        if(lua_isnil(L,-1)){lua_pop(L,1);return fallback;}
        if(lua_type(L,-1)!=LUA_TNUMBER) throw std::runtime_error(std::string("Expected number: ")+key);
        const auto value=lua_tonumber(L,-1);lua_pop(L,1);
        if(!std::isfinite(value)||value<low||value>high) throw std::runtime_error(std::string("Out of range: ")+key);
        return static_cast<float>(value);
    }
    static void vector(lua_State* L,const char* key,float* output,int count,float low,float high) {
        lua_getfield(L,-1,key);
        if(!lua_isnil(L,-1)) {
            if(!lua_istable(L,-1)||lua_rawlen(L,-1)!=count) throw std::runtime_error(std::string("Invalid vector: ")+key);
            for(int i=0;i<count;++i) {
                lua_rawgeti(L,-1,i+1);
                if(lua_type(L,-1)!=LUA_TNUMBER) throw std::runtime_error("Expected vector number.");
                const auto value=lua_tonumber(L,-1);lua_pop(L,1);
                if(!std::isfinite(value)||value<low||value>high) throw std::runtime_error("Vector component out of range.");
                output[i]=static_cast<float>(value);
            }
        }
        lua_pop(L,1);
    }
};
// GPU 资源由渲染器拥有和释放，同一贴图在同一渲染器中只加载一次。
class MaterialTextures final {
public:
    static float animationSeconds(){return std::chrono::duration<float>(std::chrono::steady_clock::now()-animationStart_).count();}
    void clear(){textures_.clear();embedded_.clear();}
    ~MaterialTextures(){for(const auto& [key,id]:samplers_)gl::DeleteSamplers(1,&id);}
    void apply(Material& material,const MaterialSettings& settings,const glm::vec3& color,bool pbr=true) {
        if(!pbr&&material.usesPbr()) {
            for(const char* name:{"metallic","roughness","clearcoat","clearcoatRoughness","clearcoatNormalScale","sheenRoughness","specularFactor","anisotropy","anisotropyRotation","iridescence","iridescenceIor","iridescenceThicknessMin","iridescenceThicknessMax","transmission","ior","thickness","attenuationDistance","dispersion","diffuseTransmission","retroreflection","volumeScatter","scatterAnisotropy","multiscatterColor","sheenColor","specularColor","attenuationColor","diffuseTransmissionColor","metallicChannel","roughnessChannel"})material.clearUniform(name);
            for(std::size_t slot=2;slot<materialMapCount;++slot)if(slot!=4&&slot!=5) {
                material.clearTexture(materialMapNames[slot]);
                const auto index="["+std::to_string(slot)+"]";
                for(const char* prefix:{"hasMap","mapCoord","mapTransform","mapRotation"})material.clearUniform(std::string(prefix)+index);
            }
        }
        material.set("hasScatterDepth",false);
        material.set("jellySurface",pbr&&settings.useJelly());
        material.setLitPass(pbr&&settings.advanced(),pbr);
        const std::array<const std::filesystem::path*,6> paths={&settings.texture,&settings.normalTexture,&settings.metallicTexture,&settings.roughnessTexture,&settings.aoTexture,&settings.emissiveTexture};
        for(std::size_t slot=0;slot<(pbr?materialMapCount:6);++slot) {
            if(!pbr&&(slot==2||slot==3))continue;
            const auto& path=slot<6?*paths[slot]:settings.extraTextures[slot-6];
            const bool enabled=!path.empty()||bool(settings.images[slot]);
            material.set("hasMap["+std::to_string(slot)+"]",enabled);
            if(!enabled){material.clearTexture(materialMapNames[slot]);continue;}
            const auto unit=slot==0?0:slot<6?static_cast<unsigned>(slot+1):static_cast<unsigned>(slot+4);
            const auto& mapping=settings.mappings[slot];
            material.setTexture(materialMapNames[slot],settings.images[slot]?get(settings.images[slot]):get(path),unit,sampler(mapping));
            const auto index="["+std::to_string(slot)+"]";
            material.set("mapCoord"+index,mapping.uv);
            material.set("mapTransform"+index,glm::vec4(mapping.offset,mapping.scale));
            float rotation=mapping.rotation;
            if(mapping.animation&&!mapping.animation->times.empty()) {
                const auto& a=*mapping.animation;const float duration=a.times.back();
                const float t=duration>0?std::fmod(std::chrono::duration<float>(std::chrono::steady_clock::now()-animationStart_).count(),duration):0;
                const auto upper=std::upper_bound(a.times.begin(),a.times.end(),t);const auto next=std::min(static_cast<std::size_t>(upper-a.times.begin()),a.times.size()-1);const auto previous=next?next-1:0;
                const float delta=a.times[next]-a.times[previous];rotation=glm::mix(a.values[previous],a.values[next],delta>0?(t-a.times[previous])/delta:0.f);
            }
            material.set("mapRotation"+index,rotation);
        }
        material.set("hasBaseTexture",!settings.texture.empty()||bool(settings.images[0]));
        material.set("hasNormalTexture",!settings.normalTexture.empty()||bool(settings.images[1]));
        material.set("hasMetallicTexture",pbr&&(!settings.metallicTexture.empty()||bool(settings.images[2])));
        material.set("hasRoughnessTexture",pbr&&(!settings.roughnessTexture.empty()||bool(settings.images[3])));
        material.set("hasAoTexture",!settings.aoTexture.empty()||bool(settings.images[4]));
        material.set("hasEmissiveTexture",!settings.emissiveTexture.empty()||bool(settings.images[5]));

        material.set("materialColor",color);
        material.set("ambientStrength",settings.ambient);material.set("diffuseStrength",settings.diffuse);
        material.set("normalScale",settings.normalScale);material.set("aoStrength",settings.aoStrength);
        material.set("emissiveColor",settings.emissiveColor);material.set("emissiveStrength",settings.emissiveStrength);
        material.set("opacity",settings.opacity);material.set("alphaCutoff",settings.alphaCutoff);
        material.set("alphaMode",settings.alphaMode);material.set("unlit",settings.unlit);
        if(!pbr)return;
        material.set("metallicChannel",settings.metallicChannel);material.set("roughnessChannel",settings.roughnessChannel);
        material.set("metallic",settings.metallic);material.set("roughness",settings.roughness);
        material.set("clearcoat",settings.clearcoat);material.set("clearcoatRoughness",settings.clearcoatRoughness);
        material.set("clearcoatNormalScale",settings.clearcoatNormalScale);
        material.set("sheenRoughness",settings.sheenRoughness);
        material.set("specularFactor",settings.specularFactor);
        material.set("anisotropy",settings.anisotropy);
        material.set("anisotropyRotation",settings.anisotropyRotation);
        material.set("iridescence",settings.iridescence);
        material.set("iridescenceIor",settings.iridescenceIor);
        material.set("iridescenceThicknessMin",settings.iridescenceThicknessMin);
        material.set("iridescenceThicknessMax",settings.iridescenceThicknessMax);
        material.set("transmission",settings.transmission);
        material.set("ior",settings.ior);
        material.set("thickness",settings.thickness);
        material.set("attenuationDistance",settings.attenuationDistance);
        material.set("dispersion",settings.dispersion);
        material.set("diffuseTransmission",settings.diffuseTransmission);
        material.set("retroreflection",settings.retroreflection);
        material.set("volumeScatter",settings.volumeScatter);
        material.set("scatterAnisotropy",settings.scatterAnisotropy);
        material.set("multiscatterColor",settings.multiscatterColor);
        material.set("sheenColor",settings.sheenColor);
        material.set("specularColor",settings.specularColor);
        material.set("attenuationColor",settings.attenuationColor);
        material.set("diffuseTransmissionColor",settings.diffuseTransmissionColor);
    }
    void applyShadow(Material& material,const MaterialSettings& settings) {
        material.set("alphaMode",settings.alphaMode);
        if(settings.alphaMode!=1)return;
        material.set("opacity",settings.opacity);material.set("alphaCutoff",settings.alphaCutoff);
        const bool textured=!settings.texture.empty()||bool(settings.images[0]);
        material.set("hasBaseTexture",textured);
        if(!textured){material.clearTexture("baseTexture");return;}
        const auto& mapping=settings.mappings[0];
        material.setTexture("baseTexture",settings.images[0]?get(settings.images[0]):get(settings.texture),0,sampler(mapping));
        material.set("mapCoord[0]",mapping.uv);
        material.set("mapTransform[0]",glm::vec4(mapping.offset,mapping.scale));
        float rotation=mapping.rotation;
        if(mapping.animation&&!mapping.animation->times.empty()) {
            const auto& a=*mapping.animation;const float duration=a.times.back();
            const float t=duration>0?std::fmod(animationSeconds(),duration):0;
            const auto upper=std::upper_bound(a.times.begin(),a.times.end(),t);
            const auto next=std::min(static_cast<std::size_t>(upper-a.times.begin()),a.times.size()-1),previous=next?next-1:0;
            const float delta=a.times[next]-a.times[previous];rotation=glm::mix(a.values[previous],a.values[next],delta>0?(t-a.times[previous])/delta:0.f);
        }
        material.set("mapRotation[0]",rotation);
    }
    const Texture& get(const std::shared_ptr<const std::vector<std::uint8_t>>& data) {
        auto it=embedded_.find(data);if(it!=embedded_.end())return *it->second;
        auto texture=std::make_unique<Texture>(std::span<const std::uint8_t>(*data));auto* result=texture.get();embedded_.emplace(data,std::move(texture));return *result;
    }
    const Texture& get(const std::filesystem::path& path) {
        auto it=textures_.find(path);
        if(it!=textures_.end()) return *it->second;
        auto texture=std::make_unique<Texture>(path);
        auto* result=texture.get();textures_.emplace(path,std::move(texture));return *result;
    }
private:
    inline static const std::chrono::steady_clock::time_point animationStart_=std::chrono::steady_clock::now();
    std::map<std::array<int,5>,GLuint> samplers_;
    GLuint sampler(const MaterialMapping& mapping) {
        const bool eligible=mapping.magFilter==GL_LINEAR&&(mapping.minFilter==0x2701||mapping.minFilter==0x2703);
        const std::array<int,5> key={mapping.wrapS,mapping.wrapT,mapping.minFilter,mapping.magFilter,eligible?TextureFiltering::effective():1};
        if(auto it=samplers_.find(key);it!=samplers_.end())return it->second;
        GLuint id=0;gl::GenSamplers(1,&id);gl::SamplerParameteri(id,GL_TEXTURE_WRAP_S,key[0]);gl::SamplerParameteri(id,GL_TEXTURE_WRAP_T,key[1]);gl::SamplerParameteri(id,GL_TEXTURE_MIN_FILTER,key[2]);gl::SamplerParameteri(id,GL_TEXTURE_MAG_FILTER,key[3]);TextureFiltering::applySampler(id,eligible);samplers_.emplace(key,id);return id;
    }
    std::map<std::filesystem::path,std::unique_ptr<Texture>> textures_;
    std::map<std::shared_ptr<const std::vector<std::uint8_t>>,std::unique_ptr<Texture>,std::owner_less<std::shared_ptr<const std::vector<std::uint8_t>>>> embedded_;
};
} // namespace engine
