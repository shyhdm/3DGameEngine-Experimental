#pragma once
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
#include <tuple>

namespace engine {
class PrefabPreview final {
public:
    void open(const Prefab& prefab) {
        draft_=prefab;draft_.initializeParameters();selectedNode_=-1;open_=true;center_=true;refresh_=true;error_.clear();
        yaw_=.6f;pitch_=.3f;zoom_=1;collisionJobs_.clear();
    }
    void draw(LightingModel lighting=LightingModel::CookTorranceGGX,float exposureEV=0.76f,float environmentStrength=0.60f,bool rayTracing=false,const RayTracingSettings& rayParameters={},const CausticSettings& caustics={},const BloomSettings& bloom={false}) {
        if(!open_)return;
        if(refresh_)refresh();
        std::optional<Prefab> before;
        EditorHistory::ValueEdit edit([&]{if(!before)before=draft_;renderDirty_=true;});
        const auto* viewport=ImGui::GetMainViewport();
        const float dpi=ImGui::GetStyle().FontScaleDpi;
        if(center_) {
            ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x+viewport->WorkSize.x*.5f,viewport->WorkPos.y+viewport->WorkSize.y*.5f),ImGuiCond_Always,ImVec2(.5f,.5f));
            ImGui::SetNextWindowSize(ImVec2(std::min(1040*dpi,viewport->WorkSize.x*.94f),std::min(680*dpi,viewport->WorkSize.y*.94f)),ImGuiCond_Always);
            ImGui::SetNextWindowFocus();center_=false;
        }
        ImGui::SetNextWindowSizeConstraints(ImVec2(std::min(680*dpi,viewport->WorkSize.x*.9f),std::min(420*dpi,viewport->WorkSize.y*.9f)),ImVec2(FLT_MAX,FLT_MAX));
        if(ImGui::Begin("Prefab Preview",&open_,ImGuiWindowFlags_NoDocking)) {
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
                            else ImGui::TextUnformatted("碰撞网格三角形数：—");
                            if(ImGui::IsItemHovered())ImGui::SetTooltip("统计碰撞网格表面的三角形；方盒计 12，球体和胶囊等解析形状不计入。" );
                            const auto d=renderer_->dimensions();ImGui::Text("尺寸：%.3f × %.3f × %.3f",d.x,d.y,d.z);
                        }
                    }
                    ImGui::EndChild();ImGui::SameLine();
                    if(ImGui::BeginChild("PreviewDisplayOptions",ImVec2(controls,headerHeight),ImGuiChildFlags_None,ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse)) {
                        ImGui::Checkbox("地面",&showGround_);ImGui::SameLine();ImGui::Checkbox("线框",&wireframe_);ImGui::SameLine();
                        const float collisionX=ImGui::GetCursorPosX();
                        ImGui::Checkbox("碰撞网格",&showCollision_);
                        if(!showCollision_)collisionOnly_=false;
                        ImGui::SetCursorPosX(collisionX);ImGui::BeginDisabled(!showCollision_);
                        ImGui::Checkbox("只显示碰撞网格",&collisionOnly_);ImGui::EndDisabled();
                    }
                    ImGui::EndChild();
                    if(renderer_) {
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
                                const RenderState state{std::clamp(static_cast<int>(size.x*scale.x),64,2048),std::clamp(static_cast<int>(size.y*scale.y),64,2048),yaw_,pitch_,zoom_,lighting,exposureEV,environmentStrength,showGround_,wireframe_,showCollision_,!ImGui::IsAnyItemActive(),collisionOnly_,rayTracing,rayParameters,caustics,bloom};
                                if(renderDirty_||!rendered_||*rendered_!=state||renderer_->collisionPending()||(rayTracing&&!wireframe_&&!collisionOnly_&&renderer_->rayTracingPending())||animatedMaterial(lighting)) {
                                    renderer_->render(draft_,std::get<0>(state),std::get<1>(state),yaw_,pitch_,zoom_,lighting,exposureEV,environmentStrength,showGround_,wireframe_,showCollision_,!ImGui::IsAnyItemActive(),collisionOnly_,rayTracing,rayParameters,caustics,bloom);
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
                if(ImGui::BeginChild("PrefabParameters",ImVec2(0,std::max(40.f,ImGui::GetContentRegionAvail().y-footer)))) {
                    ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x*.60f);
                    previewAnimationControls();
                    EditWidgets::InputText("名称",&draft_.name);
                    const auto multiSelectionControl=[&]{
                        bool value=draft_.groundSlab||draft_.disableMultiSelection;
                        ImGui::BeginDisabled(draft_.groundSlab||(selectedNode_>=0&&draft_.imported&&!draft_.imported->parts.empty()));
                        if(EditWidgets::Checkbox("禁止多选",&value))draft_.disableMultiSelection=value;
                        ImGui::EndDisabled();
                    };
                    EditWidgets::InputText("模型资源",&draft_.modelName);
                    if(ImGui::IsItemDeactivatedAfterEdit()) refresh_=true;
                    int modelIndex=draft_.model==ModelType::Imported?static_cast<int>(ModelType::Imported):static_cast<int>(draft_.model);
                    if(EditWidgets::Combo("模型类型",&modelIndex,"方块\0平面\0球体\0圆柱\0圆锥\0胶囊\0圆环\0三棱柱\0导入模型\0")) {
                        if(modelIndex<static_cast<int>(ModelType::Imported)){draft_.modelName=Object::ModelName(static_cast<ModelType>(modelIndex));refresh_=true;}
                        else {draft_.model=ModelType::Imported;draft_.modelName="Models/";refresh_=false;error_.clear();}
                    }
                    const bool assembly=draft_.imported&&!draft_.imported->parts.empty();
                    draft_.initializeParameters();
                    if(selectedNode_>=static_cast<int>(draft_.nodePhysics.size()))selectedNode_=-1;
                    if(assembly&&selectedNode_<0) {
                        int type=draft_.nodePhysics.empty()?int(draft_.physics.soft):int(draft_.nodePhysics.front().soft);
                        for(const auto& node:draft_.nodePhysics)if(int(node.soft)!=type){type=-1;break;}
                        if(ImGui::BeginCombo("物理类型",type<0?"混合":type?"软体":"刚体")) {
                            for(int i=0;i<2;++i)if(ImGui::Selectable(i?"软体":"刚体",type==i)){EditorHistory::touch();draft_.physics.soft=i!=0;for(auto& node:draft_.nodePhysics)node.soft=i!=0;}
                            ImGui::EndCombo();
                        }
                    } else if(assembly) {
                        auto& physics=draft_.nodePhysics[selectedNode_];
                        int type=physics.soft?1:0;if(EditWidgets::Combo("物理类型",&type,"刚体\0软体\0"))physics.soft=type==1;
                    } else {
                        int type=draft_.physics.soft?1:0;ImGui::BeginDisabled(draft_.groundSlab);
                        if(EditWidgets::Combo("物理类型",&type,"刚体\0软体\0"))draft_.physics.soft=type==1;
                        ImGui::EndDisabled();
                    }
                    if(selectedNode_<0||!assembly) {
                        ScaleEditor::draw(draft_.groundSlab?"尺寸":"初始缩放",draft_.initialScale,false,draft_.groundSlab);
                    }
                    if(assembly) {
                        const char* label=selectedNode_>=0&&selectedNode_<static_cast<int>(draft_.nodePhysics.size())?draft_.imported->nodes[selectedNode_].name.c_str():"整体";
                        if(ImGui::BeginCombo("编辑对象",label)) {
                            if(ImGui::Selectable("整体",selectedNode_<0)){selectedNode_=-1;}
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
                            const bool changed=EditWidgets::Checkbox("静态",&value);if(anyStatic&&anyDynamic)ImGui::PopItemFlag();if(changed)draft_.setStatic(value);
                            EditWidgets::ColorEdit3("整体颜色",&draft_.color.x,ImGuiColorEditFlags_Float);
                        } else {
                            auto& physics=draft_.nodePhysics[selectedNode_];
                            CheckboxFlow flags;flags.next("禁止多选");multiSelectionControl();flags.next("静态");
                            EditWidgets::Checkbox("静态",&physics.isStatic);
                            collisionOptions(physics.collision,selectedNode_);
                            PrefabPhysicsEditor::draw(physics,PrefabAssembly::hingeDescription(draft_.imported->nodes[selectedNode_],glm::vec3(1)).has_value());
                            for(std::size_t i=0;i<draft_.materialSlots.size();++i)if(draft_.imported->parts[i].node==static_cast<std::size_t>(selectedNode_)) {
                                ImGui::PushID(static_cast<int>(i));auto& slot=draft_.materialSlots[i];
                                if(ImGui::TreeNodeEx("Material",ImGuiTreeNodeFlags_DefaultOpen,"%s",draft_.imported->parts[i].material.name.c_str())) {
                                    MaterialEditor::draw(slot.material,slot.color,slot.surface,lighting==LightingModel::CookTorranceGGX,&draft_.imported->parts[i],true);ImGui::TreePop();
                                }
                                ImGui::PopID();
                            }
                        }
                    } else {
                        CheckboxFlow flags;flags.next("禁止多选");multiSelectionControl();flags.next("静态");
                        ImGui::BeginDisabled(draft_.groundSlab);
                        EditWidgets::Checkbox("静态",&draft_.isStatic);ImGui::EndDisabled();
                        draft_.physics.isStatic=draft_.isStatic||draft_.groundSlab;draft_.physics.density=draft_.density;
                        PrefabPhysicsEditor::draw(draft_.physics);draft_.density=draft_.physics.density;
                        collisionOptions(draft_.physics.collision,-1);
                        if(!draft_.imported && draft_.physics.collision.mode==CollisionMode::Primitive) {
                        int collision=static_cast<int>(draft_.collision);
                        if(EditWidgets::Combo("基础碰撞体",&collision,"方盒\0球体\0平面\0圆柱\0圆锥\0胶囊\0圆环\0三棱柱\0"))draft_.collision=static_cast<BodyShape>(collision);
                        }
                        draft_.maxVertices=static_cast<physx::PxU16>(draft_.physics.collision.maxVertices);
                        MaterialEditor::draw(draft_.material,draft_.color,draft_.surface,lighting==LightingModel::CookTorranceGGX,nullptr,true);
                    }
                    ImGui::PopItemWidth();
                }
                ImGui::EndChild();
                if(ImGui::Button("恢复默认")) {
                    if(const auto* value=Prefab::defaults(draft_.templateId)){EditorHistory::touch();draft_=*value;refresh_=true;error_.clear();collisionJobs_.clear();}
                }
                ImGui::SameLine();
                ImGui::BeginDisabled(collisionBusy());
                if(ImGui::Button("保存")) {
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
        const bool changed=CollisionEditor::draw(settings,node<0&&!draft_.imported,authored);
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
            else ImGui::TextUnformatted("正在生成碰撞网格…");
        }catch(const std::exception& e){error_=e.what();}
    }
    using RenderState=std::tuple<int,int,float,float,float,LightingModel,float,float,bool,bool,bool,bool,bool,bool,RayTracingSettings,CausticSettings,BloomSettings>;
    std::optional<RenderState> rendered_;
    void previewAnimationControls() {
        if(!renderer_||!renderer_->animationPose())return;
        auto* pose=renderer_->animationPose();const auto& clips=pose->source->animation->clips;if(clips.empty())return;
        auto& settings=renderer_->animationSettings();const auto index=std::clamp(settings.clip,0,int(clips.size())-1);
        if(ImGui::BeginCombo("动画",clips[index].name.c_str())){for(std::size_t i=0;i<clips.size();++i)if(ImGui::Selectable(clips[i].name.c_str(),int(i)==index)){settings.clip=int(i);settings.seek=0;++settings.seekSerial;renderDirty_=true;}ImGui::EndCombo();}
        CheckboxFlow flags;flags.next("播放");if(ImGui::Checkbox("播放",&settings.playing))renderDirty_=true;flags.next("循环");ImGui::Checkbox("循环",&settings.loop);
        ImGui::DragFloat("播放速度",&settings.speed,.01f,0.f,4.f,"%.2f",ImGuiSliderFlags_AlwaysClamp);
        float time=pose->time;if(ImGui::SliderFloat("动画时间",&time,0,clips[index].duration,"%.2f s")){settings.seek=time;++settings.seekSerial;renderer_->tickAnimation(0);renderDirty_=true;}
    }
    bool renderDirty_=true;
    bool animatedMaterial(LightingModel lighting) const {
        const auto animated=[lighting](const MaterialSettings& material){for(std::size_t slot=0;slot<materialMapCount;++slot)if(lighting==LightingModel::CookTorranceGGX||slot==0||slot==1||slot==4||slot==5){const auto& mapping=material.mappings[slot];if(mapping.animation&&!mapping.animation->times.empty())return true;}return false;};
        if(animated(draft_.material))return true;
        for(const auto& slot:draft_.materialSlots)if(animated(slot.material))return true;
        return false;
    }
    int selectedNode_=-1;
    Prefab draft_;bool open_=false,center_=false,refresh_=false;
    bool showGround_=true,wireframe_=false,showCollision_=false,collisionOnly_=false;
    float yaw_=.6f,pitch_=.3f,zoom_=1;
    std::string error_;std::unique_ptr<PrefabPreviewRenderer> renderer_;
    void refresh() {
        refresh_=false;renderDirty_=true;rendered_.reset();
        try {
            draft_=Prefab::prepare(draft_);
            if(!renderer_)renderer_=std::make_unique<PrefabPreviewRenderer>(Prefab::assetsDirectory());
            renderer_->setModel(draft_);
        } catch(const std::exception& e){error_="模型加载失败，请检查资源路径和文件内容。";std::fprintf(stderr,"Load preview: %s\n",e.what());}
    }
};
} // namespace engine
