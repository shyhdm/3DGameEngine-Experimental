#pragma once
#include "Scripting/LuaGameConfig.h"
#include "Editor/SceneDataFiles.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cctype>
#include <cstdio>
#include <sstream>
#include <map>
#include <optional>

namespace engine {
// File operations run on the editor thread. Scene callbacks are not executed.
class SceneFileCatalog {
    using Path=std::filesystem::path;
    struct Token {std::size_t begin,end;std::string text;bool quoted=false;};
    struct Entry {std::string name;std::size_t first,last,nameToken,scriptToken;};
    struct Layout {std::vector<Token> tokens;std::vector<Entry> entries;std::size_t startup=0,close=0;};
    struct Snapshot {std::string source;LuaGameConfig game;Layout layout;};
    Path config_;
    static std::string read(const Path& path){
        std::ifstream in(path,std::ios::binary);if(!in)throw std::runtime_error("无法读取场景文件。");
        return {std::istreambuf_iterator<char>(in),{}};
    }
    static void write(const Path& path,const std::string& text){
        std::ofstream out(path,std::ios::binary|std::ios::trunc);
        if(!out||!out.write(text.data(),std::streamsize(text.size()))||!out.flush())throw std::runtime_error("无法写入场景文件。");
    }
    static std::string lower(std::string text){for(auto& c:text)if(c>='A'&&c<='Z')c=char(c-'A'+'a');return text;}
    static std::string utf8(const Path& p){const auto s=p.generic_u8string();return {s.begin(),s.end()};}
    static Path fromUtf8(const std::string& s){return Path(std::u8string(s.begin(),s.end()));}
    static std::string quote(const std::string& s){
        std::string out="\"";for(const unsigned char c:s){if(c=='\\'||c=='\"')out+='\\';if(c<32){char digits[5];std::snprintf(digits,sizeof(digits),"\\%03u",unsigned(c));out+=digits;}else out+=char(c);}return out+'\"';
    }
    static std::string unique(){static std::atomic<unsigned> sequence=0;return std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+"-"+std::to_string(++sequence);}
    static std::vector<Token> tokenize(const std::string& s){
        std::vector<Token> out;std::size_t i=s.starts_with("\xEF\xBB\xBF")?3:0;
        const auto longEnd=[&](std::size_t start){
            std::size_t p=start+1;while(p<s.size()&&s[p]=='=')++p;
            if(p>=s.size()||s[p]!='[')return std::pair<std::string,std::size_t>{"",start};
            return std::pair{ "]"+std::string(p-start-1,'=')+"]",p+1};
        };
        while(i<s.size()){
            if(std::isspace(static_cast<unsigned char>(s[i]))){++i;continue;}
            if(s.compare(i,2,"--")==0){
                i+=2;
                if(i<s.size()&&s[i]=='['){auto [end,begin]=longEnd(i);if(!end.empty()){auto p=s.find(end,begin);if(p==s.npos)throw std::runtime_error("场景配置的注释未结束。");i=p+end.size();continue;}}
                auto p=s.find('\n',i);i=p==s.npos?s.size():p+1;continue;
            }
            const auto begin=i;bool quoted=false;
            if(s[i]=='\"'||s[i]=='\''){
                quoted=true;const char q=s[i++];bool closed=false;
                while(i<s.size()){if(s[i]=='\\'){i+=2;continue;}if(s[i++]==q){closed=true;break;}}
                if(!closed)throw std::runtime_error("场景配置的字符串未结束。");
            }else if(std::isalnum(static_cast<unsigned char>(s[i]))||s[i]=='_'){
                while(i<s.size()&&(std::isalnum(static_cast<unsigned char>(s[i]))||s[i]=='_'))++i;
            }else if(s[i]=='['){
                auto [end,start]=longEnd(i);
                if(!end.empty()){auto p=s.find(end,start);if(p==s.npos)throw std::runtime_error("场景配置的字符串未结束。");i=p+end.size();}
                else ++i;
            }else ++i;
            out.push_back({begin,i,s.substr(begin,i-begin),quoted});
        }
        return out;
    }
    static std::size_t closeBrace(const std::vector<Token>& t,std::size_t start){
        int depth=0;for(std::size_t i=start;i<t.size();++i){if(t[i].text=="{")++depth;if(t[i].text=="}"&&!--depth)return i;}
        throw std::runtime_error("场景列表格式无效。");
    }
    static std::string literal(const Token& token){
        if(!token.quoted)throw std::runtime_error("场景配置的名称和路径必须直接使用字符串。");
        std::unique_ptr<lua_State,decltype(&lua_close)> L(luaL_newstate(),lua_close);
        const std::string code="return "+token.text;
        if(!L||luaL_loadbuffer(L.get(),code.data(),code.size(),"scene-field")||lua_pcall(L.get(),0,1,0)||lua_type(L.get(),-1)!=LUA_TSTRING)throw std::runtime_error("场景配置字符串无效。");
        std::size_t n=0;const auto* value=lua_tolstring(L.get(),-1,&n);return {value,n};
    }
    static Layout layout(const std::string& source){
        Layout l;l.tokens=tokenize(source);const auto& t=l.tokens;
        if(t.size()<3||t[0].text!="return"||t[1].text!="{")throw std::runtime_error("编辑场景需要直接返回场景配置表。");
        bool startup=false,scenes=false;const auto end=closeBrace(t,1);
        for(std::size_t i=2;i<end;){
            if(i+2<end&&t[i+1].text=="="&&t[i].text=="startup"){
                if(startup||!t[i+2].quoted)throw std::runtime_error("启动场景必须直接使用字符串。");l.startup=i+2;startup=true;i+=3;
            }else if(i+2<end&&t[i+1].text=="="&&t[i].text=="scenes"){
                if(scenes||t[i+2].text!="{")throw std::runtime_error("场景列表必须直接使用列表表格。");scenes=true;l.close=closeBrace(t,i+2);
                for(std::size_t j=i+3;j<l.close;){
                    if(t[j].text==","||t[j].text==";"){++j;continue;}
                    if(t[j].text!="{")throw std::runtime_error("不支持编辑计算生成的场景列表。");
                    Entry entry{};entry.first=j;entry.last=closeBrace(t,j);bool name=false,path=false;
                    for(std::size_t k=j+1;k<entry.last;){
                        if(k+2<entry.last&&t[k+1].text=="="&&(t[k].text=="name"||(t[k].text=="script"||t[k].text=="file"))){
                            if(t[k].text=="name"){if(name)throw std::runtime_error("重复场景名称字段。");entry.name=literal(t[k+2]);entry.nameToken=k+2;name=true;}
                            else{if(path)throw std::runtime_error("重复场景路径字段。");literal(t[k+2]);entry.scriptToken=k+2;path=true;}k+=3;
                        }else if(t[k].text=="{")k=closeBrace(t,k)+1;else ++k;
                    }
                    if(!name||!path)throw std::runtime_error("场景缺少名称或文件路径。");l.entries.push_back(entry);j=entry.last+1;
                }
                i=l.close+1;
            }else if(t[i].text=="{")i=closeBrace(t,i)+1;else ++i;
        }
        if(!startup||!scenes)throw std::runtime_error("场景配置缺少启动场景或场景列表。");return l;
    }
    Snapshot snapshot()const{
        Snapshot s;s.source=read(config_);s.game=LuaGameConfig::load(config_);s.layout=layout(s.source);
        if(s.layout.entries.size()!=s.game.scenes.size())throw std::runtime_error("场景配置已变化，请重试。");
        if(literal(s.layout.tokens[s.layout.startup])!=s.game.startup)throw std::runtime_error("不支持编辑计算生成的启动场景。");
        for(std::size_t i=0;i<s.game.scenes.size();++i){
            const auto& e=s.layout.entries[i];
            const auto path=(LuaPaths::scripts(config_)/fromUtf8(literal(s.layout.tokens[e.scriptToken]))).lexically_normal();
            if(e.name!=s.game.scenes[i].name||path!=s.game.scenes[i].script.lexically_normal())throw std::runtime_error("不支持编辑计算生成的场景列表。");
        }
        return s;
    }
    static std::size_t index(const Snapshot& s,const std::string& name){for(std::size_t i=0;i<s.game.scenes.size();++i)if(s.game.scenes[i].name==name)return i;throw std::runtime_error("场景已不存在，请刷新后重试。");}
    Path folder()const{
        const auto scripts=std::filesystem::canonical(LuaPaths::scripts(config_));const auto scene=std::filesystem::canonical(scripts/"Scene");
        const auto relative=scene.lexically_relative(scripts);if(relative.empty()||relative.is_absolute()||*relative.begin()=="..")throw std::runtime_error("场景目录不能指向项目外。");return scene;
    }
    Path managed(const LuaGameConfig::Entry& entry)const{
        if(std::filesystem::is_symlink(entry.script))throw std::runtime_error("不能编辑符号链接场景。");
        const auto p=std::filesystem::canonical(entry.script),root=folder(),relative=p.lexically_relative(root);
        if(relative.empty()||relative.is_absolute()||*relative.begin()=="..")throw std::runtime_error("只能编辑 Scene 目录内的场景文件。");return p;
    }
    static void uniqueName(const Snapshot& s,const std::string& name,const std::string& except={}){
        for(const auto& e:s.game.scenes)if(e.name!=except&&lower(e.name)==lower(name))throw std::runtime_error("已有同名场景，请更换名称。");
    }
    static void unshared(const Snapshot& s,std::size_t selected){for(std::size_t i=0;i<s.game.scenes.size();++i)if(i!=selected&&std::filesystem::equivalent(s.game.scenes[i].script,s.game.scenes[selected].script))throw std::runtime_error("多个场景共用这个文件，不能单独重命名或删除。");}
    struct Edit {std::size_t begin,end;std::string value;};
    static Edit replaceToken(const Layout& l,std::size_t token,std::string value){return {l.tokens[token].begin,l.tokens[token].end,std::move(value)};}
    static std::string patched(std::string source,std::vector<Edit> edits){std::sort(edits.begin(),edits.end(),[](const auto& a,const auto& b){return a.begin>b.begin;});for(const auto& e:edits)source.replace(e.begin,e.end-e.begin,e.value);return source;}
    struct Lock {
        Path path;explicit Lock(const Path& config):path(config.string()+".scene-edit.lock"){
            if(std::filesystem::is_symlink(config)||!std::filesystem::create_directory(path))throw std::runtime_error("场景配置正在编辑或不可写，请稍后重试。");
        }
        ~Lock(){std::error_code ec;std::filesystem::remove(path,ec);}
    };
    struct ConfigWrite {
        Path config,temp,backup;std::string original;bool published=false,committed=false;
        ConfigWrite(const Path& p,const std::string& before):config(p),temp(p.string()+".scene-edit-"+unique()+".tmp"),backup(p.string()+".scene-edit-"+unique()+".bak"),original(before){}
        void publish(const std::string& source){
            write(temp,source);LuaGameConfig::load(temp);
            if(read(config)!=original)throw std::runtime_error("配置被其他程序修改，请重试。");
            std::filesystem::rename(config,backup);
            try{std::filesystem::rename(temp,config);published=true;}catch(...){std::filesystem::rename(backup,config);throw;}
        }
        void commit()noexcept{committed=true;std::error_code ec;std::filesystem::remove(backup,ec);}
        ~ConfigWrite(){std::error_code ec;if(published&&!committed){std::filesystem::remove(config,ec);std::filesystem::rename(backup,config,ec);}std::filesystem::remove(temp,ec);}
    };
    static void cleanup(const Path& p)noexcept{std::error_code ec;std::filesystem::remove(p,ec);}
public:
    struct Document {std::string config;std::map<Path,std::string> files;std::set<Path> folders;};
    struct FileChange {std::optional<std::string> before,after;};
    struct Change {std::string before,after;std::map<Path,FileChange> files;std::set<Path> beforeFolders,afterFolders;};
    Document capture()const {
        Document d;d.config=read(config_);for(const auto& e:LuaGameConfig::load(config_).scenes){
            d.files[managed(e)]=read(e.script);const auto data=e.script.extension()==".json"?SceneDataFiles::home(e.script):SceneDataFiles::folder(e.script);SceneDataFiles::check(data,SceneDataFiles::root(e.script));
            if(std::filesystem::is_directory(data)){d.folders.insert(data);for(const auto& f:std::filesystem::recursive_directory_iterator(data)){SceneDataFiles::check(f.path(),SceneDataFiles::root(e.script));if(f.is_directory())d.folders.insert(f.path());else if(f.is_regular_file())d.files[f.path()]=read(f.path());}}
        }return d;
    }
    static Change difference(const Document& a,const Document& b){
        Change c;c.before=a.config;c.after=b.config;c.beforeFolders=a.folders;c.afterFolders=b.folders;
        for(const auto& [p,text]:a.files){const auto it=b.files.find(p);if(it==b.files.end())c.files[p]={text,std::nullopt};else if(text!=it->second)c.files[p]={text,it->second};}
        for(const auto& [p,text]:b.files)if(!a.files.contains(p))c.files[p]={std::nullopt,text};return c;
    }
    void restore(const Change& change,bool forward){
        Lock lock(config_);const auto& expected=forward?change.before:change.after;const auto& desired=forward?change.after:change.before;
        if(read(config_)!=expected)throw std::runtime_error("场景列表已被外部修改，不能覆盖撤销。");
        for(const auto& [p,c]:change.files){
            const auto& value=forward?c.before:c.after;
            if(std::filesystem::is_symlink(p)||(value?(!std::filesystem::is_regular_file(p)||read(p)!=*value):std::filesystem::exists(p)))throw std::runtime_error("场景文件已被外部修改，不能覆盖撤销。");
        }
        const auto& directories=forward?change.afterFolders:change.beforeFolders;
        const auto& oldDirectories=forward?change.beforeFolders:change.afterFolders;
        std::vector<Path> touched;
        try{
            for(const auto& directory:directories){SceneDataFiles::check(directory,SceneDataFiles::root(config_));std::filesystem::create_directories(directory);}
            for(const auto& [p,c]:change.files){touched.push_back(p);const auto& value=forward?c.after:c.before;if(value){std::filesystem::create_directories(p.parent_path());write(p,*value);}else std::filesystem::remove(p);}
            ConfigWrite cfg(config_,expected);cfg.publish(desired);
            for(auto it=oldDirectories.rbegin();it!=oldDirectories.rend();++it)if(!directories.contains(*it)&&std::filesystem::is_directory(*it)&&std::filesystem::is_empty(*it))std::filesystem::remove(*it);
            cfg.commit();
        }catch(...){for(const auto& p:touched){const auto& c=change.files.at(p);const auto& value=forward?c.before:c.after;if(value)write(p,*value);else cleanup(p);}throw;}
    }
    // Canonicalize the existing parent so Windows spelling/case agrees with managed().
    // Keep the config filename unresolved: Lock must still reject a symlink config.
    explicit SceneFileCatalog(Path config):config_(std::filesystem::canonical(std::filesystem::absolute(config).parent_path())/config.filename()){}
    static std::string normalizeName(std::string name){
        const auto begin=name.find_first_not_of(" \t");if(begin==name.npos)throw std::runtime_error("请输入场景名称。");name=name.substr(begin,name.find_last_not_of(" \t")-begin+1);
        if(lower(name).ends_with(".lua"))name.resize(name.size()-4);
        if(name.empty()||name=="."||name==".."||name.size()>180||name.back()=='.'||name.back()==' ')throw std::runtime_error("场景名称无效或过长。");
        for(const unsigned char c:name)if(c<32||c==127||std::string_view("/\\:*?\"<>|").find(char(c))!=std::string_view::npos)throw std::runtime_error("场景名称不能包含路径分隔符或非法文件字符。");
        auto stem=lower(name.substr(0,name.find('.')));
        if(stem=="con"||stem=="prn"||stem=="aux"||stem=="nul"||stem=="clock$"||(stem.size()==4&&(stem.starts_with("com")||stem.starts_with("lpt"))&&stem[3]>='1'&&stem[3]<='9'))throw std::runtime_error("此名称是系统保留文件名。");
        return name;
    }
    std::string suggestedName()const{
        const auto s=snapshot();for(int n=1;n<10000;++n){const std::string name="新场景"+(n==1?std::string{}:std::to_string(n));bool used=false;for(const auto& e:s.game.scenes)used|=lower(e.name)==lower(name);if(!used&&!std::filesystem::exists(folder()/fromUtf8(name+".lua"))&&!std::filesystem::exists(folder()/fromUtf8(name))&&!std::filesystem::exists(folder()/"Standard"/fromUtf8(name))&&!std::filesystem::exists(folder()/"Test"/fromUtf8(name)))return name;}throw std::runtime_error("请手动输入新场景名称。");
    }
    std::string create(std::string name,SceneGroup group){
        Lock lock(config_);const auto s=snapshot();name=normalizeName(std::move(name));uniqueName(s,name);
        const auto home=folder()/sceneGroupName(group)/fromUtf8(name),target=home/"data/scene.json";if(std::filesystem::exists(home)||std::filesystem::exists(folder()/fromUtf8(name+".lua")))throw std::runtime_error("同名场景已存在。");
        const nlohmann::json definition={{"format","scene-definition"},{"version",1},{"sceneGroup",sceneGroupName(group)},{"construction",nlohmann::json::array({{{"call","set_camera"},{"args",nlohmann::json::array({{{"$object","camera"}},{{"position",{0,3,8}},{"target",{0,0,0}},{"fov",60}}})}}})}};
        const auto close=s.layout.close;const auto& tokens=s.layout.tokens;const bool comma=close>0&&tokens[close-1].text!="{"&&tokens[close-1].text!=","&&tokens[close-1].text!=";";
        std::vector<Edit> edits{{tokens[close].begin,tokens[close].begin,(comma?",":"")+std::string("\n        {name = ")+quote(name)+", file = "+quote(utf8(target.lexically_relative(LuaPaths::scripts(config_))))+"},\n    "}};
        if(s.game.scenes.empty())edits.push_back(replaceToken(s.layout,s.layout.startup,quote(name)));
        const auto source=patched(s.source,std::move(edits));SceneDataFiles::check(home,SceneDataFiles::root(target));
        try{std::filesystem::create_directories(target.parent_path());write(target,definition.dump(2));ConfigWrite cfg(config_,s.source);cfg.publish(source);cfg.commit();}
        catch(...){cleanup(target);if(std::filesystem::is_directory(target.parent_path())&&std::filesystem::is_empty(target.parent_path()))std::filesystem::remove(target.parent_path());if(std::filesystem::is_directory(home)&&std::filesystem::is_empty(home))std::filesystem::remove(home);throw;}
        return name;
    }
    std::string rename(const std::string& oldName,std::string name,const std::string& current){
        Lock lock(config_);const auto s=snapshot();const auto i=index(s,oldName);unshared(s,i);name=normalizeName(std::move(name));uniqueName(s,name,oldName);
        if(s.game.scenes[i].script.extension()==".json"){
            const auto old=managed(s.game.scenes[i]),target=SceneDataFiles::home(old).parent_path()/fromUtf8(name)/"data/scene.json";const auto& entry=s.layout.entries[i];
            std::vector<Edit> edits{replaceToken(s.layout,entry.nameToken,quote(name)),replaceToken(s.layout,entry.scriptToken,quote(utf8(target.lexically_relative(LuaPaths::scripts(config_)))))};
            if(s.game.startup==oldName)edits.push_back(replaceToken(s.layout,s.layout.startup,quote(name)));
            SceneDataFiles::Move move(old,target);ConfigWrite cfg(config_,s.source);cfg.publish(patched(s.source,std::move(edits)));cfg.commit();move.commit();return current==oldName?name:current;
        }
        const auto old=managed(s.game.scenes[i]),target=old.parent_path()/fromUtf8(name+".lua");
        if(std::filesystem::exists(target)&&!std::filesystem::equivalent(old,target))throw std::runtime_error("同名场景文件已存在。");
        const auto& entry=s.layout.entries[i];std::vector<Edit> edits{replaceToken(s.layout,entry.nameToken,quote(name)),replaceToken(s.layout,entry.scriptToken,quote(utf8(target.lexically_relative(LuaPaths::scripts(config_)))))};
        if(s.game.startup==oldName)edits.push_back(replaceToken(s.layout,s.layout.startup,quote(name)));
        const auto source=patched(s.source,std::move(edits));const auto stage=old.parent_path()/fromUtf8(".scene-rename-"+unique()+".tmp");const auto content=read(old);const auto time=std::filesystem::last_write_time(old);bool removed=false,created=false;
        SceneDataFiles::Move dataMove(old,target);
        // Keep a rollback copy, then remove the actual Lua pathname. Editors must
        // receive a removal for old.lua, not only a rename into an ignored .tmp.
        try{std::filesystem::copy_file(old,stage);if(!std::filesystem::remove(old))throw std::runtime_error("场景文件已变化，请重试。");removed=true;std::filesystem::copy_file(stage,target);created=true;ConfigWrite cfg(config_,s.source);cfg.publish(source);std::filesystem::remove(stage);cfg.commit();dataMove.commit();}
        catch(...){if(created&&read(target)==content)cleanup(target);if(removed&&std::filesystem::exists(stage)&&!std::filesystem::exists(old)){std::filesystem::copy_file(stage,old);std::filesystem::last_write_time(old,time);}cleanup(stage);throw;}
        return current==oldName?name:current;
    }
    std::string erase(const std::string& name,const std::string& current){
        Lock lock(config_);const auto s=snapshot();const auto i=index(s,name);unshared(s,i);const auto old=managed(s.game.scenes[i]);const auto& e=s.layout.entries[i];const auto& t=s.layout.tokens;
        auto begin=t[e.first].begin,end=t[e.last].end;
        if(e.last+1<s.layout.close&&(t[e.last+1].text==","||t[e.last+1].text==";"))end=t[e.last+1].end;
        else if(e.first>0&&(t[e.first-1].text==","||t[e.first-1].text==";"))begin=t[e.first-1].begin;
        std::string startup=s.game.startup;
        if(startup==name){startup.clear();for(const auto& entry:s.game.scenes)if(entry.name!=name){startup=entry.name;break;}}
        std::vector<Edit> edits{{begin,end,""}};if(startup!=s.game.startup)edits.push_back(replaceToken(s.layout,s.layout.startup,quote(startup)));
        const auto source=patched(s.source,std::move(edits));
        if(old.extension()==".json"){SceneDataFiles::Move move(old,old,true);ConfigWrite cfg(config_,s.source);cfg.publish(source);move.commit();cfg.commit();return current==name?startup:current;}
        const auto stage=old.parent_path()/fromUtf8(".scene-delete-"+unique()+".tmp");const auto time=std::filesystem::last_write_time(old);bool removed=false;
        SceneDataFiles::Move dataMove(old,old,true);
        try{std::filesystem::copy_file(old,stage);if(!std::filesystem::remove(old))throw std::runtime_error("场景文件已变化，请重试。");removed=true;ConfigWrite cfg(config_,s.source);cfg.publish(source);dataMove.commit();std::filesystem::remove(stage);cfg.commit();}
        catch(...){if(removed&&std::filesystem::exists(stage)&&!std::filesystem::exists(old)){std::filesystem::copy_file(stage,old);std::filesystem::last_write_time(old,time);}cleanup(stage);throw;}
        return current==name?startup:current;
    }
};
}
