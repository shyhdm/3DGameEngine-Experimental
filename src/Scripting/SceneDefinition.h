#pragma once
#include "Editor/SceneDataFiles.h"
#include <lua.hpp>
#include <nlohmann/json.hpp>
#include <map>
#include <set>
namespace engine {
// Data-only prefab construction. Uses the same validated scene operations as editor scripts.
class SceneDefinition {
    using Json=nlohmann::json;
    static void push(lua_State* L,const Json& value,const std::filesystem::path& directory,const std::map<std::string,lua_Integer>& objects){
        if(value.is_object()){
            if(value.contains("$object")){const auto key=value.at("$object").get<std::string>();if(key=="camera"||key=="light"){lua_getglobal(L,"scene");lua_getfield(L,-1,key.c_str());lua_remove(L,-2);if(lua_pcall(L,0,1,0))throw std::runtime_error(lua_tostring(L,-1));}else lua_pushinteger(L,objects.at(key));return;}
            if(value.contains("$data")){const auto file=directory/LuaPaths::path(value.at("$data").get<std::string>());SceneDataFiles::check(file,directory);const auto text=LuaPaths::utf8(file);lua_pushlstring(L,text.data(),text.size());return;}
            if(value.contains("$height")){lua_getglobal(L,"scene");lua_getfield(L,-1,"terrain_height");lua_remove(L,-2);const auto& args=value.at("$height");for(const auto& a:args)push(L,a,directory,objects);if(lua_pcall(L,int(args.size()),1,0))throw std::runtime_error(lua_tostring(L,-1));return;}
            if(value.contains("$add")){const auto& args=value.at("$add");if(args.size()!=2)throw std::runtime_error("Invalid scene height expression");push(L,args[0],directory,objects);push(L,args[1],directory,objects);if(!lua_isnumber(L,-1)||!lua_isnumber(L,-2))throw std::runtime_error("Invalid scene numeric expression");const auto sum=lua_tonumber(L,-1)+lua_tonumber(L,-2);lua_pop(L,2);lua_pushnumber(L,sum);return;}
            lua_newtable(L);for(auto it=value.begin();it!=value.end();++it){push(L,it.value(),directory,objects);lua_setfield(L,-2,it.key().c_str());}
        }else if(value.is_array()){lua_newtable(L);for(std::size_t i=0;i<value.size();++i){push(L,value[i],directory,objects);lua_rawseti(L,-2,i+1);}}
        else if(value.is_string()){const auto text=value.get<std::string>();lua_pushlstring(L,text.data(),text.size());}
        else if(value.is_boolean())lua_pushboolean(L,value.get<bool>());else if(value.is_number_integer())lua_pushinteger(L,value.get<lua_Integer>());else if(value.is_number())lua_pushnumber(L,value.get<double>());else lua_pushnil(L);
    }
public:
    static void apply(lua_State* L,const Json& document,const std::filesystem::path& directory){
        if(document.at("format")!="scene-definition"||document.at("version")!=1||!document.at("construction").is_array())throw std::runtime_error("Unsupported scene definition");
        static const std::set<std::string> allowed{"spawn","spawn_soft","set_name","set_scale","set_static","set_material","set_rotation","set_position","set_physics","set_camera","set_light","set_active_camera","set_active_light","set_instance_id","set_multi_selection_disabled","set_terrain","create_player","create_camera","create_light","create_point_light","create_spot_light","create_box_collider","remove_point_lights"};
        std::map<std::string,lua_Integer> objects;
        for(const auto& record:document.at("construction")){
            const auto call=record.at("call").get<std::string>();if(!allowed.contains(call)||!record.at("args").is_array())throw std::runtime_error("Invalid scene construction operation: "+call);
            const int top=lua_gettop(L);lua_getglobal(L,"scene");lua_getfield(L,-1,call.c_str());lua_remove(L,-2);for(const auto& arg:record.at("args"))push(L,arg,directory,objects);
            if(lua_pcall(L,int(record.at("args").size()),LUA_MULTRET,0))throw std::runtime_error(lua_tostring(L,-1));
            if(lua_gettop(L)<=top||lua_isnil(L,top+1)||(lua_isboolean(L,top+1)&&!lua_toboolean(L,top+1))){const char* error=lua_gettop(L)>top+1?lua_tostring(L,top+2):nullptr;throw std::runtime_error(error?error:"Scene construction failed: "+call);}
            if(record.contains("result")){const auto key=record.at("result").get<std::string>();if(!lua_isinteger(L,top+1)||!objects.emplace(key,lua_tointeger(L,top+1)).second)throw std::runtime_error("Invalid or duplicate scene object reference");}lua_settop(L,top);
        }
    }
};
}
