#pragma once
#include <lua.hpp>
#include "Scripting/LuaPaths.h"
#include "Scene/SceneGroup.h"
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace engine {
// Game-specific scene registration lives in Lua; the engine only reads the schema.
struct LuaGameConfig {
    struct Entry { std::string name; std::filesystem::path script; SceneGroup group=SceneGroup::Test; };
    std::string startup;
    std::vector<Entry> scenes;
    static LuaGameConfig load(const std::filesystem::path& path) {
        std::ifstream file(path,std::ios::binary);
        if(!file)throw std::runtime_error("Cannot open game configuration: "+path.string());
        const std::string source{std::istreambuf_iterator<char>(file),{}};
        std::unique_ptr<lua_State,decltype(&lua_close)> state(luaL_newstate(),lua_close);
        if(!state)throw std::runtime_error("Cannot create game configuration Lua state.");
        auto* L=state.get();luaL_openlibs(L);LuaPaths::configure(L,path);
        const auto chunk="@"+LuaPaths::utf8(path);
        if(luaL_loadbuffer(L,source.data(),source.size(),chunk.c_str())!=LUA_OK||lua_pcall(L,0,1,0)!=LUA_OK)
            throw std::runtime_error(lua_isstring(L,-1)?lua_tostring(L,-1):"Game configuration failed.");
        if(!lua_istable(L,-1))throw std::runtime_error("Game configuration must return a table.");
        const auto stringField=[L](const char* name,bool allowEmpty=false){
            lua_getfield(L,-1,name);
            if(lua_type(L,-1)!=LUA_TSTRING)throw std::runtime_error(std::string("Expected game configuration string: ")+name);
            std::string value=lua_tostring(L,-1);lua_pop(L,1);
            if(value.empty()&&!allowEmpty)throw std::runtime_error(std::string("Empty game configuration string: ")+name);
            return value;
        };
        LuaGameConfig result;result.startup=stringField("startup",true);
        lua_getfield(L,-1,"scenes");
        if(!lua_istable(L,-1))throw std::runtime_error("Game configuration requires a scenes array.");
        std::set<std::string> names;
        const auto count=lua_rawlen(L,-1);
        for(std::size_t i=1;i<=count;++i){
            lua_rawgeti(L,-1,static_cast<lua_Integer>(i));
            if(!lua_istable(L,-1))throw std::runtime_error("Each scene entry must be a table.");
            auto name=stringField("name");lua_getfield(L,-1,"file");const bool dataFile=lua_type(L,-1)==LUA_TSTRING;lua_pop(L,1);const auto relative=LuaPaths::path(stringField(dataFile?"file":"script"));
            if(relative.is_absolute()||relative.has_root_name()||(relative.extension()!=".lua"&&relative.extension()!=".json"))
                throw std::runtime_error("Scene entries must be relative .json or .lua paths.");
            for(const auto& part:relative)if(part=="..")throw std::runtime_error("Scene script cannot leave the scripts directory.");
            auto script=LuaPaths::scripts(path)/relative;
            if(!std::filesystem::is_regular_file(script))throw std::runtime_error("Scene script not found: "+script.string());
            if(!names.insert(name).second)throw std::runtime_error("Duplicate scene name: "+name);
            const auto group=readSceneGroup(script);
            result.scenes.push_back({std::move(name),std::move(script),group});lua_pop(L,1);
        }
        if(result.scenes.empty()?!result.startup.empty():!names.contains(result.startup))throw std::runtime_error("Startup scene is not registered: "+result.startup);
        return result;
    }
};
}
