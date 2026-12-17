#include <map>
#include <algorithm>
#include <imgui.h>
#include <imgui_internal.h>
#include "Imgui/ScenePanel.h"
#include <iostream>

int main(int argc,char** argv)try {
    namespace fs=std::filesystem;using namespace engine;
    if(argc!=2)throw std::runtime_error("Expected fixture path");
    const auto root=fs::absolute(argv[1])/std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    const auto config=root/"Scripts/Config/Game.lua",folder=root/"Scripts/Scene";
    fs::create_directories(config.parent_path());fs::create_directories(folder);
    std::ofstream(config)<<"return {startup='Alias',scenes={{name='Alias',script='Scene/Original.lua'}}}";
    std::ofstream(folder/"Original.lua")<<"scene_group='Test'\nfunction on_start() end\n";
    ImGui::CreateContext();auto& io=ImGui::GetIO();io.IniFilename=nullptr;io.DisplaySize={1000,800};io.DeltaTime=1.f/60;
    unsigned char* pixels;int w,h;io.Fonts->GetTexDataAsRGBA32(&pixels,&w,&h);
    SceneManager manager;manager.load(config,"Alias");ScenePanel panel;int reloads=0,checks=0;
    std::vector<std::pair<std::function<void()>,std::function<void()>>> edits;
    panel.configure(config,[&](const std::string& name,const std::string& from,const std::string& to){++reloads;auto target=name.empty()?manager.currentName():name;if(!from.empty()&&target==from)target=to;manager.load(config,target);},
        [&](std::string,std::function<void()> undo,std::function<void()> redo){edits.emplace_back(std::move(undo),std::move(redo));});
    const auto check=[&](bool b,const char* message){++checks;if(!b)throw std::runtime_error(message);};
    const auto frame=[&](const std::function<void()>& before={}){
        ImGui::NewFrame();if(before)before();ImGui::SetNextWindowPos({20,20},ImGuiCond_Always);panel.draw(manager);ImGui::Render();
    };
    const auto activate=[&](const char* label){
        check(!GImGui->OpenPopupStack.empty(),"No popup to activate");auto* window=GImGui->OpenPopupStack.back().Window;check(window!=nullptr,"Popup window not ready");
        const auto id=window->GetID(label);
        frame([&]{auto& g=*GImGui;g.NavWindow=window;g.NavId=id;g.NavActivateId=id;g.NavActivateDownId=id;g.NavActivatePressedId=id;g.NavActivateFlags=ImGuiActivateFlags_None;});frame();frame();
    };
    const auto children=[&]{std::vector<ImGuiWindow*> out;for(auto* win:GImGui->Windows)if(win->Active&&win->ParentWindow&&std::string(win->ParentWindow->Name)=="Scene"&&(win->Flags&ImGuiWindowFlags_ChildWindow))out.push_back(win);std::sort(out.begin(),out.end(),[](auto* a,auto* b){return a->Pos.y<b->Pos.y;});return out;};
    const auto rightAt=[&](ImVec2 point){
        io.AddMousePosEvent(point.x,point.y);frame();io.AddMouseButtonEvent(1,true);frame();io.AddMouseButtonEvent(1,false);frame();frame();
    };
    const auto rightClick=[&](int group,bool blank){
        frame();auto list=children();check(!list.empty(),"Expected populated scene content area");auto* child=group==1?list.back():list.front();
        const auto* header=ImGui::FindWindowByName("Scene");
        const auto point=group==0&&blank?ImVec2(header->DC.CursorStartPos.x+150.f,header->DC.CursorStartPos.y+8.f):ImVec2(child->DC.CursorStartPos.x+(blank?150.f:20.f),child->DC.CursorStartPos.y+8.f);
        io.AddMousePosEvent(point.x,point.y);frame();io.AddMouseButtonEvent(1,true);frame();io.AddMouseButtonEvent(1,false);frame();frame();
        check(!GImGui->OpenPopupStack.empty(),"Right click did not open context menu");
    };
    const auto clickBesideInput=[&](int group){
        frame();auto list=children();const auto* child=group==1?list.back():list.front();
        // Click the icon gutter outside the text field.
        io.AddMousePosEvent(child->DC.CursorStartPos.x+8.f,child->DC.CursorStartPos.y+8.f);frame();
        io.AddMouseButtonEvent(0,true);frame();io.AddMouseButtonEvent(0,false);frame();frame();
    };
    const auto key=[&](ImGuiKey k){frame();io.AddKeyEvent(k,true);frame();io.AddKeyEvent(k,false);frame();};
    const auto replaceName=[&](const char* text){
        frame();io.AddKeyEvent(ImGuiMod_Ctrl,true);io.AddKeyEvent(ImGuiKey_A,true);frame();io.AddKeyEvent(ImGuiKey_A,false);io.AddKeyEvent(ImGuiMod_Ctrl,false);frame();key(ImGuiKey_Backspace);io.AddInputCharactersUTF8(text);frame();
    };
    frame();frame();frame();check(children().size()==1,"Empty Standard group reserved a blank content row");
    {
        auto* win=ImGui::FindWindowByName("Scene");
        rightAt({win->DC.CursorStartPos.x+50.f,win->DC.CursorStartPos.y+8.f});
        check(!GImGui->OpenPopupStack.empty(),"Standard folder creation missing");
        frame([]{ImGui::ClosePopupToLevel(0,true);});frame();
        rightAt({win->DC.CursorStartPos.x+50.f,win->DC.CursorStartPos.y+ImGui::GetFontSize()+18.f});
        check(!GImGui->OpenPopupStack.empty(),"Test folder creation missing");
        frame([]{ImGui::ClosePopupToLevel(0,true);});frame();
        // A collapsed collection owns no creation region, even below its header.
        win->StateStorage.SetInt(win->GetID("Test"),0);frame();frame();
        rightAt({win->Pos.x+win->Size.x*.5f,win->Pos.y+win->Size.y-10.f});
        check(GImGui->OpenPopupStack.empty(),"Collapsed Test collection responded below its header");
        win->StateStorage.SetInt(win->GetID("Standard"),0);frame();frame();
        rightAt({win->DC.CursorStartPos.x+150.f,win->DC.CursorStartPos.y+ImGui::GetFontSize()*2+16.f});
        check(GImGui->OpenPopupStack.empty(),"Collapsed Standard collection responded in its former region");
        rightAt({win->Pos.x+win->Size.x*.5f,win->Pos.y+win->Size.y-10.f});
        check(GImGui->OpenPopupStack.empty(),"Collapsed collections leaked a panel-wide creation region");
        win->StateStorage.SetInt(win->GetID("Standard"),1);win->StateStorage.SetInt(win->GetID("Test"),1);frame();frame();
        const auto child=children().back();const float rowY=child->DC.CursorStartPos.y+8.f;
        check(win->WindowPadding.y==4.f*ImGui::GetStyle().FontScaleDpi,"Top padding must remain compact (4 logical pixels)");
        for(const float x:{win->Pos.x+1.f,win->Pos.x+win->Size.x*.5f,win->Pos.x+win->Size.x-2.f}){
            rightAt({x,win->DC.CursorStartPos.y-win->WindowPadding.y*.5f});
            check(GImGui->OpenPopupStack.empty(),"Ambiguous space above Standard contents offered scene creation");
        }
        for(const auto point:std::vector<ImVec2>{{win->Pos.x+1.f,rowY},{win->Pos.x+win->Size.x-2.f,rowY},
            {win->Pos.x+1.f,win->Pos.y+win->Size.y-2.f},{win->Pos.x+win->Size.x-2.f,win->Pos.y+win->Size.y-2.f},
            {win->Pos.x+win->Size.x*.5f,win->Pos.y+win->Size.y-10.f},
            {child->DC.CursorStartPos.x+150.f,rowY}}){
            rightAt(point);check(!GImGui->OpenPopupStack.empty(),"Panel blank corner/padding/background missed context menu");
            frame([]{ImGui::ClosePopupToLevel(0,true);});frame();
        }
    }
    rightClick(1,false);activate("重命名");check(ImGui::GetTopMostPopupModal()==nullptr,"Rename should be inline");
    replaceName("");clickBesideInput(1);check(reloads==0&&fs::exists(folder/"Original.lua"),"Blank rename changed files");
    rightClick(1,false);activate("重命名");key(ImGuiKey_Enter);check(reloads==0&&fs::exists(folder/"Original.lua"),"Unchanged rename changed original filename");
    rightClick(1,false);activate("重命名");replaceName("Discarded");key(ImGuiKey_Escape);check(reloads==0&&!fs::exists(folder/"Discarded.lua"),"Escape rename changed files");
    rightClick(1,false);activate("重命名");replaceName("Renamed");clickBesideInput(1);
    check(reloads==1&&manager.currentName()=="Renamed","Rename did not request renamed current scene");
    check(fs::exists(folder/"Renamed.lua")&&!fs::exists(folder/"Original.lua"),"Rename did not rename actual file");
    rightClick(0,true);activate("创建新场景");check(ImGui::GetTopMostPopupModal()==nullptr,"Create should be inline");replaceName("   ");clickBesideInput(0);check(reloads==1,"Blank creation should cancel");
    rightClick(0,true);activate("创建新场景");replaceName("Renamed");key(ImGuiKey_Enter);check(reloads==1,"Duplicate name should not create");key(ImGuiKey_Escape);
    rightClick(0,true);activate("创建新场景");replaceName("Created");clickBesideInput(0);
    check(reloads==2&&manager.currentName()=="Created","Create did not open new scene");
    const auto game=LuaGameConfig::load(config);check(game.scenes.size()==2&&game.scenes.back().group==SceneGroup::Standard,"Create ignored clicked group");
    rightClick(0,false);activate("删除");check(ImGui::GetTopMostPopupModal()!=nullptr,"Delete confirmation missing");
    check(fs::exists(folder/"Standard/Created/data/scene.json")&&reloads==2,"Delete happened before confirmation");activate("取消");
    check(fs::exists(folder/"Standard/Created/data/scene.json")&&reloads==2,"Cancel delete changed files");
    rightClick(0,false);activate("删除");key(ImGuiKey_Escape);
    check(fs::exists(folder/"Standard/Created/data/scene.json")&&reloads==2&&ImGui::GetTopMostPopupModal()==nullptr,"Escape did not cancel delete confirmation");
    rightClick(0,false);activate("删除");key(ImGuiKey_Enter);
    check(reloads==3&&!fs::exists(folder/"Standard/Created/data/scene.json")&&manager.currentName()=="Renamed","Confirmed delete failed");
    check(edits.size()==3,"Create/rename/delete did not each record one undo entry");
    edits[2].first();check(fs::exists(folder/"Standard/Created/data/scene.json")&&manager.currentName()=="Created","Delete undo failed to restore file/current scene");
    const auto createdText=[](const auto& p){std::ifstream in(p,std::ios::binary);return std::string{std::istreambuf_iterator<char>(in),{}};}(folder/"Standard/Created/data/scene.json");
    edits[1].first();check(!fs::exists(folder/"Standard/Created/data/scene.json")&&manager.currentName()=="Renamed","Creation undo failed");
    edits[0].first();check(fs::exists(folder/"Original.lua")&&!fs::exists(folder/"Renamed.lua")&&manager.currentName()=="Alias","Rename undo failed");
    edits[0].second();edits[1].second();
    check(fs::exists(folder/"Standard/Created/data/scene.json")&&manager.currentName()=="Created","Create redo failed");
    {std::ifstream in(folder/"Standard/Created/data/scene.json",std::ios::binary);check(std::string{std::istreambuf_iterator<char>(in),{}}==createdText,"Redo did not preserve exact Lua bytes");}
    edits[2].second();check(!fs::exists(folder/"Standard/Created/data/scene.json"),"Delete redo failed");
    check(edits.size()==3,"Undo/redo recursively recorded commands");
    // Verify the second row is below the first and clickable across its width.
    {SceneFileCatalog catalog(config);catalog.create("Other",SceneGroup::Test);manager.load(config,"Renamed");frame();frame();
        const auto* child=children().back();check(child->Size.y>=44.f,"Two scenes did not take two rows");
        io.AddMousePosEvent(child->DC.CursorStartPos.x+180.f,child->DC.CursorStartPos.y+32.f);frame();
        io.AddMouseButtonEvent(0,true);frame();io.AddMouseButtonEvent(0,false);frame();frame();
        check(manager.currentName()=="Renamed","Single click switched scenes");
        io.AddMouseButtonEvent(0,true);frame();io.AddMouseButtonEvent(0,false);frame();frame();
        check(manager.currentName()=="Other","Double click on second scene did not switch");
        rightAt({child->DC.CursorStartPos.x+84.f,child->Pos.y+child->Size.y+8.f});
        check(!GImGui->OpenPopupStack.empty(),"Blank below rows missed creation menu");activate("创建新场景");
        replaceName("GapCreated");key(ImGuiKey_Enter);
        const auto entries=LuaGameConfig::load(config).scenes;check(entries.back().name=="GapCreated"&&entries.back().group==SceneGroup::Test,"Blank-space menu selected wrong group");
    }
    rightClick(1,false);activate("删除");check(fs::exists(folder/"Renamed.lua"),"Keypad delete happened before confirmation");
    key(ImGuiKey_KeypadEnter);check(!fs::exists(folder/"Renamed.lua")&&ImGui::GetTopMostPopupModal()==nullptr,"Keypad Enter did not confirm deletion");
    {SceneFileCatalog catalog(config);catalog.create("Native",SceneGroup::Standard);manager.load(config,"Native");frame();frame();}
    int confirmations=0;bool confirmDelete=false;
    panel.setDeleteConfirmation([&](const std::string& name){check(!GImGui->WithinFrameScope,"native confirmation ran inside ImGui frame");check(name=="Native","native confirmation selected wrong scene");++confirmations;return confirmDelete;});
    rightClick(0,false);activate("删除");check(ImGui::GetTopMostPopupModal()==nullptr&&confirmations==0,"native delete incorrectly opened ImGui modal or ran immediately");
    panel.processPendingDialogs(manager);check(confirmations==1&&fs::exists(folder/"Standard/Native/data/scene.json"),"native cancellation deleted scene");
    confirmDelete=true;rightClick(0,false);activate("删除");panel.processPendingDialogs(manager);
    check(confirmations==2&&!fs::exists(folder/"Standard/Native/data/scene.json"),"native acceptance did not delete scene");
    edits.back().first();check(fs::exists(folder/"Standard/Native/data/scene.json"),"native deletion undo failed");
    panel.setLeaveGuard([]{return false;});rightClick(0,false);activate("删除");panel.processPendingDialogs(manager);
    check(confirmations==3&&fs::exists(folder/"Standard/Native/data/scene.json"),"native deletion ignored unsaved leave guard");
    panel.setLeaveGuard({});edits.back().second();check(!fs::exists(folder/"Standard/Native/data/scene.json"),"native deletion redo failed");
    ImGui::DestroyContext();std::cout<<"PASS: "<<checks<<" production ScenePanel right-click/folder rows/click-away commit/inline input/blank preservation/Escape/delete confirmation checks with real file transactions, CPU ImGui only\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"ScenePanel UI test: "<<e.what()<<'\n';return 1;}
