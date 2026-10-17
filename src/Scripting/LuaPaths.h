#pragma once
#include <filesystem>
#include <lua.hpp>
#include <string>

namespace engine {
struct LuaPaths {
    static std::filesystem::path scripts(const std::filesystem::path& file) {
        auto folder=std::filesystem::absolute(file).parent_path();
        for(auto candidate=folder;!candidate.empty();) {
            if(candidate.filename()=="Scripts")return candidate;
            const auto parent=candidate.parent_path();if(parent==candidate)break;candidate=parent;
        }
        return folder;
    }
    static void configure(lua_State* state,const std::filesystem::path& file) {
        const auto root=scripts(file);
        lua_getglobal(state,"package");lua_getfield(state,-1,"path");
        const char* previous=lua_tostring(state,-1);
        const auto paths=(root/"?.lua").generic_string()+";"+(root/"?"/"init.lua").generic_string()+";"+(std::filesystem::absolute(file).parent_path()/"?.lua").generic_string()+";"+(previous?previous:"");
        lua_pop(state,1);lua_pushlstring(state,paths.data(),paths.size());lua_setfield(state,-2,"path");lua_pop(state,1);
    }
};
}
