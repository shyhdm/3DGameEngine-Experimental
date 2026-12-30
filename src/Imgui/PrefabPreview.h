#pragma once
#include "Imgui/ClothParameterEditor.h"
#include "Core/EditorPresentation.h"
#include "Rendering/Preview/PrefabPreviewRenderer.h"
#include "Editor/EditorHistory.h"
#include "Imgui/MaterialEditor.h"
#include "Imgui/CheckboxFlow.h"
#include "Imgui/CollisionEditor.h"
#include "Imgui/PrefabPhysicsEditor.h"
#include "Imgui/ScaleEditor.h"
#include <imgui.h>
#include <imgui_stdlib.h>
#include <cfloat>
#include <cstdio>
#include <tuple>

namespace engine {
class PrefabPreview final {
public:
    void open(const Prefab& prefab) {
        draft_=prefab;draft_.initializeParameters();
        const auto* base=Prefab::defaults(draft_.templateId);
        defaults_=base?*base:draft_;defaults_.initializeParameters();
        selectedNode_=-1;open_=true;center_=true;refresh_=true;error_.clear();
        yaw_=.6f;pitch_=.3f;zoom_=1;collisionJobs_.clear();
    }
    void draw(LightingModel lighting=LightingModel::CookTorranceGGX,float exposureEV=0.76f,float environmentStrength=0.60f,bool rayTracing=false,const RayTracingSettings& rayParameters={},const CausticSettings& caustics={},const BloomSettings& bloom={false},const PreviewIllumination& illumination={}) {
        if(!open_)return;
        if(refresh_){
            refresh(illumination.lighting);
            if(auto& shader=illumination.lighting){
                auto hint=[&](const auto& m){shader->anticipate(Material::surfaceMask(m,true,m.diamond));};
                hint(draft_.material);
                for(const auto& slot:draft_.materialSlots)hint(slot.material);
            }
        }
        std::optional<Prefab> before;
        EditorHistory::ValueEdit edit([&]{if(!before)before=draft_;renderDirty_=true;});
        const auto* viewport=ImGui::GetMainViewport();
        const float dpi=ImGui::GetStyle().FontScaleDpi;
        if(center_) {
            ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x+viewport->WorkSize.x*EditorPresentation::number("presentation/PrefabPreview/ImVec2/layout/x/1",.5f),viewport->WorkPos.y+viewport->WorkSize.y*EditorPresentation::number("presentation/PrefabPreview/ImVec2/layout/y/1",.5f)),ImGuiCond_Always,ImVec2(EditorPresentation::number("presentation/PrefabPreview/ImVec2/layout/x/2",.5f),EditorPresentation::number("presentation/PrefabPreview/ImVec2/layout/y/2",.5f)));
            ImGui::SetNextWindowSize(ImVec2(std::min(EditorPresentation::number("presentation/PrefabPreview/ImVec2/layout/x/3",1040)*dpi,viewport->WorkSize.x*EditorPresentation::number("presentation/PrefabPreview/ImVec2/layout/x/4",.94f)),std::min(EditorPresentation::number("presentation/PrefabPreview/ImVec2/layout/y/3",680)*dpi,viewport->WorkSize.y*EditorPresentation::number("presentation/PrefabPreview/ImVec2/layout/y/4",.94f))),ImGuiCond_Always);
            ImGui::SetNextWindowFocus();center_=false;
        }
        ImGui::SetNextWindowSizeConstraints(ImVec2(std::min(EditorPresentation::number("presentation/PrefabPreview/ImVec2/layout/x/5",680)*dpi,viewport->WorkSize.x*EditorPresentation::number("presentation/PrefabPreview/ImVec2/layout/x/6",.9f)),std::min(EditorPresentation::number("presentation/PrefabPreview/ImVec2/layout/y/5",420)*dpi,viewport->WorkSize.y*EditorPresentation::number("presentation/PrefabPreview/ImVec2/layout/y/6",.9f))),ImVec2(FLT_MAX,FLT_MAX));
        if(ImGui::Begin(EditorPresentation::label("presentation/PrefabPreview/text/Prefab Preview","Prefab Preview").c_str(),&open_,ImGuiWindowFlags_NoDocking)) {
            if(renderer_&&renderer_->tickAnimation(ImGui::GetIO().DeltaTime))renderDirty_=true;

            if(ImGui::BeginTable("PreviewLayout",2,ImGuiTableFlags_Resizable|ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn("Preview",ImGuiTableColumnFlags_WidthStretch,1.7f);
                ImGui::TableSetupColumn("Parameters",ImGuiTableColumnFlags_WidthStretch,1.f);
                ImGui::TableNextColumn();
                if(ImGui::BeginChild("PreviewView",ImVec2(0,0))) {
                    const float controls=ImGui::GetFrameHeight()*3+ImGui::CalcTextSize("地面线框只显示碰撞网格").x+ImGui::GetStyle().ItemInnerSpacing.x*3+ImGui::GetStyle().ItemSpacing.x*2;
                    const float headerHeight=std::max(ImGui::GetTextLineHeightWithSpacing()*3,ImGui::GetFrameHeightWithSpacing()*2);
                    const float leftWidth=std::max(1.f,ImGui::GetContentRegionAvail().x-controls-ImGui::GetStyle().ItemSpacing.x);
                    if(ImGui::BeginChild("ModelInformation",ImVec2(leftWidth,headerHeight),ImGuiChildFlags_None,ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse)) {
                        ImGui::Text("模型资源：%s",draft_.modelName.c_str());
                        if(ImGui::IsItemHovered())ImGui::SetTooltip("%s",draft_.modelName.c_str());
                        if(renderer_) {
                            ImGui::Text("顶点数：%zu    三角形数：%zu",renderer_->vertices(),renderer_->triangles());
                            ImGui::SameLine();
                            const auto count=renderer_->collisionTriangles();
                            if(count)ImGui::Text("碰撞网格三角形数：%zu",*count);
                            else ImGui::TextUnformatted(EditorPresentation::text("presentation/PrefabPreview/text/碰撞网格三角形数：—","碰撞网格三角形数：—").c_str());
                            if(ImGui::IsItemHovered())ImGui::SetTooltip("%s",EditorPresentation::text("presentation/PrefabPreview/text/统计碰撞网格表面的三角形；方盒计 12，球体和胶囊等解析形状不计入。","统计碰撞网格表面的三角形；方盒计 12，球体和胶囊等解析形状不计入。").c_str() );
                            const auto d=renderer_->dimensions();ImGui::Text("尺寸：%.3f × %.3f × %.3f",d.x,d.y,d.z);
                        }
                    }
                    ImGui::EndChild();ImGui::SameLine();
                    if(ImGui::BeginChild("PreviewDisplayOptions",ImVec2(controls,headerHeight),ImGuiChildFlags_None,ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse)) {
                        EditWidgets::parameter(showGround_,true,ImGui::Checkbox(EditorPresentation::label("presentation/PrefabPreview/text/地面","地面").c_str(),&showGround_));ImGui::SameLine();EditWidgets::parameter(wireframe_,false,ImGui::Checkbox(EditorPresentation::label("presentation/PrefabPreview/text/线框","线框").c_str(),&wireframe_));ImGui::SameLine();
                        const float collisionX=ImGui::GetCursorPosX();
                        EditWidgets::parameter(showCollision_,false,ImGui::Checkbox(EditorPresentation::label("presentation/PrefabPreview/text/碰撞网格","碰撞网格").c_str(),&showCollision_));
                        if(!showCollision_)collisionOnly_=false;
                        ImGui::SetCursorPosX(collisionX);ImGui::BeginDisabled(!showCollision_);
                        EditWidgets::parameter(collisionOnly_,false,ImGui::Checkbox(EditorPresentation::label("presentation/PrefabPreview/text/只显示碰撞网格","只显示碰撞网格").c_str(),&collisionOnly_));ImGui::EndDisabled();
                    }
                    ImGui::EndChild();
                    if(renderer_&&renderDirty_&&!TextureResources::prepareModel(draft_)){
                        ImGui::TextUnformatted("正在加载预览贴图…");
                    }else if(renderer_) {
                        if(!renderer_->collisionError().empty())ImGui::TextWrapped("%s",renderer_->collisionError().c_str());
                        const auto size=ImGui::GetContentRegionAvail();
                        if(size.x>1 && size.y>1) {
                            const auto position=ImGui::GetCursorScreenPos();
                            ImGui::InvisibleButton("OrbitModel",size,ImGuiButtonFlags_MouseButtonLeft|ImGuiButtonFlags_MouseButtonRight|ImGuiButtonFlags_MouseButtonMiddle);
                            if(ImGui::IsItemActive() && (ImGui::IsMouseDragging(ImGuiMouseButton_Left,0)||ImGui::IsMouseDragging(ImGuiMouseButton_Right,0)||ImGui::IsMouseDragging(ImGuiMouseButton_Middle,0))) {
                                const auto delta=ImGui::GetIO().MouseDelta;
                                const float turn=glm::radians(360.f);
                                yaw_=std::remainder(yaw_-delta.x*.009f,turn);
                                pitch_=std::remainder(pitch_+delta.y*.009f,turn);
                            }
                            if(ImGui::IsItemHovered()&&ImGui::GetIO().MouseWheel!=0) {
                                zoom_=std::clamp(zoom_*std::exp(-ImGui::GetIO().MouseWheel*.12f),.15f,4.f);
                            }
                            try {
                                const auto scale=ImGui::GetIO().DisplayFramebufferScale;
                                const RenderState state{std::clamp(static_cast<int>(size.x*scale.x),64,2048),std::clamp(static_cast<int>(size.y*scale.y),64,2048),yaw_,pitch_,zoom_,lighting,exposureEV,environmentStrength,showGround_,wireframe_,showCollision_,!ImGui::IsAnyItemActive(),collisionOnly_,rayTracing,rayParameters,caustics,bloom,illumination};
                                if(renderDirty_||!rendered_||*rendered_!=state||renderer_->collisionPending()||(rayTracing&&!wireframe_&&!collisionOnly_&&renderer_->rayTracingPending())||animatedMaterial(lighting)) {
                                    renderer_->render(draft_,std::get<0>(state),std::get<1>(state),yaw_,pitch_,zoom_,lighting,exposureEV,environmentStrength,showGround_,wireframe_,showCollision_,!ImGui::IsAnyItemActive(),collisionOnly_,rayTracing,rayParameters,caustics,bloom,illumination);
                                    rendered_=state;renderDirty_=false;
                                }
                                const auto texture=renderer_->texture();
                                ImGui::GetWindowDrawList()->AddImage(ImTextureRef(static_cast<ImTextureID>(texture)),position,ImVec2(position.x+size.x,position.y+size.y),ImVec2(0,1),ImVec2(1,0));
                            } catch(const std::exception& e) {error_="预览绘制失败，请检查模型资源。";std::fprintf(stderr,"Preview: %s\n",e.what());}
                        }
                    }
                }
                ImGui::EndChild();
                ImGui::TableNextColumn();
                const float footer=ImGui::GetFrameHeightWithSpacing()+ImGui::GetTextLineHeightWithSpacing()*2;
                if(ImGui::BeginChild("PrefabParameters",ImVec2(0,std::max(EditorPresentation::number("presentation/PrefabPreview/ImVec2/layout/y/7",40.f),ImGui::GetContentRegionAvail().y-footer)))) {
                    ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x*EditorPresentation::number("presentation/PrefabPreview/PushItemWidth/layout/width/1",.60f));
                    previewAnimationControls();
                    EditWidgets::parameter(draft_.name,defaults_.name,EditWidgets::InputText(EditorPresentation::label("presentation/PrefabPreview/text/名称","名称").c_str(),&draft_.name));
                    const auto multiSelectionControl=[&]{
                        bool value=draft_.groundSlab||draft_.disableMultiSelection;
                        ImGui::BeginDisabled(draft_.groundSlab||(selectedNode_>=0&&draft_.imported&&!draft_.imported->parts.empty()));
                        if(EditWidgets::parameter(value,defaults_.disableMultiSelection,EditWidgets::Checkbox(EditorPresentation::label("presentation/PrefabPreview/text/禁止多选","禁止多选").c_str(),&value)))draft_.disableMultiSelection=value;
                        ImGui::EndDisabled();
                    };
                    ImGui::BeginDisabled(draft_.deformableSurface);
                    EditWidgets::InputText(EditorPresentation::label("presentation/PrefabPreview/text/模型资源","模型资源").c_str(),&draft_.modelName);
                    if(EditWidgets::resetOnRightClick(draft_.modelName,defaults_.modelName)||ImGui::IsItemDeactivatedAfterEdit()) refresh_=true;
                    int modelIndex=draft_.model==ModelType::Imported?static_cast<int>(ModelType::Imported):static_cast<int>(draft_.model);
                    if(EditWidgets::parameter(modelIndex,int(defaults_.model),EditWidgets::Combo(EditorPresentation::label("presentation/PrefabPreview/text/模型类型","模型类型").c_str(),&modelIndex,"方块\0平面\0球体\0圆柱\0圆锥\0胶囊\0圆环\0三棱柱\0导入模型\0"))) {
                        if(EditWidgets::resetRequested()){draft_.modelName=defaults_.modelName;refresh_=true;}
                        else if(modelIndex<static_cast<int>(ModelType::Imported)){draft_.modelName=Object::ModelName(static_cast<ModelType>(modelIndex));refresh_=true;}
                        else {draft_.model=ModelType::Imported;draft_.modelName="Models/";refresh_=false;error_.clear();}
                    }
                    ImGui::EndDisabled();
                    const bool assembly=draft_.imported&&!draft_.imported->parts.empty();
                    draft_.initializeParameters();
                    if(selectedNode_>=static_cast<int>(draft_.nodePhysics.size()))selectedNode_=-1;
                    if(draft_.deformableSurface){
                        auto info=[](const char* label,const char* value){
                            char text[64];std::snprintf(text,sizeof(text),"%s",value);
                            ImGui::InputText(label,text,sizeof(text),ImGuiInputTextFlags_ReadOnly);
                        };
                        info("类型",draft_.isStatic?"静态表面软体":"动态表面软体");
                        info("物理类型","表面软体");
                        CheckboxFlow flags;flags.next("禁止多选");multiSelectionControl();flags.next("静态");
                        if(EditWidgets::parameter(draft_.isStatic,defaults_.isStatic,EditWidgets::Checkbox("静态",&draft_.isStatic)))draft_.physics.isStatic=draft_.isStatic;
                        if(ScaleEditor::draw("缩放",draft_.initialScale,true,draft_.cloth!=nullptr,nullptr,defaults_.initialScale)){
                            const float thickness=draft_.initialScale.y;
                            draft_.initialScale=glm::clamp(draft_.initialScale,glm::vec3(.3f),glm::vec3(4.f));
                            if(draft_.cloth)draft_.initialScale.y=thickness;
                        }
                        if(ImGui::CollapsingHeader("物理参数",ImGuiTreeNodeFlags_DefaultOpen)){
                            auto field=[](const char* label,float& value,float initial,float lo,float hi,float speed=.01f){
                                return EditWidgets::parameter(value,initial,EditWidgets::DragFloat(label,&value,speed,lo,hi,"%.3f",ImGuiSliderFlags_AlwaysClamp));
                            };
                            if(draft_.cloth&&ImGui::BeginCombo("物理材质",draft_.cloth->label)){
                                for(auto& option:clothPresets)if(ImGui::Selectable(option.label,draft_.cloth==&option)){
                                    draft_.cloth=&option;
                                    draft_.filmStiffness=option.young;
                                    draft_.linearDamping=option.linear;
                                    draft_.surfaceDamping=option.damping;
                                    draft_.collisionLoss=option.loss;
                                    draft_.fabric=option.properties;
                                }
                                ImGui::EndCombo();
                            }
                            else if(draft_.cloth&&defaults_.cloth&&EditWidgets::resetRequested()){
                                EditorHistory::touch();
                                draft_.cloth=defaults_.cloth;draft_.fabric=defaults_.fabric;
                                draft_.filmStiffness=defaults_.filmStiffness;draft_.linearDamping=defaults_.linearDamping;
                                draft_.surfaceDamping=defaults_.surfaceDamping;draft_.collisionLoss=defaults_.collisionLoss;
                            }
                            if(!draft_.isSheet()){
                                field("表面张力 (N/m)",draft_.tension,defaults_.tension,.005f,.09f);
                                field("内部气体密度 (kg/m³)",draft_.gasDensity,defaults_.gasDensity,.01f,5.f,.001f);
                                field("气压系数",draft_.pressure,defaults_.pressure,0,6);
                                field("体积约束",draft_.volumeConstraint,defaults_.volumeConstraint,0,1);
                            }
                            if(draft_.cloth)drawClothParameters([&](const ClothField& f){
                                float value=(draft_.fabric.*f.member)*f.scale;
                                if(EditWidgets::parameter(value,(draft_.cloth->properties.*f.member)*f.scale,EditWidgets::DragFloat(f.label,&value,f.speed,f.lo*f.scale,f.hi*f.scale,"%.3f",ImGuiSliderFlags_AlwaysClamp)))
                                    draft_.fabric.*f.member=value/f.scale;
                            });
                            field("形变阻尼",draft_.surfaceDamping,defaults_.surfaceDamping,0,8);
                            field("线性阻尼",draft_.linearDamping,defaults_.linearDamping,0,8);
                            field("碰撞耗散",draft_.collisionLoss,defaults_.collisionLoss,0,1);
                            field(draft_.isSheet()?"杨氏模量 (kPa)":"薄膜刚度 (kPa)",draft_.filmStiffness,defaults_.filmStiffness,.05f,500);
                        }
                    }else if(assembly&&selectedNode_<0) {
                        int type=draft_.nodePhysics.empty()?draft_.physics.type():draft_.nodePhysics.front().type();
                        for(const auto& node:draft_.nodePhysics)if(node.type()!=type){type=-1;break;}
                        if(ImGui::BeginCombo(EditorPresentation::label("presentation/PrefabPreview/text/物理类型","物理类型").c_str(),type<0?"混合":type==2?"碎裂刚体":type?"体积软体":"刚体")) {
                            for(int i=0;i<physicsTypeCount;i++)if(ImGui::Selectable(i==2?"碎裂刚体":i?"体积软体":"刚体",type==i)){
                                EditorHistory::touch();draft_.physics.setType(i);for(auto& node:draft_.nodePhysics)node.setType(i);
                            }
                            ImGui::EndCombo();
                        }else if(EditWidgets::resetRequested()){
                            EditorHistory::touch();draft_.physics.setType(defaults_.physics.type());
                            for(int i=0;i<int(draft_.nodePhysics.size());++i)draft_.nodePhysics[i].setType(physicsDefaults(i).type());
                        }
                    } else {
                        auto& physics=assembly?draft_.nodePhysics[selectedNode_]:draft_.physics;
                        int type=physics.type();ImGui::BeginDisabled(draft_.groundSlab);
                        if(EditWidgets::parameter(type,physicsDefaults(selectedNode_).type(),EditWidgets::Combo(EditorPresentation::label("presentation/PrefabPreview/text/物理类型","物理类型").c_str(),&type,physicsTypes))){
                            physics.setType(type);
                            if(!assembly)for(auto& node:draft_.nodePhysics)node.setType(type);
                        }
                        ImGui::EndDisabled();
                    }
                    if(!draft_.deformableSurface&&(selectedNode_<0||!assembly)) {
                        ScaleEditor::draw(draft_.groundSlab?"尺寸":"初始缩放",draft_.initialScale,false,draft_.groundSlab,nullptr,defaults_.initialScale);
                    }
                    if(assembly) {
                        const char* label=selectedNode_>=0&&selectedNode_<static_cast<int>(draft_.nodePhysics.size())?draft_.imported->nodes[selectedNode_].name.c_str():"整体";
                        if(ImGui::BeginCombo(EditorPresentation::label("presentation/PrefabPreview/text/编辑对象","编辑对象").c_str(),label)) {
                            if(ImGui::Selectable(EditorPresentation::label("presentation/PrefabPreview/text/整体","整体").c_str(),selectedNode_<0)){selectedNode_=-1;}
                            for(std::size_t i=0;i<draft_.nodePhysics.size();++i) {
                                ImGui::PushID(static_cast<int>(i));
                                if(ImGui::Selectable(draft_.imported->nodes[i].name.c_str(),selectedNode_==static_cast<int>(i))){selectedNode_=static_cast<int>(i);}
                                ImGui::PopID();
                            }
                            ImGui::EndCombo();
                        }
                        if(selectedNode_>=static_cast<int>(draft_.nodePhysics.size()))selectedNode_=-1;
                        if(selectedNode_<0) {
                            CheckboxFlow flags;flags.next("禁止多选");multiSelectionControl();flags.next("静态");
                            bool anyStatic=draft_.isStatic,anyDynamic=!draft_.isStatic;for(const auto& node:draft_.nodePhysics){anyStatic|=node.isStatic;anyDynamic|=!node.isStatic;}
                            bool value=anyStatic&&!anyDynamic;if(anyStatic&&anyDynamic)ImGui::PushItemFlag(ImGuiItemFlags_MixedValue,true);
                            const bool changed=EditWidgets::parameter(value,defaults_.isStatic,EditWidgets::Checkbox(EditorPresentation::label("presentation/PrefabPreview/text/静态","静态").c_str(),&value));if(anyStatic&&anyDynamic)ImGui::PopItemFlag();if(EditWidgets::resetRequested()){EditorHistory::touch();draft_.isStatic=defaults_.isStatic;draft_.physics.isStatic=defaults_.physics.isStatic;for(int i=0;i<int(draft_.nodePhysics.size());++i)draft_.nodePhysics[i].isStatic=physicsDefaults(i).isStatic;}else if(changed)draft_.setStatic(value);
                            EditWidgets::parameter(draft_.color,defaults_.color,EditWidgets::ColorEdit3(EditorPresentation::label("presentation/PrefabPreview/text/整体颜色","整体颜色").c_str(),&draft_.color.x,ImGuiColorEditFlags_Float|ImGuiColorEditFlags_NoOptions));
                        } else {
                            auto& physics=draft_.nodePhysics[selectedNode_];
                            CheckboxFlow flags;flags.next("禁止多选");multiSelectionControl();flags.next("静态");
                            EditWidgets::parameter(physics.isStatic,physicsDefaults(selectedNode_).isStatic,EditWidgets::Checkbox(EditorPresentation::label("presentation/PrefabPreview/text/静态","静态").c_str(),&physics.isStatic));
                            collisionOptions(physics.collision,selectedNode_);
                            PrefabPhysicsEditor::draw(physics,PrefabAssembly::hingeDescription(draft_.imported->nodes[selectedNode_],glm::vec3(1)).has_value(),physicsDefaults(selectedNode_));
                            for(std::size_t i=0;i<draft_.materialSlots.size();++i)if(draft_.imported->parts[i].node==static_cast<std::size_t>(selectedNode_)) {
                                ImGui::PushID(static_cast<int>(i));auto& slot=draft_.materialSlots[i];
                                if(ImGui::TreeNodeEx("Material",ImGuiTreeNodeFlags_DefaultOpen,"%s",draft_.imported->parts[i].material.name.c_str())) {
                                    MaterialEditor::draw(slot.material,slot.color,slot.surface,lighting==LightingModel::CookTorranceGGX,&draft_.imported->parts[i],true,draft_.physics.soft);ImGui::TreePop();
                                }
                                ImGui::PopID();
                            }
                        }
                    } else if(draft_.deformableSurface){
                        if(ImGui::CollapsingHeader("材质参数",ImGuiTreeNodeFlags_DefaultOpen))
                            MaterialEditor::draw(draft_.material,draft_.color,draft_.surface,lighting==LightingModel::CookTorranceGGX,nullptr,true,false,nullptr,draft_.surfaceMaterial());
                    } else {
                        CheckboxFlow flags;flags.next("禁止多选");multiSelectionControl();flags.next("静态");
                        ImGui::BeginDisabled(draft_.groundSlab);
                        EditWidgets::parameter(draft_.isStatic,defaults_.isStatic,EditWidgets::Checkbox(EditorPresentation::label("presentation/PrefabPreview/text/静态","静态").c_str(),&draft_.isStatic));ImGui::EndDisabled();
                        draft_.physics.isStatic=draft_.isStatic||draft_.groundSlab;draft_.physics.density=draft_.density;
                        PrefabPhysicsEditor::draw(draft_.physics,false,defaults_.physics);draft_.density=draft_.physics.density;
                        collisionOptions(draft_.physics.collision,-1);
                        if(!draft_.imported && draft_.physics.collision.mode==CollisionMode::Primitive) {
                        int collision=static_cast<int>(draft_.collision);
                        if(EditWidgets::parameter(collision,int(defaults_.collision==BodyShape::ConvexMesh?BodyShape::Box:defaults_.collision),EditWidgets::Combo(EditorPresentation::label("presentation/PrefabPreview/text/基础碰撞体","基础碰撞体").c_str(),&collision,"方盒\0球体\0平面\0圆柱\0圆锥\0胶囊\0圆环\0三棱柱\0")))draft_.collision=static_cast<BodyShape>(collision);
                        }
                        draft_.maxVertices=static_cast<physx::PxU16>(draft_.physics.collision.maxVertices);
                        MaterialEditor::draw(draft_.material,draft_.color,draft_.surface,lighting==LightingModel::CookTorranceGGX,nullptr,true,draft_.physics.soft,nullptr,Prefab::localMaterial(draft_.modelName,draft_.deformableSurface&&!draft_.isSheet()));
                    }
                    ImGui::PopItemWidth();
                }
                ImGui::EndChild();
                if(ImGui::Button(EditorPresentation::label("presentation/PrefabPreview/text/恢复默认","恢复默认").c_str())) {
                    if(const auto* value=Prefab::defaults(draft_.templateId)){EditorHistory::touch();draft_=*value;refresh_=true;error_.clear();collisionJobs_.clear();}
                }
                ImGui::SameLine();
                ImGui::BeginDisabled(collisionBusy());
                if(ImGui::Button(EditorPresentation::label("presentation/PrefabPreview/text/保存","保存").c_str())) {
                    try {
                        const auto cacheBefore=EditorState::prefabCache();
                        Prefab::save(draft_);
                        const auto cacheAfter=EditorState::prefabCache();
                        if(EditorState::cacheKey(cacheBefore)!=EditorState::cacheKey(cacheAfter))EditorHistory::record("prefab-cache",cacheBefore,cacheAfter,[](const auto& s){EditorState::restorePrefabCache(s);},5);
                        error_="已保存到运行缓存";
                    }
                    catch(const std::exception& e){error_="保存失败，请检查名称是否重复、模型路径及参数是否有效。";std::fprintf(stderr,"Save prefab: %s\n",e.what());}
                }
                ImGui::EndDisabled();
                if(!error_.empty())ImGui::TextWrapped("%s",error_.c_str());
                ImGui::EndTable();
            }
        }
        ImGui::End();
        if(before&&EditorState::prefab(*before)!=EditorState::prefab(draft_)) {
            EditorHistory::record("prefab-preview",*before,draft_,[this](const Prefab& prefab){
                draft_=prefab;open_=true;refresh_=true;error_.clear();collisionJobs_.clear();
            });
        }
    }
