#define NOMINMAX
#include "Imgui/TerrainPanel.h"
#include <iostream>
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
    history.clear();ImGui::DestroyContext();
    std::cout<<"PASS: six terrain material controls; undo/redo; drag coalescing; separate gestures; redo branching; stable material IDs; field isolation; no-op. No engine window.\n";
    return 0;
}catch(const std::exception& error){std::cerr<<error.what()<<"\n";return 1;}
