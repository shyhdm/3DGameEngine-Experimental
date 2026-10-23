#pragma once
#include "Scripting/LuaGameConfig.h"
#include "Editor/SceneDataFiles.h"
#include <map>
#include <set>
#include <sstream>

namespace engine {
// Source scripts are authoritative. Only owned deployment files may be removed.
class SceneScriptMirror {
    using Path=std::filesystem::path;
    Path source_,destination_;
    static std::string read(const Path& p){std::ifstream in(p,std::ios::binary);if(!in)throw std::runtime_error("Cannot read deployed scene script.");return {std::istreambuf_iterator<char>(in),{}};}
    static void write(const Path& p,const std::string& text){
        std::filesystem::create_directories(p.parent_path());
        if(std::filesystem::is_regular_file(p)&&read(p)==text)return;
        const auto temp=Path(p.wstring()+L".scene-mirror.tmp");
        if(std::filesystem::is_symlink(p)||std::filesystem::is_symlink(temp))throw std::runtime_error("Scene mirror cannot write through symbolic links.");
        std::ofstream out(temp,std::ios::binary|std::ios::trunc);
        if(!out||!out.write(text.data(),std::streamsize(text.size()))||!out.flush())throw std::runtime_error("Cannot synchronize deployed scene script.");out.close();
        // No running Lua state keeps a file handle open. Keep the original until the new bytes are ready.
        std::error_code ec;std::filesystem::rename(temp,p,ec);
        if(ec){std::filesystem::copy_file(temp,p,std::filesystem::copy_options::overwrite_existing);std::filesystem::remove(temp);}
    }
    static bool contained(const Path& p,const Path& root){const auto relative=p.lexically_relative(root);return !relative.empty()&&!relative.is_absolute()&&*relative.begin()!="..";}
    Path target(const Path& relative)const{
        if(relative.is_absolute()||relative.has_root_name()||relative.extension()!=".lua"||relative.begin()==relative.end()||*relative.begin()!="Scene")throw std::runtime_error("Invalid scene mirror manifest.");
        for(const auto& part:relative)if(part=="..")throw std::runtime_error("Invalid scene mirror path.");
        const auto p=destination_/relative;
        if(std::filesystem::is_symlink(p)||!contained(std::filesystem::weakly_canonical(p.parent_path()),destination_))throw std::runtime_error("Scene mirror cannot leave the deployment directory.");
        return p;
    }
public:
    SceneScriptMirror(const Path& source,const Path& destination):source_(std::filesystem::canonical(source)),destination_(std::filesystem::weakly_canonical(std::filesystem::absolute(destination))){}
    void sync(){
        if(source_==destination_||(std::filesystem::exists(destination_)&&std::filesystem::equivalent(source_,destination_)))return;
        std::map<Path,std::string> current;
        for(const auto& file:std::filesystem::recursive_directory_iterator(source_/"Scene"))
            if(file.is_regular_file()&&!file.is_symlink()&&file.path().extension()==".lua")current[file.path().lexically_relative(source_)]=read(file.path());
        std::filesystem::create_directories(destination_);
        const auto manifest=destination_/".scene-files.manifest";std::set<Path> owned;
        if(std::filesystem::is_regular_file(manifest)){
            std::istringstream lines(read(manifest));std::string line;
            while(std::getline(lines,line))if(!line.empty()){const auto relative=LuaPaths::path(line);target(relative);owned.insert(relative);}
        }else{
            const auto config=destination_/"Config/Game.lua";
            if(std::filesystem::is_regular_file(config))try{
                for(const auto& e:LuaGameConfig::load(config).scenes){const auto relative=e.script.lexically_relative(destination_);target(relative);owned.insert(relative);}
            }catch(const std::exception&){} // Legacy/incomplete copies are not authoritative.
            // Migrate old rename leftovers only when they are exact duplicates of a current source.
            if(std::filesystem::is_directory(destination_/"Scene"))for(const auto& file:std::filesystem::recursive_directory_iterator(destination_/"Scene")){
                if(!file.is_regular_file()||file.is_symlink()||file.path().extension()!=".lua")continue;
                const auto relative=file.path().lexically_relative(destination_);if(current.contains(relative))continue;
                const auto text=read(file.path());
                for(const auto& [path,value]:current)if(text==value){target(relative);owned.insert(relative);break;}
            }
        }
        for(const auto& [relative,text]:current)write(target(relative),text);
        for(const auto& relative:owned)if(!current.contains(relative))std::filesystem::remove(target(relative));
        const auto config=destination_/"Config/Game.lua";
        if(std::filesystem::is_symlink(config)||!contained(std::filesystem::weakly_canonical(config.parent_path()),destination_))throw std::runtime_error("Invalid deployed scene configuration path.");
        write(config,read(source_/"Config/Game.lua"));
        SceneDataFiles::mirror(source_,destination_);
        std::string paths;for(const auto& [relative,text]:current)paths+=LuaPaths::utf8(relative)+"\n";
        write(manifest,paths);
    }
};
}