private:
    struct CollisionJob {CollisionSettings settings;std::string model;ConvexDecomposition::Job job;};
    std::map<int,CollisionJob> collisionJobs_;
    bool collisionBusy() const {
        for(const auto& [node,item]:collisionJobs_) {
            if(!ConvexDecomposition::ready(item.job))return true;
            try {item.job.get();}catch(...){return true;}
        }
        return false;
    }
    void collisionOptions(CollisionSettings& settings,int node) {
        const bool authored=node>=0&&draft_.imported&&!draft_.imported->nodes.at(static_cast<std::size_t>(node)).collisionHulls.empty();
        const bool changed=CollisionEditor::draw(settings,node<0&&!draft_.imported,authored,physicsDefaults(node).collision);
        if(settings.mode!=CollisionMode::Decomposition){collisionJobs_.erase(node);return;}
        try {
            auto it=collisionJobs_.find(node);
            if(changed || (!ImGui::IsAnyItemActive() && (it==collisionJobs_.end() || it->second.model!=draft_.modelName || !(it->second.settings==settings)))) {
                std::vector<glm::vec3> points;std::vector<std::uint32_t> indices;
                draft_.collisionInput(node,points,indices);
                collisionJobs_[node]={settings,draft_.modelName,ConvexDecomposition::request(points,indices,settings)};
            }
            if(!collisionJobs_.contains(node))return;
            auto& job=collisionJobs_.at(node).job;
            if(ConvexDecomposition::ready(job))ImGui::Text("已生成 %zu 个凸包",job.get()->size());
            else ImGui::TextUnformatted(EditorPresentation::text("presentation/PrefabPreview/text/正在生成碰撞网格…","正在生成碰撞网格…").c_str());
        }catch(const std::exception& e){error_=e.what();}
    }
    using RenderState=std::tuple<int,int,float,float,float,LightingModel,float,float,bool,bool,bool,bool,bool,bool,RayTracingSettings,CausticSettings,BloomSettings,PreviewIllumination>;
    std::optional<RenderState> rendered_;
    void previewAnimationControls() {
        if(!renderer_||!renderer_->animationPose())return;
        auto* pose=renderer_->animationPose();const auto& clips=pose->source->animation->clips;if(clips.empty())return;
        auto& settings=renderer_->animationSettings();const auto index=std::clamp(settings.clip,0,int(clips.size())-1);
        if(ImGui::BeginCombo(EditorPresentation::label("presentation/PrefabPreview/text/动画","动画").c_str(),clips[index].name.c_str())){for(std::size_t i=0;i<clips.size();++i)if(ImGui::Selectable(clips[i].name.c_str(),int(i)==index)){settings.clip=int(i);settings.seek=0;++settings.seekSerial;renderDirty_=true;}ImGui::EndCombo();}
        if(EditWidgets::resetOnRightClick(settings.clip,0)){settings.seek=0;++settings.seekSerial;renderDirty_=true;}
        CheckboxFlow flags;flags.next("播放");if(EditWidgets::parameter(settings.playing,AnimatorSettings{}.playing,ImGui::Checkbox(EditorPresentation::label("presentation/PrefabPreview/text/播放","播放").c_str(),&settings.playing)))renderDirty_=true;flags.next("循环");EditWidgets::parameter(settings.loop,AnimatorSettings{}.loop,ImGui::Checkbox(EditorPresentation::label("presentation/PrefabPreview/text/循环","循环").c_str(),&settings.loop));
        EditWidgets::parameter(settings.speed,AnimatorSettings{}.speed,ImGui::DragFloat(EditorPresentation::label("presentation/PrefabPreview/text/播放速度","播放速度").c_str(),&settings.speed,EditorPresentation::number<float>("presentation/PrefabPreview/DragFloat/播放速度/speed/1",.01f),EditorPresentation::number<float>("presentation/PrefabPreview/DragFloat/播放速度/minimum/1",0.f),EditorPresentation::number<float>("presentation/PrefabPreview/DragFloat/播放速度/maximum/1",4.f),"%.2f",ImGuiSliderFlags_AlwaysClamp));
        float time=pose->time;if(EditWidgets::parameter(time,0.f,ImGui::SliderFloat(EditorPresentation::label("presentation/PrefabPreview/text/动画时间","动画时间").c_str(),&time,EditorPresentation::number<float>("presentation/PrefabPreview/SliderFloat/动画时间/minimum/1",0),clips[index].duration,"%.2f s"))){settings.seek=time;++settings.seekSerial;renderer_->tickAnimation(0);renderDirty_=true;}
    }
    bool renderDirty_=true;
    bool animatedMaterial(LightingModel lighting) const {
        const auto animated=[lighting](const MaterialSettings& material){for(std::size_t slot=0;slot<materialMapCount;++slot)if(lighting==LightingModel::CookTorranceGGX||slot==0||slot==1||slot==4||slot==5){const auto& mapping=material.mappings[slot];if(mapping.animation&&!mapping.animation->times.empty())return true;}return false;};
        if(animated(draft_.material))return true;
        for(const auto& slot:draft_.materialSlots)if(animated(slot.material))return true;
        return false;
    }
    int selectedNode_=-1;
