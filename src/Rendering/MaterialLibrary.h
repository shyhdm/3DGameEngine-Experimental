#pragma once
#include "Rendering/Material.h"
#include <lua.hpp>
#include <algorithm>
#include <cmath>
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
        value.normalScale=number(L,"normalScale",value.normalScale,0,4);
        value.aoStrength=number(L,"aoStrength",value.aoStrength,0,1);
        value.emissiveStrength=number(L,"emissiveStrength",value.emissiveStrength,0,1000);
        vector(L,"emissiveColor",&value.emissiveColor.x,3,0,1);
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
        lua_pushnil(L);
        while(lua_next(L,-2)) {
            if(lua_type(L,-2)!=LUA_TSTRING || !lua_istable(L,-1)) throw std::runtime_error("Materials must be named tables.");
            MaterialDefinition entry;
            std::size_t size=0;const char* key=lua_tolstring(L,-2,&size);entry.settings.name.assign(key,size);
            try {
                if(entry.settings.name.empty() || entry.settings.name.find('\0')!=std::string::npos || entry.settings.name.find("##")!=std::string::npos)
                    throw std::runtime_error("Invalid material name.");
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
        std::sort(values.begin(),values.end(),[](const auto& a,const auto& b){return a.settings.name<b.settings.name;});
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
    void apply(Material& material,const MaterialSettings& settings,const glm::vec3& color) {
        const auto map=[&](const char* sampler,const char* enabled,const std::filesystem::path& path,unsigned unit,std::size_t slot) {
            material.set(enabled,!path.empty()||bool(settings.images[slot]));
            if(settings.images[slot]) material.setTexture(sampler,get(settings.images[slot]),unit);
            else if(path.empty()) material.clearTexture(sampler);
            else material.setTexture(sampler,get(path),unit);
        };
        map("baseTexture","hasBaseTexture",settings.texture,0,0);
        map("normalTexture","hasNormalTexture",settings.normalTexture,2,1);
        map("metallicTexture","hasMetallicTexture",settings.metallicTexture,3,2);
        map("roughnessTexture","hasRoughnessTexture",settings.roughnessTexture,4,3);
        map("aoTexture","hasAoTexture",settings.aoTexture,5,4);
        map("emissiveTexture","hasEmissiveTexture",settings.emissiveTexture,6,5);
        material.set("metallicChannel",settings.metallicChannel);material.set("roughnessChannel",settings.roughnessChannel);
        material.set("materialColor",color);
        material.set("metallic",settings.metallic);material.set("roughness",settings.roughness);
        material.set("ambientStrength",settings.ambient);material.set("diffuseStrength",settings.diffuse);
        material.set("normalScale",settings.normalScale);material.set("aoStrength",settings.aoStrength);
        material.set("emissiveColor",settings.emissiveColor);material.set("emissiveStrength",settings.emissiveStrength);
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
    std::map<std::filesystem::path,std::unique_ptr<Texture>> textures_;
    std::map<std::shared_ptr<const std::vector<std::uint8_t>>,std::unique_ptr<Texture>,std::owner_less<std::shared_ptr<const std::vector<std::uint8_t>>>> embedded_;
};
} // namespace engine
