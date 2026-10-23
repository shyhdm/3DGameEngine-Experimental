#pragma once
#include "Core/EditorPresentation.h"
#include "Imgui/PresentationWidgets.h"
#include "Scene/SceneManager.h"
#include "Editor/SceneFileCatalog.h"
#include <imgui.h>
#include <array>
#include <cfloat>
#include <cstdio>
#include <functional>

namespace engine {
class ScenePanel final {
    enum class Action {None,Create,Rename,Delete};
    std::unique_ptr<SceneFileCatalog> files_;
    using Sync=std::function<void(const std::string&,const std::string&,const std::string&)>;
    using Record=std::function<void(std::string,std::function<void()>,std::function<void()>)>;
    Sync sync_;Record record_;
    std::function<bool()> leaveGuard_;
    std::function<bool(const std::string&)> deleteConfirmation_;
    void finishFileEdit(const SceneFileCatalog::Document& before,const std::string& beforeCurrent,const std::string& afterCurrent,const std::string& from={},const std::string& to={}){
        auto change=std::make_shared<const SceneFileCatalog::Change>(SceneFileCatalog::difference(before,files_->capture()));
        sync_(afterCurrent,from,to);
        if(record_)record_("scene-files",[this,change,beforeCurrent,from,to]{cancelEdit();files_->restore(*change,false);sync_(from.empty()?beforeCurrent:std::string{},to,from);},[this,change,afterCurrent,from,to]{cancelEdit();files_->restore(*change,true);sync_(from.empty()?afterCurrent:std::string{},from,to);});
    }
    Action action_=Action::None;
    SceneGroup group_=SceneGroup::Test,contextGroup_=SceneGroup::Test;
    std::string selected_,error_,syncError_;
    std::array<char,256> name_{};
    bool open_=false,focus_=false,inputActive_=false,inputDrawn_=false;
    void prepare(Action action,SceneGroup group,const std::string& scene={}) {
        try {
            selected_=scene;group_=group;action_=action;error_.clear();inputActive_=false;
            const auto name=action==Action::Create?files_->suggestedName():scene;
            std::snprintf(name_.data(),name_.size(),"%s",name.c_str());
            open_=action==Action::Delete;focus_=true;
        }catch(const std::exception& e){error_=e.what();action_=action;open_=action==Action::Delete;focus_=true;}
    }
    void cancelEdit(){open_=false;action_=Action::None;error_.clear();focus_=false;inputActive_=false;}
    void commitName(SceneManager& scenes){
        if(std::string_view(name_.data()).find_first_not_of(" \t\r\n")==std::string_view::npos){cancelEdit();return;}
        try{
            const auto name=SceneFileCatalog::normalizeName(name_.data());
            if(action_==Action::Rename&&name==selected_){cancelEdit();return;}
            if(action_==Action::Create&&leaveGuard_&&!leaveGuard_())return;
            const auto before=files_->capture();const auto current=scenes.currentName();
            const auto from=action_==Action::Rename?selected_:std::string{};
            const auto next=action_==Action::Create?files_->create(name,group_):files_->rename(selected_,name,scenes.currentName());
            cancelEdit();finishFileEdit(before,current,next,from,from.empty()?std::string{}:name);
        }catch(const std::exception& e){error_=e.what();}
    }
    void nameInput(SceneManager& scenes,float width){
        inputDrawn_=true;
        const bool wasActive=inputActive_;
        ImGui::SetNextItemWidth(width);
        if(focus_){ImGui::SetKeyboardFocusHere();focus_=false;}
        const bool enter=ImGui::InputText("##SceneName",name_.data(),name_.size(),ImGuiInputTextFlags_AutoSelectAll|ImGuiInputTextFlags_EnterReturnsTrue);
        const bool focused=ImGui::IsItemActive()||ImGui::IsItemFocused();
        inputActive_=ImGui::IsItemActive();
        const bool deactivated=ImGui::IsItemDeactivated();
        if(ImGui::IsItemEdited())error_.clear();
        if((wasActive||focused)&&ImGui::IsKeyPressed(ImGuiKey_Escape)){cancelEdit();return;}
        if(enter||(wasActive&&deactivated))commitName(scenes);
    }
    void dialog(SceneManager& scenes){
        if(deleteConfirmation_)return;
        const char* title="删除场景###SceneFileDialog";
        if(open_){ImGui::OpenPopup(title);open_=false;}
        const auto* viewport=ImGui::GetMainViewport();
        ImGui::SetNextWindowPos({viewport->Pos.x+viewport->Size.x*.5f,viewport->Pos.y+viewport->Size.y*.5f},ImGuiCond_Appearing,{.5f,.5f});
        if(!ImGui::BeginPopupModal(title,nullptr,ImGuiWindowFlags_AlwaysAutoResize))return;
        ImGui::Text("确定删除场景“%s”及其 Lua 文件？",selected_.c_str());
        if(!error_.empty()){ImGui::PushTextWrapPos(ImGui::GetCursorPosX()+380*ImGui::GetStyle().FontScaleDpi);ImGui::TextColored(ImVec4(1,.45f,.35f,1),"%s",error_.c_str());ImGui::PopTextWrapPos();}
        const bool deleteClicked=ImGui::Button("删除");ImGui::SetItemDefaultFocus();ImGui::SameLine();
        const bool cancelClicked=ImGui::Button("取消");
        const bool keyboard=ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)&&!ImGui::IsWindowAppearing();
        const bool enter=keyboard&&(ImGui::IsKeyPressed(ImGuiKey_Enter,false)||ImGui::IsKeyPressed(ImGuiKey_KeypadEnter,false));
        const bool cancelKey=keyboard&&ImGui::IsKeyPressed(ImGuiKey_Escape,false);
        // Enter on an explicitly focused Cancel still cancels; opening the popup
        // with Enter must not also confirm it on the same key press.
        const bool cancel=cancelClicked||cancelKey||(enter&&ImGui::IsItemFocused());
        if(cancel){ImGui::CloseCurrentPopup();cancelEdit();}
        if((deleteClicked||enter)&&action_==Action::Delete)try{
            const auto current=scenes.currentName();
            if(selected_==current&&leaveGuard_&&!leaveGuard_()){ImGui::EndPopup();return;}
            const auto before=files_->capture();
            const auto next=files_->erase(selected_,current);
            ImGui::CloseCurrentPopup();cancelEdit();finishFileEdit(before,current,next);
        }catch(const std::exception& e){error_=e.what();}
        ImGui::EndPopup();
    }
public:
    void setDeleteConfirmation(std::function<bool(const std::string&)> confirm){deleteConfirmation_=std::move(confirm);}
    // Process native modal UI after ImGui rendering, then record the same file transaction.
    void processPendingDialogs(SceneManager& scenes){
        if(!files_||!deleteConfirmation_||action_!=Action::Delete||!open_)return;
        open_=false;
        try{
            if(!deleteConfirmation_(selected_)){cancelEdit();return;}
            const auto current=scenes.currentName();
            if(selected_==current&&leaveGuard_&&!leaveGuard_()){cancelEdit();return;}
            const auto before=files_->capture();const auto next=files_->erase(selected_,current);
            cancelEdit();finishFileEdit(before,current,next);
        }catch(const std::exception& e){cancelEdit();error_=e.what();}
    }
    void setLeaveGuard(std::function<bool()> guard){leaveGuard_=std::move(guard);}
    void setSyncError(std::string error){syncError_=std::move(error);}
    void configure(const std::filesystem::path& config,Sync sync,Record record={}){files_=std::make_unique<SceneFileCatalog>(config);sync_=std::move(sync);record_=std::move(record);}
    void draw(SceneManager& scenes) {
        inputDrawn_=false;
        const float scale=ImGui::GetStyle().FontScaleDpi;
        PresentationWidgets::initialSize("ScenePanel",ImVec2(EditorPresentation::number("presentation/ScenePanel/ImVec2/layout/x/1",300)*scale,EditorPresentation::number("presentation/ScenePanel/ImVec2/layout/y/1",260)*scale));
        ImGui::SetNextWindowSizeConstraints(ImVec2(EditorPresentation::number("presentation/ScenePanel/ImVec2/layout/x/2",180)*scale,EditorPresentation::number("presentation/ScenePanel/ImVec2/layout/y/2",100)*scale),ImVec2(FLT_MAX,FLT_MAX));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2(ImGui::GetStyle().WindowPadding.x,4*scale));
        const bool visible=ImGui::Begin(EditorPresentation::label("presentation/ScenePanel/text/Scene","Scene").c_str(),nullptr,ImGuiWindowFlags_NoFocusOnAppearing);
        ImGui::PopStyleVar();
        if(visible) {
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,ImVec2(EditorPresentation::number("presentation/ScenePanel/ImVec2/layout/x/3",8)*scale,EditorPresentation::number("presentation/ScenePanel/ImVec2/layout/y/3",2)*scale));
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding,4*scale);
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,ImVec2(EditorPresentation::number("presentation/ScenePanel/ImVec2/layout/x/4",8)*scale,EditorPresentation::number("presentation/ScenePanel/ImVec2/layout/y/4",6)*scale));
            const auto names=scenes.names();
            const auto mouse=ImGui::GetMousePos();bool overControl=false;
            std::array<float,2> regionStart{},regionEnd{};
            std::array<bool,2> regionOpen{};
            for(const auto group:{SceneGroup::Standard,SceneGroup::Test}) {
                if(action_==Action::Create&&group_==group)ImGui::SetNextItemOpen(true);
                const bool expanded=ImGui::CollapsingHeader(sceneGroupName(group),ImGuiTreeNodeFlags_DefaultOpen);
                const int region=group==SceneGroup::Standard?0:1;
                if(region)regionEnd[region-1]=ImGui::GetItemRectMin().y;
                regionStart[region]=ImGui::GetItemRectMax().y;
                regionEnd[region]=ImGui::GetWindowPos().y+ImGui::GetWindowSize().y;
                regionOpen[region]=expanded;
                overControl|=ImGui::IsMouseHoveringRect(ImGui::GetItemRectMin(),ImGui::GetItemRectMax());
                ImGui::PushID(static_cast<int>(group));
                const bool hasScenes=std::any_of(names.begin(),names.end(),[&](const auto& name){return scenes.group(name)==group;});
                if(!expanded||(!hasScenes&&!(action_==Action::Create&&group_==group))){ImGui::PopID();continue;}
                ImGui::BeginChild("SceneGroupContents",ImVec2(0,0),ImGuiChildFlags_AutoResizeY|ImGuiChildFlags_AlwaysAutoResize,ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse);
                const float available=ImGui::GetContentRegionAvail().x;
                const float right=ImGui::GetCursorScreenPos().x+available;
                bool first=true;
                for(const auto& name:names) {
                    if(scenes.group(name)!=group)continue;
                    const bool editing=action_==Action::Rename&&selected_==name;
                    const float width=std::min(available,std::max(80*scale,ImGui::CalcTextSize(name.c_str()).x+16*scale));
                    if(!first&&ImGui::GetItemRectMax().x+ImGui::GetStyle().ItemSpacing.x+width<=right)ImGui::SameLine();
                    ImGui::PushID(name.c_str());
                    if(editing)nameInput(scenes,width);
                    else{
                        const bool current=name==scenes.currentName();
                        if(current)ImGui::PushStyleColor(ImGuiCol_Button,ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
                        const bool switchScene=ImGui::Button(name.c_str(),ImVec2(width,EditorPresentation::number("presentation/ScenePanel/ImVec2/layout/y/5",22)*scale));
                        if(current)ImGui::PopStyleColor();
                        if(switchScene)scenes.requestSwitch(name,current);
                        if(files_&&ImGui::BeginPopupContextItem("SceneActions")){
                            if(ImGui::MenuItem("重命名"))prepare(Action::Rename,group,name);
                            if(ImGui::MenuItem("删除"))prepare(Action::Delete,group,name);
                            ImGui::EndPopup();
                        }
                    }
                    overControl|=ImGui::IsMouseHoveringRect(ImGui::GetItemRectMin(),ImGui::GetItemRectMax());
                    ImGui::PopID();first=false;
                }
                if(action_==Action::Create&&group_==group){
                    const float width=std::min(available,std::max(80*scale,ImGui::CalcTextSize(name_.data()).x+16*scale));
                    if(!first&&ImGui::GetItemRectMax().x+ImGui::GetStyle().ItemSpacing.x+width<=right)ImGui::SameLine();
                    ImGui::PushID("CreateScene");nameInput(scenes,width);ImGui::PopID();
                    overControl|=ImGui::IsMouseHoveringRect(ImGui::GetItemRectMin(),ImGui::GetItemRectMax());
                }
                if(action_!=Action::Delete&&group_==group&&!error_.empty()){
                    ImGui::PushTextWrapPos(ImGui::GetCursorPosX()+available);ImGui::TextColored(ImVec4(1,.45f,.35f,1),"%s",error_.c_str());ImGui::PopTextWrapPos();
                }
                ImGui::EndChild();ImGui::PopID();
            }
            if(!syncError_.empty())ImGui::TextWrapped("%s",syncError_.c_str());
            // Each expanded collection owns only the span below its header, ending
            // at the next header (or panel bottom). Padding above the first is unowned.
            bool insideGroup=false;SceneGroup blankGroup=SceneGroup::Test;
            for(int region=0;region<2;++region)if(regionOpen[region]&&mouse.y>=regionStart[region]&&mouse.y<regionEnd[region]){
                insideGroup=true;blankGroup=region?SceneGroup::Test:SceneGroup::Standard;break;
            }
            if(files_&&insideGroup&&!overControl&&ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows)&&
                ImGui::IsMouseReleased(ImGuiMouseButton_Right)&&!ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopupId)){
                contextGroup_=blankGroup;ImGui::OpenPopup("SceneBlankActions");
            }
            if(files_&&ImGui::BeginPopup("SceneBlankActions")){
                if(ImGui::MenuItem("创建新场景"))prepare(Action::Create,contextGroup_);
                ImGui::EndPopup();
            }
            ImGui::PopStyleVar(3);
            if(files_)dialog(scenes);
        }
        ImGui::End();
        // A collapsed group/window no longer submits its active input.
        if(!inputDrawn_&&inputActive_){
            if(ImGui::IsKeyPressed(ImGuiKey_Escape))cancelEdit();
            else if(ImGui::IsMouseClicked(ImGuiMouseButton_Left)){inputActive_=false;commitName(scenes);}
        }
    }
};
}
