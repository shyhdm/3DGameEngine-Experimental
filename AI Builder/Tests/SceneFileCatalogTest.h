#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#endif
#include "Editor/SceneFileCatalog.h"
#include "Editor/SceneScriptMirror.h"
#include <iostream>
#include <array>
#include <source_location>

using namespace engine;
namespace fs=std::filesystem;
std::string read(const fs::path& p){std::ifstream f(p,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};}
void write(const fs::path& p,const std::string& s){std::ofstream(p,std::ios::binary)<<s;}
fs::path path(const std::string& name){return fs::path(std::u8string(name.begin(),name.end()));}
#ifdef _WIN32
class DirectoryEvents {
    HANDLE directory_=INVALID_HANDLE_VALUE,event_=nullptr;OVERLAPPED operation_{};
    alignas(DWORD) std::array<unsigned char,65536> buffer_{};bool pending_=false;
    void arm(){ResetEvent(event_);operation_={};operation_.hEvent=event_;if(!ReadDirectoryChangesW(directory_,buffer_.data(),DWORD(buffer_.size()),FALSE,FILE_NOTIFY_CHANGE_FILE_NAME,nullptr,&operation_,nullptr))throw std::runtime_error("Cannot watch fixture directory");pending_=true;}
public:
    explicit DirectoryEvents(const fs::path& p){directory_=CreateFileW(p.c_str(),FILE_LIST_DIRECTORY,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OVERLAPPED,nullptr);event_=CreateEventW(nullptr,TRUE,FALSE,nullptr);if(directory_==INVALID_HANDLE_VALUE||!event_)throw std::runtime_error("Cannot create fixture watcher");arm();}
    ~DirectoryEvents(){if(pending_){CancelIoEx(directory_,&operation_);DWORD bytes;GetOverlappedResult(directory_,&operation_,&bytes,TRUE);}if(directory_!=INVALID_HANDLE_VALUE)CloseHandle(directory_);if(event_)CloseHandle(event_);}
    std::vector<std::pair<DWORD,std::wstring>> finish(){
        std::vector<std::pair<DWORD,std::wstring>> events;
        for(int i=0;i<32;++i){
            if(WaitForSingleObject(event_,i?100:1000)!=WAIT_OBJECT_0)break;
            DWORD bytes=0;if(!GetOverlappedResult(directory_,&operation_,&bytes,FALSE))throw std::runtime_error("Cannot collect fixture watcher");pending_=false;
            for(DWORD offset=0;offset<bytes;){auto* e=reinterpret_cast<FILE_NOTIFY_INFORMATION*>(buffer_.data()+offset);events.emplace_back(e->Action,std::wstring(e->FileName,e->FileNameLength/sizeof(wchar_t)));if(!e->NextEntryOffset)break;offset+=e->NextEntryOffset;}
            arm();
        }return events;
    }
};
#endif
int main(int argc,char** argv)try{
    if(argc!=2)throw std::runtime_error("Expected fixture output path");
    const auto root=fs::absolute(argv[1])/std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    const auto scripts=root/"Scripts",scenes=scripts/"Scene",config=scripts/"Config/Game.lua";
    fs::create_directories(scenes);fs::create_directories(config.parent_path());
    const std::string original="scene_group = 'Test'\nfunction on_start() error('must not execute') end\n";
    write(scenes/"Original.lua",original);write(scenes/"Other.lua","scene_group = 'Test'\n");
    write(config,"-- preserve this comment\nreturn {\n custom = {value = 'keep-me', nested = {answer = 42}},\n startup = 'Alias',\n scenes = {\n {name = 'Alias', script = 'Scene/Original.lua', extra = {note = 'keep-entry'}}, -- preserve entry comment\n {name = 'Other', script = 'Scene/Other.lua'}\n }\n}\n");
    SceneFileCatalog files(config);int checks=0;
    const auto check=[&](bool b,const std::source_location where=std::source_location::current()){++checks;if(!b)throw std::runtime_error("Scene file test failed: "+std::to_string(checks)+" at line "+std::to_string(where.line()));};
    const auto rejected=[&](auto action){const auto before=read(config);bool error=false;try{action();}catch(const std::exception&){error=true;}check(error);check(read(config)==before);};
#ifdef _WIN32
    // Match the live engine: CMake passes "assets", the real folder is "Assets".
    const auto caseRoot=root/"Assets"/"Scripts",caseScenes=caseRoot/"Scene";
    fs::create_directories(caseScenes);fs::create_directories(caseRoot/"Config");
    const auto caseConfig=root/"assets"/"Scripts"/"Config"/"Game.lua";
    write(caseScenes/"Original.lua",original);
    write(caseConfig,"return {startup='Alias',scenes={{name='Alias',script='Scene/Original.lua'}}}");
    SceneFileCatalog caseFiles(caseConfig);
    check(caseFiles.create("Created",SceneGroup::Test)=="Created");
    check(LuaGameConfig::load(caseConfig).scenes.back().script.filename()=="scene.json");
    check(read(caseConfig).find("../")==std::string::npos);
    check(caseFiles.rename("Alias","Renamed","Alias")=="Renamed");
    check(fs::exists(caseScenes/"Renamed.lua")&&!fs::exists(caseScenes/"Original.lua"));
    check(read(caseConfig).find("../")==std::string::npos);
    check(caseFiles.erase("Created","Renamed")=="Renamed");
    check(caseFiles.erase("Renamed","Renamed").empty());
#endif
    check(files.suggestedName()=="新场景");
    check(files.create("新场景",SceneGroup::Standard)=="新场景");
    check(files.suggestedName()=="新场景2");
    auto game=LuaGameConfig::load(config);check(game.scenes.size()==3&&game.startup=="Alias");
    check(game.scenes.back().name=="新场景"&&game.scenes.back().group==SceneGroup::Standard);
    check(fs::exists(scenes/path("Standard/新场景/data/scene.json")));
    check(read(config).find("preserve this comment")!=std::string::npos);
    check(read(config).find("keep-me")!=std::string::npos&&read(config).find("keep-entry")!=std::string::npos);
    check(read(config).find("preserve entry comment")!=std::string::npos);
    check(files.rename("Alias","中文场景","Alias")=="中文场景");
    game=LuaGameConfig::load(config);check(game.startup=="中文场景"&&game.scenes.front().name=="中文场景");
    check(!fs::exists(scenes/"Original.lua")&&read(scenes/path("中文场景.lua"))==original);
    check(game.scenes.front().script.filename()==path("中文场景.lua"));
    check(read(config).find("keep-entry")!=std::string::npos);
    rejected([&]{files.create("Other",SceneGroup::Test);});
    rejected([&]{files.rename("中文场景","Other","中文场景");});
    for(const auto* bad:{"","../escape","a/b","a\\b","a:b","CON","nul.lua","LPT1","COM9.txt","trailing."})rejected([&]{files.create(bad,SceneGroup::Test);});
    write(scenes/"Orphan.lua","untouched");rejected([&]{files.create("Orphan",SceneGroup::Test);});check(read(scenes/"Orphan.lua")=="untouched");
    check(files.rename("Other","other","中文场景")=="中文场景");
    check(LuaGameConfig::load(config).scenes[1].name=="other");
    check(files.erase("other","中文场景")=="中文场景");check(!fs::exists(scenes/"Other.lua"));
    check(files.erase("中文场景","中文场景")=="新场景");
    check(!fs::exists(scenes/path("中文场景.lua"))&&LuaGameConfig::load(config).startup=="新场景");
    check(files.erase("新场景","新场景").empty());
    game=LuaGameConfig::load(config);check(game.scenes.empty()&&game.startup.empty());
    check(files.create("恢复场景.lua",SceneGroup::Test)=="恢复场景");
    game=LuaGameConfig::load(config);check(game.scenes.size()==1&&game.startup=="恢复场景"&&game.scenes.front().group==SceneGroup::Test);
    std::unique_ptr<lua_State,decltype(&lua_close)> state(luaL_newstate(),lua_close);
    const auto body=read(game.scenes.front().script);check(nlohmann::json::parse(body).at("format")=="scene-definition");
    fs::create_directory(path(config.string()+".scene-edit.lock"));rejected([&]{files.create("Blocked",SceneGroup::Test);});fs::remove(path(config.string()+".scene-edit.lock"));
    // A source-config expression fails only after the file has been staged.
    // Both the original filename/content and the original config must recover.
    write(scenes/"Original.lua",original);
    auto guardPath=(scenes/"Original.lua").generic_string();
    write(config,"return {startup='Alias', scenes={{name='Alias',script='Scene/Original.lua'}}, guard=assert(io.open('"+guardPath+"','rb'))}\n");
    const auto rollbackTime=fs::last_write_time(scenes/"Original.lua");
    rejected([&]{files.rename("Alias","Rollback","Alias");});
    check(fs::last_write_time(scenes/"Original.lua")==rollbackTime);
    check(read(scenes/"Original.lua")==original&&!fs::exists(scenes/"Rollback.lua"));
    check(!fs::exists(path(config.string()+".scene-edit.lock")));
    write(config,"return {startup='Alias', scenes={{name='Alias',script='Scene/Original.lua'},{name='Shared',script='Scene/Original.lua'}}}\n");
    rejected([&]{files.rename("Alias","CannotRename","Alias");});rejected([&]{files.erase("Alias","Alias");});
    check(read(scenes/"Original.lua")==original);
    write(config,"return {startup='Alias', scenes={{name='Alias',script='Scene/Original.lua'}}}\n");
    check(files.rename("Alias","O'Brien","Alias")=="O'Brien");
    check(LuaGameConfig::load(config).scenes.front().name=="O'Brien");
    check(read(scenes/path("O'Brien.lua"))==original);
    const auto beforeCreate=files.capture();files.create("UndoCreate",SceneGroup::Standard);const auto created=files.capture();
    const auto createChange=SceneFileCatalog::difference(beforeCreate,created);
    files.restore(createChange,false);check(!fs::exists(scenes/"Standard/UndoCreate/data/scene.json"));check(read(config)==beforeCreate.config);
    files.restore(createChange,true);check(read(config)==created.config&&fs::exists(scenes/"Standard/UndoCreate/data/scene.json"));
    const auto createText=read(scenes/"Standard/UndoCreate/data/scene.json");files.erase("UndoCreate","UndoCreate");const auto deleted=files.capture();
    const auto deleteChange=SceneFileCatalog::difference(created,deleted);
    files.restore(deleteChange,false);check(read(scenes/"Standard/UndoCreate/data/scene.json")==createText&&read(config)==created.config);
    write(scenes/"Standard/UndoCreate/data/scene.json","external content");rejected([&]{files.restore(deleteChange,true);});check(read(scenes/"Standard/UndoCreate/data/scene.json")=="external content");
    write(scenes/"Standard/UndoCreate/data/scene.json",createText);files.restore(deleteChange,true);check(!fs::exists(scenes/"Standard/UndoCreate/data/scene.json"));
    write(config,read(config)+"-- external edit\n");rejected([&]{files.restore(deleteChange,false);});check(!fs::exists(scenes/"Standard/UndoCreate/data/scene.json"));
    for(const auto& e:fs::directory_iterator(scenes))check(e.path().filename().string().find(".scene-")==std::string::npos);
    files.create("BehaviorScene",SceneGroup::Standard);const auto behavior=scenes/"Standard/BehaviorScene/main.lua";SceneDataFiles::write(behavior,"function on_update(dt) end\n");
    const auto behaviorBefore=files.capture();files.rename("BehaviorScene","BehaviorRenamed","");const auto behaviorAfter=files.capture();
    check(fs::exists(scenes/"Standard/BehaviorRenamed/data/scene.json")&&read(scenes/"Standard/BehaviorRenamed/main.lua")=="function on_update(dt) end\n"&&!fs::exists(scenes/"Standard/BehaviorScene"));
    const auto behaviorChange=SceneFileCatalog::difference(behaviorBefore,behaviorAfter);files.restore(behaviorChange,false);check(fs::exists(behavior)&&!fs::exists(scenes/"BehaviorRenamed"));files.restore(behaviorChange,true);files.erase("BehaviorRenamed","");check(!fs::exists(scenes/"BehaviorRenamed"));
    // Source edits and undo/redo must immediately update only managed deployment copies.
    const auto mirrorSource=root/"mirror-source/Scripts",mirrorDest=root/"mirror-bin/assets/Scripts";
    fs::create_directories(mirrorSource/"Scene");fs::create_directories(mirrorSource/"Config");
    fs::create_directories(mirrorDest/"Scene");fs::create_directories(mirrorDest/"Config");
    const auto mirrorConfig=mirrorSource/"Config/Game.lua";
    write(mirrorSource/"Scene/Current.lua",original);write(mirrorSource/"Scene/Other.lua","scene_group='Test'\n-- different\n");
    write(mirrorConfig,"return {startup='Current',scenes={{name='Current',script='Scene/Current.lua'},{name='Other',script='Scene/Other.lua'}}}");
    write(mirrorDest/"Scene/OldName.lua",original);write(mirrorDest/"Scene/LegacyDuplicate.lua",original);write(mirrorDest/"Scene/Unknown.lua","unmanaged, preserve");
    write(mirrorDest/"Config/Game.lua","return {startup='OldName',scenes={{name='OldName',script='Scene/OldName.lua'}}}");
    SceneScriptMirror mirror(mirrorSource,mirrorDest);mirror.sync();
    check(!fs::exists(mirrorDest/"Scene/OldName.lua")&&!fs::exists(mirrorDest/"Scene/LegacyDuplicate.lua"));
    check(read(mirrorDest/"Scene/Current.lua")==original&&read(mirrorDest/"Scene/Unknown.lua")=="unmanaged, preserve");
    check(read(mirrorDest/"Config/Game.lua")==read(mirrorConfig));
    const auto unchangedTime=fs::last_write_time(mirrorDest/"Scene/Other.lua");mirror.sync();check(fs::last_write_time(mirrorDest/"Scene/Other.lua")==unchangedTime);
    SceneFileCatalog mirrorFiles(mirrorConfig);mirrorFiles.create("中文新建",SceneGroup::Standard);mirror.sync();
    const auto deployedNew=mirrorDest/"Scene"/path("Standard/中文新建/data/scene.json");check(fs::exists(deployedNew));
    const auto beforeErase=mirrorFiles.capture();mirrorFiles.erase("中文新建","Current");const auto eraseChange=SceneFileCatalog::difference(beforeErase,mirrorFiles.capture());mirror.sync();check(!fs::exists(deployedNew));
    mirrorFiles.restore(eraseChange,false);mirror.sync();check(read(deployedNew)==read(mirrorSource/"Scene"/path("Standard/中文新建/data/scene.json")));
    mirrorFiles.restore(eraseChange,true);mirror.sync();check(!fs::exists(deployedNew));
    const auto beforeRename=mirrorFiles.capture();mirrorFiles.rename("Current","Renamed","Current");const auto renameChange=SceneFileCatalog::difference(beforeRename,mirrorFiles.capture());mirror.sync();
    check(!fs::exists(mirrorDest/"Scene/Current.lua")&&read(mirrorDest/"Scene/Renamed.lua")==original);
    mirrorFiles.restore(renameChange,false);mirror.sync();check(fs::exists(mirrorDest/"Scene/Current.lua")&&!fs::exists(mirrorDest/"Scene/Renamed.lua"));
    mirrorFiles.restore(renameChange,true);mirror.sync();check(!fs::exists(mirrorDest/"Scene/Current.lua")&&fs::exists(mirrorDest/"Scene/Renamed.lua"));
    check(fs::last_write_time(mirrorDest/"Scene/Other.lua")==unchangedTime);
    mirrorFiles.erase("Renamed","Renamed");mirrorFiles.erase("Other","Other");mirror.sync();
    check(!fs::exists(mirrorDest/"Scene/Renamed.lua")&&!fs::exists(mirrorDest/"Scene/Other.lua")&&fs::exists(mirrorDest/"Scene/Unknown.lua"));
    check(LuaGameConfig::load(mirrorDest/"Config/Game.lua").scenes.empty());
    SceneScriptMirror sameRoot(mirrorSource,mirrorSource);const auto sourceTime=fs::last_write_time(mirrorConfig);sameRoot.sync();check(fs::last_write_time(mirrorConfig)==sourceTime);
    write(mirrorDest/".scene-files.manifest","../outside.lua\n");bool denied=false;try{mirror.sync();}catch(const std::exception&){denied=true;}check(denied);
#ifdef _WIN32
    const auto watchScripts=root/"watch/Scripts",watchScenes=watchScripts/"Scene",watchConfig=watchScripts/"Config/Game.lua";
    fs::create_directories(watchScenes);fs::create_directories(watchConfig.parent_path());
    write(watchScenes/"Original.lua",original);write(watchConfig,"return {startup='Original',scenes={{name='Original',script='Scene/Original.lua'}}}");
    SceneFileCatalog watchFiles(watchConfig);
    {DirectoryEvents probe(watchScenes);watchFiles.rename("Original","Renamed","Original");const auto events=probe.finish();
        check(std::any_of(events.begin(),events.end(),[](const auto& e){return e.first==FILE_ACTION_REMOVED&&e.second==L"Original.lua";}));
        check(std::any_of(events.begin(),events.end(),[](const auto& e){return e.first==FILE_ACTION_ADDED&&e.second==L"Renamed.lua";}));}
    {DirectoryEvents probe(watchScenes);watchFiles.erase("Renamed","Renamed");const auto events=probe.finish();
        check(std::any_of(events.begin(),events.end(),[](const auto& e){return e.first==FILE_ACTION_REMOVED&&e.second==L"Renamed.lua";}));}
#endif
    std::cout<<"PASS: "<<checks<<" scene-file create/rename/delete, UTF-8, empty catalog, preservation and rollback checks; no engine window\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
