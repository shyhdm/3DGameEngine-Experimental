#pragma once
#include <filesystem>
#include <nlohmann/json.hpp>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace engine {
enum class SceneGroup { Standard, Test };
inline const char* sceneGroupName(SceneGroup group) noexcept {
    return group==SceneGroup::Test?"Test":"Standard";
}
// Read a literal Lua header assignment without executing scene content.
inline SceneGroup readSceneGroup(const std::filesystem::path& path) {
    std::ifstream file(path,std::ios::binary);
    if(!file)throw std::runtime_error("Cannot open scene metadata: "+path.string());
    if(path.extension()==".json"){const auto group=nlohmann::json::parse(file).value("sceneGroup",std::string("Test"));if(group=="Test")return SceneGroup::Test;if(group=="Standard")return SceneGroup::Standard;throw std::runtime_error("Invalid scene group");}
    constexpr std::string_view field="scene_group";
    SceneGroup group=SceneGroup::Test;bool declared=false,first=true;
    const auto trim=[](std::string_view s){
        const auto begin=s.find_first_not_of(" \t\r");
        if(begin==s.npos)return std::string_view{};
        return s.substr(begin,s.find_last_not_of(" \t\r")-begin+1);
    };
    for(std::string line;std::getline(file,line);){
        std::string_view text=line;
        if(first&&text.starts_with("\xEF\xBB\xBF"))text.remove_prefix(3);
        first=false;text=trim(text);
        if(text.empty())continue;
        if(text.starts_with("--["))break; // Do not interpret a Lua long comment as metadata.
        if(text.starts_with("--"))continue;
        if(!text.starts_with(field))break;
        text.remove_prefix(field.size());
        if(!text.empty()&&text.front()!=' '&&text.front()!='\t'&&text.front()!='=')break;
        if(declared)throw std::runtime_error("Duplicate scene group: "+path.string());
        declared=true;text=trim(text);
        const auto invalid=[&]{throw std::runtime_error("Expected scene_group = \"Test\" or \"Standard\" at scene top: "+path.string());};
        if(text.empty()||text.front()!='=')invalid();
        text=trim(text.substr(1));
        if(text.empty()||(text.front()!='\"'&&text.front()!='\''))invalid();
        const char quote=text.front();text.remove_prefix(1);
        const auto end=text.find(quote);if(end==text.npos)invalid();
        const auto value=text.substr(0,end);auto tail=trim(text.substr(end+1));
        if(tail.starts_with(';'))tail=trim(tail.substr(1));
        if(!tail.empty()&&!tail.starts_with("--"))invalid();
        if(value=="Test")group=SceneGroup::Test;
        else if(value=="Standard")group=SceneGroup::Standard;
        else throw std::runtime_error("Scene group must be Standard or Test: "+path.string());
    }
    return group;
}
}
