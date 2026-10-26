#define NOMINMAX
#include "Imgui/TerrainPanel.h"
#include <iostream>
#include "Editor/SceneFileCatalog.h"
using namespace engine;
static void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
int main()try {
    ImGui::CreateContext();auto& io=ImGui::GetIO();io.IniFilename=nullptr;io.DisplaySize={800,600};io.DeltaTime=1.f/60.f;
    unsigned char* pixels;int width,height;io.Fonts->GetTexDataAsRGBA32(&pixels,&width,&height);
    auto& surfaces=TerrainSurfaceLibrary::instance().surfaces;
    surfaces.clear();surfaces.emplace_back();surfaces.back().id="history-target";surfaces.emplace_back();surfaces.back().id="unrelated";
    auto target=[&]() -> TerrainSurfaceLibrary::Surface& {return *std::find_if(surfaces.begin(),surfaces.end(),[](const auto& v){return v.id=="history-target";});};
    EditorHistory history;
    auto frame=[&](ImGuiID active,auto action){
        ImGui::NewFrame();ImGui::Begin("History test");
        if(active){ImGui::SetActiveID(active,ImGui::GetCurrentWindow());ImGui::KeepAliveID(active);}else ImGui::ClearActiveID();
        history.beginFrame(nullptr);action();history.endFrame();ImGui::End();ImGui::Render();
    };
    auto release=[&]{frame(0,[]{});};
    ImGuiID control=100;
    auto check=[&](auto member,auto value){
        history.clear();auto before=target().*member;
        frame(control++,[&]{auto saved=TerrainSurfaceHistory::capture(target());target().*member=value;TerrainSurfaceHistory::record(target(),saved);});release();
        require(history.canUndo(),"parameter edit missing from history");require(history.undo(),"undo failed");require(target().*member==before,"wrong restored parameter");
        require(!history.canUndo(),"single edit created multiple entries");require(history.redo(),"redo failed");require(target().*member==value,"redo value mismatch");
        require(surfaces[1].tileMeters==2.f,"unrelated material was modified");
    };
    check(&TerrainSurfaceLibrary::Surface::tileMeters,9.8f);
    check(&TerrainSurfaceLibrary::Surface::heightMeters,.586f);
    check(&TerrainSurfaceLibrary::Surface::roughnessScale,1.31f);
    check(&TerrainSurfaceLibrary::Surface::roughnessOffset,-.39f);
    check(&TerrainSurfaceLibrary::Surface::normalStrength,1.13f);
    check(&TerrainSurfaceLibrary::Surface::pom,true);
    history.clear();const float initial=target().heightMeters;
    for(float value:{.1f,.2f,.3f})frame(400,[&]{auto saved=TerrainSurfaceHistory::capture(target());target().heightMeters=value;TerrainSurfaceHistory::record(target(),saved);});
    release();require(history.undo()&&target().heightMeters==initial,"drag did not undo to initial value");require(!history.canUndo(),"drag was split into multiple entries");
    require(history.redo()&&target().heightMeters==.3f,"drag redo missed final value");
    frame(400,[&]{auto saved=TerrainSurfaceHistory::capture(target());target().heightMeters=.4f;TerrainSurfaceHistory::record(target(),saved);});release();
    require(history.undo()&&target().heightMeters==.3f,"second gesture merged into first");
    frame(401,[&]{auto saved=TerrainSurfaceHistory::capture(target());target().heightMeters=.5f;TerrainSurfaceHistory::record(target(),saved);});release();
    require(!history.canRedo(),"new edit did not invalidate redo branch");
    // Unrelated fields changed elsewhere must survive restoring this one field.
    target().roughnessOffset=.77f;
    surfaces.reserve(surfaces.capacity()+100);std::swap(surfaces[0],surfaces[1]);
    require(history.undo()&&target().heightMeters==.3f,"material ID was not resolved after storage moved");require(target().roughnessOffset==.77f,"undo overwrote another field");
    require(history.redo()&&target().heightMeters==.5f,"redo failed after material reorder");
    history.clear();frame(0,[&]{auto saved=TerrainSurfaceHistory::capture(target());TerrainSurfaceHistory::record(target(),saved);});require(!history.canUndo(),"unchanged draw added history");
    history.clear();int fileState=1;
    history.pushPersistent("scene-file",[&]{fileState=0;},[&]{fileState=1;});
    frame(0,[&]{auto saved=TerrainSurfaceHistory::capture(target());target().heightMeters=.6f;TerrainSurfaceHistory::record(target(),saved);});
    history.clearScene();require(history.undo()&&fileState==0,"scene change lost persistent file undo");
    require(!history.canUndo(),"stale scene edit survived scene switch");
    history.clearScene();require(history.redo()&&fileState==1,"scene change lost persistent redo");
    history.pushPersistent("failure",[]{throw std::runtime_error("external change");},[]{});
    require(!history.undo()&&history.canUndo()&&!history.error().empty(),"failed file undo moved cursor or hid error");
    history.clear();history.pushPersistent("first",[&]{fileState=0;},[&]{fileState=1;});require(history.undo(),"persistent undo unavailable");
    history.pushPersistent("branch",[&]{fileState=2;},[&]{fileState=3;});require(!history.canRedo(),"persistent edit did not discard redo branch");
    // Match the real panel: unchanged POM-shadow preference is offered every frame.
    // Previously these empty edits displaced the rename within the 128-entry budget.
    namespace fs=std::filesystem;
    const auto fixture=fs::current_path()/("rename-shortcut-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const auto scripts=fixture/"Scripts",folder=scripts/"Scene",config=scripts/"Config/Game.lua";
    fs::create_directories(folder);fs::create_directories(config.parent_path());
    std::ofstream(folder/"Original.lua")<<"scene_group='Test'\nfunction on_start() end\n";
    std::ofstream(config)<<"return {startup='Original',scenes={{name='Original',script='Scene/Original.lua'}}}";
    SceneFileCatalog files(config);const auto before=files.capture();files.rename("Original","Renamed","Original");
    const auto change=SceneFileCatalog::difference(before,files.capture());history.clear();
    history.pushPersistent("scene-files",[&]{files.restore(change,false);},[&]{files.restore(change,true);});
    auto idle=[&]{frame(0,[&]{EditorHistory::record("render:terrain-pom-shadows",false,false,[](bool){});});};
    for(int i=0;i<160;++i)idle();
    frame(0,[&]{history.shortcuts(false,1);});
    require(fs::exists(folder/"Original.lua")&&!fs::exists(folder/"Renamed.lua"),"Ctrl+Z did not undo rename after idle panel frames");
    require(!history.canUndo()&&history.canRedo(),"idle panel frames created spurious history entries");
    for(int i=0;i<160;++i)idle();
    frame(0,[&]{history.shortcuts(false,2);});
    require(fs::exists(folder/"Renamed.lua")&&!fs::exists(folder/"Original.lua"),"Ctrl+Shift+Z did not redo rename after idle panel frames");
    require(LuaGameConfig::load(config).startup=="Renamed","shortcut redo did not restore manifest");
    auto verifyFileShortcut=[&](const SceneFileCatalog::Change& edit,const fs::path& file,bool presentAfterUndo,bool presentAfterRedo){
        history.pushPersistent("scene-files",[&,edit]{files.restore(edit,false);},[&,edit]{files.restore(edit,true);});
        for(int i=0;i<160;++i)idle();frame(0,[&]{history.shortcuts(false,1);});
        require(fs::exists(file)==presentAfterUndo,"scene-file shortcut undo failed after idle frames");
        for(int i=0;i<160;++i)idle();frame(0,[&]{history.shortcuts(false,2);});
        require(fs::exists(file)==presentAfterRedo,"scene-file shortcut redo failed after idle frames");
    };
    const auto beforeCreate=files.capture();files.create("Created",SceneGroup::Standard);
    verifyFileShortcut(SceneFileCatalog::difference(beforeCreate,files.capture()),folder/"Created.lua",false,true);
    const auto beforeDelete=files.capture();files.erase("Created","Created");
    verifyFileShortcut(SceneFileCatalog::difference(beforeDelete,files.capture()),folder/"Created.lua",true,false);
    history.clear();ImGui::DestroyContext();
    std::cout<<"PASS: six terrain material controls; undo/redo; drag coalescing; separate gestures; redo branching; stable material IDs; field isolation; persistent history; real rename/create/delete undo/redo shortcuts after 160 idle frames each. No engine window.\n";
    return 0;
}catch(const std::exception& error){std::cerr<<error.what()<<"\n";return 1;}
