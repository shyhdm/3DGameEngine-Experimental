#pragma once
#include "Rendering/Preview/PrefabPreviewRenderer.h"
#include "Imgui/MaterialEditor.h"
#include <imgui.h>
#include <imgui_stdlib.h>
#include <cfloat>

namespace engine {
class PrefabPreview final {
public:
    void open(const Prefab& prefab) {
        draft_=prefab;open_=true;center_=true;refresh_=true;error_.clear();
        yaw_=.6f;pitch_=.3f;zoom_=1;
    }
    void draw() {
        if(!open_)return;
        const auto* viewport=ImGui::GetMainViewport();
        const float dpi=ImGui::GetStyle().FontScaleDpi;
        if(center_) {
            ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x+viewport->WorkSize.x*.5f,viewport->WorkPos.y+viewport->WorkSize.y*.5f),ImGuiCond_Always,ImVec2(.5f,.5f));
            ImGui::SetNextWindowSize(ImVec2(std::min(1040*dpi,viewport->WorkSize.x*.94f),std::min(680*dpi,viewport->WorkSize.y*.94f)),ImGuiCond_Always);
            ImGui::SetNextWindowFocus();center_=false;
        }
        ImGui::SetNextWindowSizeConstraints(ImVec2(std::min(680*dpi,viewport->WorkSize.x*.9f),std::min(420*dpi,viewport->WorkSize.y*.9f)),ImVec2(FLT_MAX,FLT_MAX));
        if(ImGui::Begin("Prefab Preview",&open_,ImGuiWindowFlags_NoDocking)) {
            if(refresh_) refresh();
            if(ImGui::BeginTable("PreviewLayout",2,ImGuiTableFlags_Resizable|ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn("Preview",ImGuiTableColumnFlags_WidthStretch,1.7f);
                ImGui::TableSetupColumn("Parameters",ImGuiTableColumnFlags_WidthStretch,1.f);
                ImGui::TableNextColumn();
                if(ImGui::BeginChild("PreviewView",ImVec2(0,0))) {
                    ImGui::TextWrapped("模型资源：%s",draft_.modelName.c_str());
                    if(renderer_) {
                        ImGui::Text("顶点数：%zu    三角形数：%zu",renderer_->vertices(),renderer_->triangles());
                        const auto d=renderer_->dimensions();ImGui::Text("尺寸：%.3f × %.3f × %.3f",d.x,d.y,d.z);
                        const auto size=ImGui::GetContentRegionAvail();
                        if(size.x>1 && size.y>1) {
                            const auto position=ImGui::GetCursorScreenPos();
                            ImGui::InvisibleButton("OrbitModel",size,ImGuiButtonFlags_MouseButtonLeft|ImGuiButtonFlags_MouseButtonRight);
                            if(ImGui::IsItemActive() && (ImGui::IsMouseDragging(ImGuiMouseButton_Left,0)||ImGui::IsMouseDragging(ImGuiMouseButton_Right,0))) {
                                const auto delta=ImGui::GetIO().MouseDelta;yaw_-=delta.x*.009f;pitch_=std::clamp(pitch_+delta.y*.009f,-1.35f,1.35f);
                            }
                            if(ImGui::IsItemHovered()) zoom_=std::clamp(zoom_*std::exp(-ImGui::GetIO().MouseWheel*.12f),.45f,4.f);
                            try {
                                const auto scale=ImGui::GetIO().DisplayFramebufferScale;
                                const auto texture=renderer_->render(draft_,static_cast<int>(size.x*scale.x),static_cast<int>(size.y*scale.y),yaw_,pitch_,zoom_);
                                ImGui::GetWindowDrawList()->AddImage(ImTextureRef(static_cast<ImTextureID>(texture)),position,ImVec2(position.x+size.x,position.y+size.y),ImVec2(0,1),ImVec2(1,0));
                            } catch(const std::exception& e) {error_="预览绘制失败，请检查模型资源。";std::fprintf(stderr,"Preview: %s\n",e.what());}
                        }
                    }
                }
                ImGui::EndChild();
                ImGui::TableNextColumn();
                const float footer=ImGui::GetFrameHeightWithSpacing()+ImGui::GetTextLineHeightWithSpacing()*2;
                if(ImGui::BeginChild("PrefabParameters",ImVec2(0,std::max(40.f,ImGui::GetContentRegionAvail().y-footer)))) {
                    ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x*.60f);
                    ImGui::InputText("名称",&draft_.name);
                    if(ImGui::InputText("模型资源",&draft_.modelName,ImGuiInputTextFlags_EnterReturnsTrue)) refresh_=true;
                    if(ImGui::IsItemDeactivatedAfterEdit()) refresh_=true;
                    int modelIndex=draft_.model==ModelType::Imported?7:static_cast<int>(draft_.model);
                    if(ImGui::Combo("模型类型",&modelIndex,"方块\0平面\0球体\0圆柱\0圆锥\0胶囊\0圆环\0导入模型\0")) {
                        if(modelIndex<7){draft_.modelName=Object::ModelName(static_cast<ModelType>(modelIndex));refresh_=true;}
                        else {draft_.model=ModelType::Imported;draft_.modelName="Models/";refresh_=false;error_.clear();}
                    }
                    int collision=static_cast<int>(draft_.collision);
                    if(ImGui::Combo("碰撞形状",&collision,"方盒\0球体\0平面\0圆柱\0圆锥\0胶囊\0圆环\0自动凸包\0"))draft_.collision=static_cast<BodyShape>(collision);
                    ImGui::BeginDisabled(draft_.groundSlab);
                    ImGui::Checkbox("静态",&draft_.isStatic);
                    ImGui::EndDisabled();
                    ImGui::BeginDisabled(draft_.isStatic||draft_.groundSlab);
                    ImGui::DragFloat("密度",&draft_.density,.05f,.0001f,1000000.f,"%.3f",ImGuiSliderFlags_AlwaysClamp);
                    ImGui::EndDisabled();
                    int limit=draft_.maxVertices;
                    ImGui::BeginDisabled(draft_.collision!=BodyShape::ConvexMesh);
                    if(ImGui::DragInt("凸包顶点上限",&limit,1,4,255,"%d",ImGuiSliderFlags_AlwaysClamp))draft_.maxVertices=static_cast<physx::PxU16>(limit);
                    ImGui::EndDisabled();
                    MaterialEditor::draw(draft_.material,draft_.color,draft_.surface);
                    ImGui::PopItemWidth();
                }
                ImGui::EndChild();
                if(ImGui::Button("恢复默认")) {
                    if(const auto* value=Prefab::defaults(draft_.templateId)){draft_=*value;refresh_=true;error_.clear();}
                }
                ImGui::SameLine();
                if(ImGui::Button("保存")) {
                    try {draft_=Prefab::prepare(draft_);Prefab::save(draft_);refresh_=true;error_="已保存到运行缓存";}
                    catch(const std::exception& e){error_="保存失败，请检查名称是否重复、模型路径及参数是否有效。";std::fprintf(stderr,"Save prefab: %s\n",e.what());}
                }
                if(!error_.empty())ImGui::TextWrapped("%s",error_.c_str());
                ImGui::EndTable();
            }
        }
        ImGui::End();
    }
private:
    Prefab draft_;bool open_=false,center_=false,refresh_=false;
    float yaw_=.6f,pitch_=.3f,zoom_=1;
    std::string error_;std::unique_ptr<PrefabPreviewRenderer> renderer_;
    void refresh() {
        refresh_=false;
        try {
            draft_=Prefab::prepare(draft_);
            if(!renderer_)renderer_=std::make_unique<PrefabPreviewRenderer>(Prefab::assetsDirectory());
            renderer_->setModel(draft_);
        } catch(const std::exception& e){error_="模型加载失败，请检查资源路径和文件内容。";std::fprintf(stderr,"Load preview: %s\n",e.what());}
    }
};
} // namespace engine
