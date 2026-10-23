#pragma once
#include "Scripting/LuaGameConfig.h"
namespace engine {
// CPU-only registry adapter: production file catalog and ImGui panel remain unchanged.
class SceneManager {
    std::vector<std::string> names_;std::map<std::string,SceneGroup> groups_;std::string current_;
public:
    void load(const std::filesystem::path& config,const std::string& current){names_.clear();groups_.clear();for(const auto& e:LuaGameConfig::load(config).scenes){names_.push_back(e.name);groups_[e.name]=e.group;}current_=current;}
    std::vector<std::string> names()const{return names_;}
    SceneGroup group(const std::string& n)const{return groups_.at(n);}
    const std::string& currentName()const{return current_;}
    void requestSwitch(const std::string& n,bool){current_=n;}
};
}
