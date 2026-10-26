#pragma once
#include "Scene/Scene.h"
#include <filesystem>
#include <map>

namespace engine {
// Scene-local C++ files register installers using their own source directory.
// No scene names, resource paths or object business logic live in the engine.
class SpecialObjectProviders {
public:
    using Installer=void(*)(Scene&,const std::filesystem::path&);
    static bool add(const std::filesystem::path& source,Installer install) {
        providers().emplace(key(source.parent_path()),install);return true;
    }
    static void install(Scene& scene,const std::filesystem::path& directory) {
        const auto [begin,end]=providers().equal_range(key(directory));
        for(auto it=begin;it!=end;++it)it->second(scene,directory);
    }
private:
    static std::string key(const std::filesystem::path& directory){
        auto root=directory;while(!root.empty()&&root.filename()!="Scene"){const auto parent=root.parent_path();if(parent==root)break;root=parent;}
        const auto name=(root.filename()=="Scene"?directory.lexically_relative(root):directory.filename()).generic_u8string();return {reinterpret_cast<const char*>(name.data()),name.size()};
    }
    static std::multimap<std::string,Installer>& providers(){static std::multimap<std::string,Installer> value;return value;}
};
}