#ifdef ENGINE_BLAST
    static constexpr int physicsTypeCount=3;
    static constexpr const char* physicsTypes="刚体\0体积软体\0碎裂刚体\0";
#else
    static constexpr int physicsTypeCount=2;
    static constexpr const char* physicsTypes="刚体\0体积软体\0";
#endif
    const PrefabPhysics& physicsDefaults(int node) const {
        return node>=0&&std::size_t(node)<defaults_.nodePhysics.size()?defaults_.nodePhysics[node]:defaults_.physics;
    }
    Prefab defaults_;
    Prefab draft_;bool open_=false,center_=false,refresh_=false;
    bool showGround_=true,wireframe_=false,showCollision_=false,collisionOnly_=false;
    float yaw_=.6f,pitch_=.3f,zoom_=1;
    std::string error_;std::unique_ptr<PrefabPreviewRenderer> renderer_;
    void refresh(const std::shared_ptr<Shader>& lighting) {
        refresh_=false;renderDirty_=true;rendered_.reset();
        try {
            draft_=Prefab::prepare(draft_);
            if(!renderer_)renderer_=std::make_unique<PrefabPreviewRenderer>(Prefab::assetsDirectory(),lighting);
            renderer_->setModel(draft_);
        } catch(const std::exception& e){error_="模型加载失败，请检查资源路径和文件内容。";std::fprintf(stderr,"Load preview: %s\n",e.what());}
    }
};
} // namespace engine
