#pragma once
#include "Scripting/SceneBindings.h"
#include "Editor/SceneArchive.h"
#include "Scripting/LuaPaths.h"
#include "Scripting/SceneDefinition.h"
#include <lua.hpp>
#include <fstream>
#include <iterator>
#include <memory>

namespace engine {
class LuaScript final {
public:
    explicit LuaScript(Scene& scene):bindings_(scene),scene_(scene) {}
    ~LuaScript() { stop(); }
    LuaScript(const LuaScript&)=delete;
    LuaScript& operator=(const LuaScript&)=delete;
    void stop() noexcept { if(state_) lua_close(state_); state_=nullptr; running_=false; bindings_.clearInput(); }
    void relocate(const std::filesystem::path& path){bindings_.setScriptPath(path);}
    const std::string& error() const noexcept { return error_; }
    bool load(const std::filesystem::path& path) {
        stop(); error_.clear();
        std::ifstream file(path,std::ios::binary);
        if(!file) { error_="Cannot open Lua script."; return false; }
        std::string source{std::istreambuf_iterator<char>(file),std::istreambuf_iterator<char>()};
        const bool document=path.extension()==".json";nlohmann::json data;
        if(document)try{data=nlohmann::json::parse(source);source.clear();if(data.contains("behavior")){if(data.at("behavior")!="main.lua")throw std::runtime_error("Scene behavior must be main.lua");source=SceneDataFiles::read(SceneDataFiles::home(path)/"main.lua");}}catch(const std::exception& e){error_=e.what();return false;}
        state_=luaL_newstate();
        if(!state_) { error_="Cannot create Lua state."; return false; }
        luaL_openlibs(state_);LuaPaths::configure(state_,path);
        bindings_.setScriptPath(path);bindings_.registerAll(state_);
        const std::string chunkName="@"+LuaPaths::utf8(path);
        if(luaL_loadbuffer(state_,source.data(),source.size(),chunkName.c_str())!=LUA_OK || lua_pcall(state_,0,0,0)!=LUA_OK) return fail();
        scene_.setRenderOverrides(nlohmann::json::object());
        SceneArchive::resetSurfaceDefaults();
        running_=true;
        if(!document)call("on_start",0,false);
        if(!running_)return false;
        try{
            SceneArchive::identify(scene_);
            if(document){
                const auto directory=SceneDataFiles::folder(path);SceneDataFiles::check(directory,SceneDataFiles::root(path));
                if(data.value("format",std::string{})=="scene-definition"){SceneDefinition::apply(state_,data,directory);SceneArchive::identify(scene_);}else SceneArchive::restore(scene_,data,directory);
                call("on_start",0,false);
            }else{
            lua_getglobal(state_,"scene_instances");
            if(!lua_isnil(state_,-1)){
                if(!lua_istable(state_,-1))throw std::runtime_error("scene_instances must be a table.");
                lua_getfield(state_,-1,"version");const bool version=lua_isinteger(state_,-1)&&lua_tointeger(state_,-1)==1;lua_pop(state_,1);
                lua_getfield(state_,-1,"file");if(!version||lua_type(state_,-1)!=LUA_TSTRING||std::string(lua_tostring(state_,-1))!="scene.json")throw std::runtime_error("Invalid scene instance data reference.");
                const auto directory=SceneDataFiles::folder(path);SceneDataFiles::check(directory,SceneDataFiles::root(path));
                SceneArchive::restore(scene_,nlohmann::json::parse(SceneDataFiles::read(directory/"scene.json")),directory);lua_pop(state_,1);
            }
            lua_pop(state_,1);
            }
            const auto settingsPath=SceneDataFiles::folder(path)/"settings-overrides.json";
            if(std::filesystem::exists(settingsPath)){
                SceneDataFiles::check(settingsPath,SceneDataFiles::root(path));const auto settings=nlohmann::json::parse(SceneDataFiles::read(settingsPath));
                if(settings.at("version")!=1)throw std::runtime_error("Unsupported scene settings version.");scene_.setRenderOverrides(settings.at("render"));
            }
        }catch(const std::exception& e){error_=e.what();running_=false;lua_settop(state_,0);}
        return running_;
    }
    std::vector<std::filesystem::path> dependencies()const {
        std::vector<std::filesystem::path> files;if(!state_)return files;auto* L=state_;const int top=lua_gettop(L);
        lua_getglobal(L,"package");lua_getfield(L,-1,"path");std::string search=lua_tostring(L,-1);lua_pop(L,1);lua_getfield(L,-1,"loaded");lua_pushnil(L);
        while(lua_next(L,-2)) {if(lua_type(L,-2)==LUA_TSTRING){const std::string name=lua_tostring(L,-2);lua_getglobal(L,"package");lua_getfield(L,-1,"searchpath");lua_pushlstring(L,name.data(),name.size());lua_pushlstring(L,search.data(),search.size());
            if(lua_pcall(L,2,1,0)==LUA_OK&&lua_isstring(L,-1))files.emplace_back(lua_tostring(L,-1));lua_pop(L,2);
        }lua_pop(L,1);}lua_settop(L,top);return files;
    }
    void setInput(const Input& input,bool mouseBlocked,bool keyboardBlocked=false) {
        bindings_.setInput(input,mouseBlocked,keyboardBlocked);
    }
    void input(float dt) { if(running_)call("on_input",dt,true); }
    void update(float dt) { if(running_) call("on_update",dt,true); }
private:
    SceneBindings bindings_;
    Scene& scene_;
    lua_State* state_=nullptr;
    bool running_=false;
    std::string error_;
    bool fail() {
        const char* text=lua_tostring(state_,-1);
        error_=text?text:"Lua error (non-string value).";
        lua_settop(state_,0); running_=false; return false;
    }
    void call(const char* name,float dt,bool hasDelta) {
        lua_getglobal(state_,name);
        if(lua_isnil(state_,-1)) { lua_pop(state_,1); return; }
        if(hasDelta) lua_pushnumber(state_,dt);
        if(lua_pcall(state_,hasDelta?1:0,0,0)!=LUA_OK) fail();
    }

};
} // namespace engine
