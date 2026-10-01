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
    static const std::vector<MaterialDefinition>& all() { return definitions_; }
    static const MaterialDefinition* find(std::string_view name,const std::vector<MaterialDefinition>& values) {
        for(const auto& value:values) if(value.settings.name==name) return &value;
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
                if(string(L,"shader","Lit")!="Lit") throw std::runtime_error("Only the Lit shader is currently supported.");
                auto texture=string(L,"texture","");
                if(!texture.empty()) {
                    entry.settings.texture=std::filesystem::absolute(assets/std::filesystem::u8path(texture)).lexically_normal();
                    if(!std::filesystem::is_regular_file(entry.settings.texture)) throw std::runtime_error("Texture not found: "+texture);
                }
                vector(L,"color",&entry.color.x,3,0,1);
                vector(L,"tiling",&entry.settings.tiling.x,2,.001f,10000);
                entry.surface={number(L,"specular",.25f,0,1),number(L,"shininess",32,1,1024)};
                entry.settings.metallic=number(L,"metallic",0,0,1);
                entry.settings.roughness=number(L,"roughness",.3f,.08f,1);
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
    const Texture& get(const std::filesystem::path& path) {
        auto it=textures_.find(path);
        if(it!=textures_.end()) return *it->second;
        auto texture=std::make_unique<Texture>(path);
        auto* result=texture.get();textures_.emplace(path,std::move(texture));return *result;
    }
private:
    std::map<std::filesystem::path,std::unique_ptr<Texture>> textures_;
};
} // namespace engine
