#pragma once
#include <filesystem>
#include "Editor/SceneDataFiles.h"
#include <nlohmann/json.hpp>
#include <fstream>
#include <string>
#include <iterator>
#include <set>
#include <vector>
#include <stdexcept>
#include <lua.hpp>
#ifdef _WIN32
#include <windows.h>
#endif

namespace engine {
// Rewrite only the editor-owned assignment. User functions remain byte-for-byte intact.
class SceneDocumentFile final {
public:
    static constexpr const char* begin="\n-- engine.scene-instances.begin\n";
    static constexpr const char* end="\n-- engine.scene-instances.end\n";
    static std::string read(const std::filesystem::path& path){std::ifstream in(path,std::ios::binary);if(!in)throw std::runtime_error("Cannot read scene Lua file.");return {std::istreambuf_iterator<char>(in),{}};}
    static std::string compose(std::string source,const std::string& json){
        const auto first=source.find(begin);if(first!=source.npos){const auto last=source.find(end,first);if(last==source.npos||source.find(begin,first+1)!=source.npos)throw std::runtime_error("Invalid scene instance data block.");source.erase(first,last+std::char_traits<char>::length(end)-first);}
        (void)json;
        return source+begin+"scene_instances = { version = 1, file = \"scene.json\" }"+end;
    }
    static std::string save(const std::filesystem::path& path,const std::string& expected,const std::string& json){
        const auto source=read(path);if(source!=expected)throw std::runtime_error("Scene Lua changed on disk. Reload or merge it before saving; the external edit was preserved.");
        const auto output=compose(source,json);auto* L=luaL_newstate();if(!L)throw std::runtime_error("Cannot validate scene Lua.");const int status=luaL_loadbuffer(L,output.data(),output.size(),"scene-save");const std::string error=status?lua_tostring(L,-1):"";lua_close(L);if(status)throw std::runtime_error(error);
        const auto folder=SceneDataFiles::folder(path),base=SceneDataFiles::root(path);
        SceneDataFiles::check(folder,base);std::filesystem::create_directories(base);
        const auto next=base/std::filesystem::u8path(".save-"+SceneDataFiles::unique()),backup=base/std::filesystem::u8path(".backup-"+SceneDataFiles::unique());
        const bool hadFolder=std::filesystem::exists(folder);
        std::vector<std::filesystem::path> changedFiles;
        const auto replace=[](const auto& from,const auto& to){
#ifdef _WIN32
            if(!MoveFileExW(from.c_str(),to.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))throw std::runtime_error("Cannot publish scene data file.");
#else
            std::filesystem::rename(from,to);
#endif
        };
        auto data=nlohmann::json::parse(json);
        // Large immutable arrays stay in compact CBOR resources; instance attributes remain readable JSON.
        const auto externalize=[&](auto&& self,nlohmann::json& value)->void{
            if(value.is_object()&&value.contains("ref")&&value.contains("value")){
                auto payload=std::move(value["value"]);value.erase("value");
                const auto file="resource-"+std::to_string(value.at("ref").get<std::size_t>())+".cbor";
                self(self,payload);const auto bytes=nlohmann::json::to_cbor(payload);SceneDataFiles::write(next/std::filesystem::u8path(file),std::string(reinterpret_cast<const char*>(bytes.data()),bytes.size()));value["file"]=file;
            }else if(value.is_object()||value.is_array())for(auto& child:value)self(self,child);
        };
        auto temporary=path;temporary+=L".scene-save.tmp";
        if(std::filesystem::exists(temporary))throw std::runtime_error("A scene save is already in progress.");
        try{
            std::set<std::filesystem::path> owned{"scene.json","settings-overrides.json"};
            const auto collect=[&](auto&& self,const nlohmann::json& value)->void{
                if(value.is_object()){
                    if(value.contains("ref")&&value.contains("file")){
                        const auto file=std::filesystem::u8path(value.at("file").get<std::string>());SceneDataFiles::check(folder/file,folder);owned.insert(file);
                    }
                    if(value.contains("terrainFile")){
                        const auto file=std::filesystem::u8path(value.at("terrainFile").get<std::string>());SceneDataFiles::check(folder/file,folder);owned.insert(file);
                        self(self,nlohmann::json::parse(read(folder/file)));
                    }
                }
                if(value.is_object()||value.is_array())for(const auto& child:value)self(self,child);
            };
            if(std::filesystem::is_regular_file(folder/"scene.json"))collect(collect,nlohmann::json::parse(read(folder/"scene.json")));
            // Preserve scene-owned source assets. Only generated instance data is replaced.
            if(std::filesystem::is_directory(folder))for(const auto& entry:std::filesystem::recursive_directory_iterator(folder)){
                SceneDataFiles::check(entry.path(),base);const auto relative=entry.path().lexically_relative(folder);
                if(owned.contains(relative))continue;
                const auto target=next/relative;SceneDataFiles::check(target,base);
                if(entry.is_regular_file()){std::filesystem::create_directories(target.parent_path());std::filesystem::copy_file(entry.path(),target);}
            }
            externalize(externalize,data);
            std::set<std::string> terrainIds;
            for(auto& object:data.at("objects"))if(object.contains("mesh")&&object["mesh"].is_object()){
                auto& mesh=object["mesh"];
                if(mesh.value("terrainEnabled",false)||(!mesh.value("terrainDefinition",nlohmann::json()).is_null())){
                    const auto id=object.at("persistentId").get<std::string>();
                    if(id.empty()||!terrainIds.insert(id).second)throw std::runtime_error("Duplicate or missing terrain instance ID.");
                    std::string key;for(unsigned char c:id){key+="0123456789abcdef"[c>>4];key+="0123456789abcdef"[c&15];}
                    const auto file="terrain-instance-"+key+".json";
                    nlohmann::json terrain={{"version",1},{"instanceId",id}};
                    for(const char* field:{"terrain","terrainDefinition"})if(mesh.contains(field)){terrain[field]=std::move(mesh[field]);mesh.erase(field);}
                    SceneDataFiles::write(next/file,terrain.dump(2));object["terrainFile"]=file;
                }
            }
            if(data.contains("renderOverrides")){
                const auto overrides=data.at("renderOverrides");data.erase("renderOverrides");
                if(!overrides.empty()){
                    SceneDataFiles::write(next/"settings-overrides.json",nlohmann::json({{"version",1},{"render",overrides}}).dump(2));data["settingsOverrides"]="settings-overrides.json";
                }
            }
            SceneDataFiles::write(next/"scene.json",data.dump(2));
            {std::ofstream file(temporary,std::ios::binary|std::ios::trunc);file.write(output.data(),std::streamsize(output.size()));file.flush();if(!file)throw std::runtime_error("Cannot write scene Lua; original file was preserved.");}
            if(read(path)!=expected)throw std::runtime_error("Scene Lua changed during save; original file was preserved.");
            // Keep the scene directory identity so editor directory watchers remain attached.
            std::filesystem::create_directories(folder);
            std::vector<std::filesystem::path> staged;
            for(const auto& entry:std::filesystem::recursive_directory_iterator(next))if(entry.is_regular_file())staged.push_back(entry.path().lexically_relative(next));
            const auto remember=[&](const auto& relative){
                const auto target=folder/relative;SceneDataFiles::check(target,base);
                if(std::filesystem::exists(target)){
                    std::filesystem::create_directories((backup/relative).parent_path());std::filesystem::copy_file(target,backup/relative);
                }
                changedFiles.push_back(relative);
            };
            for(const auto& relative:staged){
                const auto target=folder/relative;
                if(std::filesystem::is_regular_file(target)&&read(target)==read(next/relative))continue;
                remember(relative);std::filesystem::create_directories(target.parent_path());replace(next/relative,target);
            }
            for(const auto& relative:owned)if(std::filesystem::is_regular_file(folder/relative)&&std::find(staged.begin(),staged.end(),relative)==staged.end()){
                remember(relative);std::filesystem::remove(folder/relative);
            }
#ifdef _WIN32
            if(!MoveFileExW(temporary.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))throw std::runtime_error("Cannot replace scene Lua; original file was preserved.");
#else
            std::filesystem::rename(temporary,path);
#endif
        }catch(...){
            std::error_code ec;std::filesystem::remove(temporary,ec);
            for(auto it=changedFiles.rbegin();it!=changedFiles.rend();++it){
                const auto target=folder/ *it,original=backup/ *it;
                if(std::filesystem::exists(original))replace(original,target);else std::filesystem::remove(target,ec);
            }
            if(!hadFolder&&std::filesystem::exists(folder))SceneDataFiles::removeTree(folder,base);
            if(std::filesystem::exists(next))SceneDataFiles::removeTree(next,base);
            if(std::filesystem::exists(backup))SceneDataFiles::removeTree(backup,base);throw;
        }
        if(std::filesystem::exists(next))SceneDataFiles::removeTree(next,base);
        if(std::filesystem::exists(backup))SceneDataFiles::removeTree(backup,base);
        return output;
    }
};
}
