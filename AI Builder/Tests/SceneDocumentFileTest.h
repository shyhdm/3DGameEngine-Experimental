#include "Editor/SceneDocumentFile.h"
#include "Editor/SceneFileCatalog.h"
#include <iostream>
using namespace engine;
namespace fs=std::filesystem;
static int checks=0;
void require(bool v,const char* message){++checks;if(!v)throw std::runtime_error(message);}
int main(int argc,char** argv){try{
    if(argc!=2)throw std::runtime_error("fixture directory required");const auto dir=fs::u8path(argv[1]);fs::create_directories(dir/"Assets/Scripts/Scene");fs::create_directories(dir/"Assets/Scripts/Config");
    const auto path=dir/"Assets/Scripts/Scene/Example.lua",config=dir/"Assets/Scripts/Config/Game.lua";
    const std::string original="scene_group=\"Test\"\nlocal value=7\nfunction on_start() value=value+1 end\nfunction on_update(dt) end\n";
    SceneDataFiles::write(path,original);SceneDataFiles::write(config,"return {startup='Example',scenes={{name='Example',script='Scene/Example.lua'}}}");
    nlohmann::json resource;resource["version"]=1;resource["renderOverrides"]={{"terrainPomShadows",true}};resource["objects"]=nlohmann::json::array();resource["objects"].push_back({{"name","物体"},{"model",{{"ref",1},{"value",{{"vertices",std::vector<int>(8192,7)}}}}}});
    const auto terrainSource=SceneDataFiles::folder(path)/"source.r16";const std::string terrainBytes("\0\1\2\xff",4);SceneDataFiles::write(terrainSource,terrainBytes);
#ifdef _WIN32
    HANDLE directory=CreateFileW(SceneDataFiles::folder(path).c_str(),FILE_LIST_DIRECTORY,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OVERLAPPED,nullptr);
    require(directory!=INVALID_HANDLE_VALUE,"directory watcher opens");
    BY_HANDLE_FILE_INFORMATION beforeDirectory{},afterDirectory{};require(GetFileInformationByHandle(directory,&beforeDirectory)!=0,"directory identity captured");
    OVERLAPPED watch{};watch.hEvent=CreateEventW(nullptr,TRUE,FALSE,nullptr);alignas(DWORD) unsigned char notifications[8192]{};
    require(ReadDirectoryChangesW(directory,notifications,sizeof(notifications),TRUE,FILE_NOTIFY_CHANGE_FILE_NAME|FILE_NOTIFY_CHANGE_LAST_WRITE,nullptr,&watch,nullptr)!=0,"directory watcher starts");
#endif
    const auto saved=SceneDocumentFile::save(path,original,resource.dump());
#ifdef _WIN32
    require(WaitForSingleObject(watch.hEvent,3000)==WAIT_OBJECT_0,"existing directory watcher sees scene save");
    DWORD notificationBytes=0;require(GetOverlappedResult(directory,&watch,&notificationBytes,FALSE)!=0&&notificationBytes>0,"file creation notification delivered");
    HANDLE currentDirectory=CreateFileW(SceneDataFiles::folder(path).c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,nullptr);
    require(currentDirectory!=INVALID_HANDLE_VALUE&&GetFileInformationByHandle(currentDirectory,&afterDirectory)!=0,"saved directory opens");
    require(beforeDirectory.dwVolumeSerialNumber==afterDirectory.dwVolumeSerialNumber&&beforeDirectory.nFileIndexHigh==afterDirectory.nFileIndexHigh&&beforeDirectory.nFileIndexLow==afterDirectory.nFileIndexLow,"save retains original directory identity");
    CloseHandle(currentDirectory);CloseHandle(watch.hEvent);CloseHandle(directory);
#endif
    require(fs::exists(SceneDataFiles::folder(path)/"settings-overrides.json"),"separate settings attachment created");require(saved.starts_with(original),"user Lua preserved");require(saved.find("file = \"scene.json\"")!=saved.npos,"Lua references scene data");
    const auto folder=SceneDataFiles::folder(path);auto data=nlohmann::json::parse(SceneDataFiles::read(folder/"scene.json"));require(data["objects"][0]["name"]=="物体","UTF-8 instance name");
    require(fs::exists(folder/"resource-1.cbor"),"large data externalized");const auto bytes=SceneDataFiles::read(folder/"resource-1.cbor");require(nlohmann::json::from_cbor(bytes.begin(),bytes.end())["vertices"].size()==8192,"CBOR resource roundtrip");
    for(const auto& entry:fs::directory_iterator(folder))require(!entry.is_directory(),"scene save creates no child directories");
    const auto second=SceneDocumentFile::save(path,saved,resource.dump());require(second==saved,"repeated save replaces generated assignment");require(SceneDataFiles::read(terrainSource)==terrainBytes,"scene save preserves source terrain data");
    auto inheritedOnly=resource;inheritedOnly["renderOverrides"]=nlohmann::json::object();SceneDocumentFile::save(path,second,inheritedOnly.dump());
    require(!fs::exists(folder/"settings-overrides.json")&&!nlohmann::json::parse(SceneDataFiles::read(folder/"scene.json")).contains("settingsOverrides"),"empty overrides remove attachment and restore inheritance");
    SceneDocumentFile::save(path,second,resource.dump());require(fs::exists(folder/"settings-overrides.json"),"override attachment recreated after inheritance");
#ifdef _WIN32
    const auto savedData=SceneDataFiles::read(folder/"scene.json");auto changed=resource;changed["objects"][0]["model"]["ref"]=2;
    HANDLE lockedLua=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);require(lockedLua!=INVALID_HANDLE_VALUE,"Lua publication failure fixture locks original");
    bool publishFailed=false;try{SceneDocumentFile::save(path,second,changed.dump());}catch(...){publishFailed=true;}CloseHandle(lockedLua);
    require(publishFailed,"Lua replacement failure reported");require(SceneDataFiles::read(path)==second&&SceneDataFiles::read(folder/"scene.json")==savedData,"failed save restores original Lua and scene data");
    require(SceneDataFiles::read(folder/"resource-1.cbor")==bytes&&!fs::exists(folder/"resource-2.cbor"),"failed save restores deleted resources and removes new files");
#endif
    SceneDataFiles::write(path,second+"-- external edit\n");bool conflict=false;try{SceneDocumentFile::save(path,second,resource.dump());}catch(...){conflict=true;}require(conflict,"external Lua edit refused");require(SceneDataFiles::read(path)==second+"-- external edit\n","external edit preserved");SceneDataFiles::write(path,second);
    SceneFileCatalog catalog(config);const auto before=catalog.capture();catalog.rename("Example","Renamed","Example");require(!fs::exists(folder)&&fs::exists(SceneDataFiles::root(path)/"Renamed/data/scene.json"),"rename moves scene data");require(SceneDataFiles::read(SceneDataFiles::root(path)/"Renamed/data/source.r16")==terrainBytes,"rename preserves scene source assets");const auto after=catalog.capture();const auto change=SceneFileCatalog::difference(before,after);catalog.restore(change,false);require(fs::exists(folder/"scene.json"),"rename undo restores data");require(SceneDataFiles::read(terrainSource)==terrainBytes,"rename undo restores source assets");catalog.restore(change,true);require(fs::exists(SceneDataFiles::root(path)/"Renamed/data/resource-1.cbor"),"rename redo restores binary data");
    const auto priorDelete=catalog.capture();catalog.erase("Renamed","Renamed");require(!fs::exists(SceneDataFiles::root(path)/"Renamed/data"),"delete removes data folder");const auto deletion=SceneFileCatalog::difference(priorDelete,catalog.capture());catalog.restore(deletion,false);require(fs::exists(SceneDataFiles::root(path)/"Renamed/data/resource-1.cbor"),"delete undo restores binary data");require(SceneDataFiles::read(SceneDataFiles::root(path)/"Renamed/data/source.r16")==terrainBytes,"delete undo restores source assets");catalog.restore(deletion,true);require(!fs::exists(SceneDataFiles::root(path)/"Renamed/data"),"delete redo removes folder");
    const auto beforeCreate=catalog.capture();catalog.create("New",SceneGroup::Standard);require(fs::is_directory(SceneDataFiles::root(path)/"New/data"),"create has independent data folder");const auto creation=SceneFileCatalog::difference(beforeCreate,catalog.capture());catalog.restore(creation,false);require(!fs::exists(SceneDataFiles::root(path)/"New/data"),"create undo removes folder");catalog.restore(creation,true);require(fs::is_directory(SceneDataFiles::root(path)/"New/data"),"create redo restores folder");
    std::cout<<"Scene document: "<<checks<<" checks passed\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
