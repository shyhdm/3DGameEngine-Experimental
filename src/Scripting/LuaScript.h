#pragma once
#include "Scene/Scene.h"
#include <lua.hpp>
#include <fstream>
#include <iterator>
#include <memory>

namespace engine {
class LuaScript final {
public:
    explicit LuaScript(Scene& scene):scene_(scene) {}
    ~LuaScript() { stop(); }
    LuaScript(const LuaScript&)=delete;
    LuaScript& operator=(const LuaScript&)=delete;
    void stop() noexcept { if(state_) lua_close(state_); state_=nullptr; running_=false; }
    const std::string& error() const noexcept { return error_; }
    bool load(const std::filesystem::path& path) {
        stop(); error_.clear();
        std::ifstream file(path,std::ios::binary);
        if(!file) { error_="Cannot open Lua script."; return false; }
        const std::string source{std::istreambuf_iterator<char>(file),std::istreambuf_iterator<char>()};
        state_=luaL_newstate();
        if(!state_) { error_="Cannot create Lua state."; return false; }
        luaL_openlibs(state_);
        lua_newtable(state_);
        bind("spawn",spawn); bind("destroy",destroy); bind("position",position); bind("set_velocity",velocity);
        lua_setglobal(state_,"scene");
        if(luaL_loadbuffer(state_,source.data(),source.size(),"game")!=LUA_OK || lua_pcall(state_,0,0,0)!=LUA_OK) return fail();
        running_=true;
        call("on_start",0,false);
        return running_;
    }
    void update(float dt) { if(running_) call("on_update",dt,true); }
private:
    Scene& scene_;
    lua_State* state_=nullptr;
    bool running_=false;
    std::string error_;
    void bind(const char* name,lua_CFunction fn) {
        lua_pushlightuserdata(state_,this); lua_pushcclosure(state_,fn,1); lua_setfield(state_,-2,name);
    }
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
    static Scene& scene(lua_State* L) { return static_cast<LuaScript*>(lua_touserdata(L,lua_upvalueindex(1)))->scene_; }
    static Object::Id id(lua_State* L) { return static_cast<Object::Id>(luaL_checkinteger(L,1)); }
    static glm::vec3 vector(lua_State* L,int first) {
        return {static_cast<float>(luaL_checknumber(L,first)),static_cast<float>(luaL_checknumber(L,first+1)),static_cast<float>(luaL_checknumber(L,first+2))};
    }
    // No C++ exception may cross the Lua C boundary; errors return nil/false + message.
    static int spawn(lua_State* L) {
        const char* name=luaL_checkstring(L,1);
        const auto p=vector(L,2);
        const float size=static_cast<float>(luaL_optnumber(L,5,1));
        try {
            if(auto* object=scene(L).spawnPrefab(name,p,size)) { lua_pushinteger(L,static_cast<lua_Integer>(object->id())); return 1; }
            lua_pushnil(L); lua_pushliteral(L,"Unknown prefab or unsupported scene.");
        } catch(const std::exception& e) { lua_pushnil(L); lua_pushstring(L,e.what()); }
        return 2;
    }
    static int destroy(lua_State* L) {
        const auto value=id(L);
        try { lua_pushboolean(L,scene(L).destroyObject(value)); return 1; }
        catch(const std::exception& e) { lua_pushboolean(L,false); lua_pushstring(L,e.what()); return 2; }
    }
    static int position(lua_State* L) {
        auto* object=scene(L).findObject(id(L));
        if(!object || !object->body) { lua_pushnil(L); return 1; }
        const auto p=object->body->GetPosition();
        lua_pushnumber(L,p.x); lua_pushnumber(L,p.y); lua_pushnumber(L,p.z); return 3;
    }
    static int velocity(lua_State* L) {
        const auto value=id(L); const auto v=vector(L,2);
        auto* object=scene(L).findObject(value);
        if(!object || !object->body) { lua_pushboolean(L,false); lua_pushliteral(L,"Object is unavailable."); return 2; }
        try { object->body->SetVelocity(v); lua_pushboolean(L,true); return 1; }
        catch(const std::exception& e) { lua_pushboolean(L,false); lua_pushstring(L,e.what()); return 2; }
    }
};
} // namespace engine
