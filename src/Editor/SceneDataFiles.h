#pragma once
#include "Scripting/LuaPaths.h"
#include <fstream>
#include <algorithm>
#include <sstream>
#include <vector>
#include <stdexcept>
#include <map>
#include <set>
#include <chrono>
#include <atomic>

namespace engine {
class SceneDataFiles final {
public:
    using Path=std::filesystem::path;
    static Path root(const Path& script){return LuaPaths::scripts(script)/"Scene";}
    static Path assets(const Path& path){for(auto base=std::filesystem::absolute(path);!base.empty();){if(base.filename()=="Scripts")return base.parent_path();if(std::filesystem::is_directory(base/"Scripts"))return base;const auto parent=base.parent_path();if(parent==base)break;base=parent;}throw std::runtime_error("Cannot locate scene Assets directory.");}
    static Path home(const Path& script){return script.extension()==".json"?script.parent_path().parent_path():(script.parent_path()==root(script)?root(script)/script.stem():script.parent_path());}
    static Path folder(const Path& script){return script.extension()==".json"?script.parent_path():home(script)/"data";}
    static std::string unique(){static std::atomic<unsigned> serial=0;return std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+"-"+std::to_string(++serial);}
    static void check(const Path& path,const Path& root){
        if(std::filesystem::is_symlink(root)||std::filesystem::is_symlink(root.parent_path()))throw std::runtime_error("Scene data root cannot use symbolic links.");
        const auto base=std::filesystem::weakly_canonical(root),resolved=std::filesystem::weakly_canonical(path);const auto relative=resolved.lexically_relative(base);
        if(relative.empty()||relative=="."||relative.is_absolute()||*relative.begin()=="..")throw std::runtime_error("Scene data must stay inside Assets/Scripts/Scene.");
        auto current=root;for(const auto& part:path.lexically_relative(root)){if(part=="..")throw std::runtime_error("Invalid scene data path.");current/=part;if(std::filesystem::is_symlink(current))throw std::runtime_error("Scene data cannot use symbolic links.");}
    }
    static void removeTree(const Path& path,const Path& base){check(path,base);std::filesystem::remove_all(path);}
    static std::string read(const Path& file){std::ifstream in(file,std::ios::binary);if(!in)throw std::runtime_error("Cannot read scene data.");return {std::istreambuf_iterator<char>(in),{}};}
    static void write(const Path& file,const std::string& data){std::filesystem::create_directories(file.parent_path());std::ofstream out(file,std::ios::binary|std::ios::trunc);out.write(data.data(),std::streamsize(data.size()));out.flush();if(!out)throw std::runtime_error("Cannot write scene data.");}
    class Move final {
        Path from_,to_,root_;bool moved_=false,discard_=false,committed_=false;
    public:
        Move(const Path& script,const Path& targetScript,bool discard=false):from_(script.extension()==".json"?home(script):folder(script)),to_(discard?root(script)/std::filesystem::u8path(".deleted-"+unique()):(targetScript.extension()==".json"?home(targetScript):folder(targetScript))),root_(root(script)),discard_(discard){
            check(from_,root_);check(to_,root_);if(from_==to_)return;
            if(std::filesystem::exists(to_)&&std::filesystem::exists(from_)&&std::filesystem::equivalent(from_,to_))return;
            if(std::filesystem::exists(to_))throw std::runtime_error("Target scene data folder already exists.");
            if(std::filesystem::exists(from_)){std::filesystem::create_directories(to_.parent_path());std::filesystem::rename(from_,to_);moved_=true;}
        }
        void commit(){if(discard_&&moved_)removeTree(to_,root_);committed_=true;}
        ~Move(){if(moved_&&!committed_){std::error_code ec;std::filesystem::rename(to_,from_,ec);}}
    };
    static void mirror(const Path& sourceScripts,const Path& destinationScripts){
        const auto source=sourceScripts/"Scene",destination=destinationScripts/"Scene";
        if(std::filesystem::weakly_canonical(source)==std::filesystem::weakly_canonical(destination))return;
        if(!std::filesystem::exists(source))return;
        std::map<Path,std::string> files;std::set<Path> directories;
        for(const auto& entry:std::filesystem::recursive_directory_iterator(source)){
            check(entry.path(),source);const auto relative=entry.path().lexically_relative(source);if(entry.is_directory())directories.insert(relative);else if(entry.is_regular_file())files[relative]=read(entry.path());
        }
        std::filesystem::create_directories(destination);const auto manifest=destination/".scene-data.manifest";std::set<Path> owned;
        if(std::filesystem::is_regular_file(manifest)){std::istringstream in(read(manifest));std::string line;while(std::getline(in,line))if(!line.empty())owned.insert(LuaPaths::path(line));}
        for(const auto& relative:directories){check(destination/relative,destination);std::filesystem::create_directories(destination/relative);}
        for(const auto& [relative,data]:files){const auto path=destination/relative;check(path,destination);if(!std::filesystem::exists(path)||read(path)!=data)write(path,data);}
        for(const auto& relative:owned)if(!files.contains(relative)){const auto path=destination/relative;check(path,destination);std::filesystem::remove(path);}
        std::vector<Path> empty;for(const auto& entry:std::filesystem::recursive_directory_iterator(destination))if(entry.is_directory())empty.push_back(entry.path());std::sort(empty.rbegin(),empty.rend());for(const auto& path:empty)if(!directories.contains(path.lexically_relative(destination))&&std::filesystem::is_empty(path))std::filesystem::remove(path);
        std::string text;for(const auto& [relative,data]:files)text+=LuaPaths::utf8(relative)+"\n";write(manifest,text);
    }
};
}
