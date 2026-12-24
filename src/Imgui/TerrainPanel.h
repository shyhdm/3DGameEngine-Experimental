#pragma once
#include "Core/EditorPresentation.h"
#include "Scene/Scene.h"
#include "Editor/EditorHistory.h"
#include "Editor/TerrainSurfaceHistory.h"
#include "Imgui/CheckboxFlow.h"
#include "Imgui/EditWidgets.h"
#include "Scene/TerrainDefinition.h"
#include "Rendering/TerrainSurfaceLibrary.h"
#include <imgui.h>

namespace engine {
class TerrainPanel final {
public:
    static void resolutionControl(Scene& scene,Object& object) {
        auto& mesh=*object.meshRenderer;
        const bool managed=mesh.terrainOwner==object.id();
        const int current=managed?scene.terrainWorldResolution(object.id()):mesh.terrain->resolution;
        auto* storage=ImGui::GetStateStorage();
        const auto pendingId=ImGui::GetID("ResolutionPending"),activeId=ImGui::GetID("ResolutionActive"),frameId=ImGui::GetID("ResolutionFrame"),ownerId=ImGui::GetID("ResolutionOwner");
        const bool continuing=storage->GetBool(activeId)&&storage->GetInt(frameId,-2)==ImGui::GetFrameCount()-1&&storage->GetVoidPtr(ownerId)==&object;
        int value=continuing?storage->GetInt(pendingId,current):current;
        const bool changed=EditWidgets::parameter(value,managed?TerrainDefinition{}.resolution:129,ImGui::SliderInt(EditorPresentation::label("presentation/TerrainPanel/text/分辨率","分辨率").c_str(),&value,EditorPresentation::number("presentation/TerrainPanel/SliderInt/分辨率/minimum/1",17),EditorPresentation::number("presentation/TerrainPanel/SliderInt/分辨率/maximum/1",TerrainMaximumResolution),"%d",ImGuiSliderFlags_AlwaysClamp));
        const bool active=ImGui::IsItemActive();
        const bool commit=ImGui::IsItemDeactivatedAfterEdit()||(changed&&!active);
        storage->SetInt(pendingId,value);storage->SetBool(activeId,active);storage->SetInt(frameId,ImGui::GetFrameCount());storage->SetVoidPtr(ownerId,&object);
        // A drag only previews the number. Rebuild render data and collision once
        // on release (or when a keyboard/text edit is committed).
        if(commit&&value!=current)try {
            if(managed)scene.setTerrainResolution(object.id(),value,[](Object& item){EditorHistory::touch(&item);});
            else {EditorHistory::touch(&object);scene.configureTerrain(object,std::make_shared<TerrainData>(mesh.terrain->resampled(value)),true);}
            scene.terrainEditor().status.clear();
        }catch(const std::exception& e){scene.terrainEditor().status=e.what();}
    }
    static void dimensions(Scene& scene,Object& object) {
        const auto worldSize=scene.terrainWorldSize(object.id());const bool world=worldSize.x>0;
        auto size=world?worldSize:object.terrainSize();auto& editor=scene.terrainEditor();
        ImGui::PushID("TerrainDimensions");
        auto* storage=ImGui::GetStateStorage();const auto activeId=ImGui::GetID("Active"),xId=ImGui::GetID("Width"),zId=ImGui::GetID("Length"),speedId=ImGui::GetID("Speed");
        const bool active=storage->GetBool(activeId);
        static std::shared_ptr<const TerrainData> resizeSource;static glm::vec2 sourceSize{0};static ImGuiID sourceId=0;
        if(!world&&(!active||sourceId!=activeId)){resizeSource=object.meshRenderer->terrain;sourceSize=size;sourceId=activeId;}
        if(active)size={storage->GetFloat(xId,size.x),storage->GetFloat(zId,size.y)};
        const float speed=active?storage->GetFloat(speedId):std::clamp(std::max(size.x,size.y)*.005f,.1f,4.f);
        const bool changed=EditWidgets::parameter(size,glm::vec2(world?TerrainDefinition{}.tileSize:20.f),ImGui::DragFloat2(EditorPresentation::label("presentation/TerrainPanel/text/尺寸（米）","尺寸（米）").c_str(),&size.x,speed,EditorPresentation::number<float>("presentation/TerrainPanel/DragFloat2/尺寸（米）/minimum/1",.01f),EditorPresentation::number<float>("presentation/TerrainPanel/DragFloat2/尺寸（米）/maximum/1",0),"%.2f"));
        storage->SetFloat(xId,size.x);storage->SetFloat(zId,size.y);storage->SetFloat(speedId,speed);storage->SetBool(activeId,ImGui::IsItemActive());
        if(changed)try {
            if(world){EditorHistory::beginTerrainResize(object);scene.resizeTerrainWorld(object.id(),size,[](Object& item){EditorHistory::touchTerrainResize(item);});}
            else {EditorHistory::touch(&object);object.resizeTerrain(size,resizeSource.get(),sourceSize);}
            editor.status.clear();
        }catch(const std::exception& e){editor.status=e.what();}
        ImGui::PopID();
    }
    static void draw(Scene& scene,Object& object,bool* terrainPomShadows=nullptr) {
        if(!object.meshRenderer||!object.meshRenderer->groundSlab||!object.body)return;
        auto& mesh=*object.meshRenderer;auto& editor=scene.terrainEditor();
        ImGui::PushID("Terrain");
        CheckboxFlow flags;flags.next("启用地形");
        bool enabled=mesh.terrainEnabled;
        if(EditWidgets::parameter(enabled,false,ImGui::Checkbox(EditorPresentation::label("presentation/TerrainPanel/text/启用地形","启用地形").c_str(),&enabled)))try {
            EditorHistory::touch(&object);
            scene.configureTerrain(object,mesh.terrain?mesh.terrain:std::make_shared<TerrainData>(),enabled);
            if(!enabled&&editor.target==object.id())editor.editing=false;
            editor.status.clear();
        }catch(const std::exception& e){editor.status=std::string("地形切换失败：")+e.what();}
        if(mesh.terrainEnabled) {
            bool lod=mesh.terrainLodEnabled;
            flags.next("地形 LOD");
            if(EditWidgets::parameter(lod,true,ImGui::Checkbox(EditorPresentation::label("presentation/TerrainPanel/text/地形 LOD","地形 LOD").c_str(),&lod))){EditorHistory::touch(&object);mesh.terrainLodEnabled=lod;}
            if(lod){float strength=mesh.terrainLodStrength;if(EditWidgets::parameter(strength,1.f,ImGui::SliderFloat(EditorPresentation::label("presentation/TerrainPanel/text/LOD 强度","LOD 强度").c_str(),&strength,EditorPresentation::number<float>("presentation/TerrainPanel/SliderFloat/LOD 强度/minimum/1",.25f),EditorPresentation::number<float>("presentation/TerrainPanel/SliderFloat/LOD 强度/maximum/1",8.f),"%.2f",ImGuiSliderFlags_Logarithmic|ImGuiSliderFlags_AlwaysClamp))){EditorHistory::touch(&object);mesh.terrainLodStrength=strength;}}
        }
        if(mesh.terrainEnabled&&ImGui::CollapsingHeader(EditorPresentation::label("presentation/TerrainPanel/text/地形编辑","地形编辑").c_str(),ImGuiTreeNodeFlags_DefaultOpen)) {
            const bool active=editor.editing&&editor.target==object.id();
            if(active)ImGui::PushStyleColor(ImGuiCol_Button,ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
            if(ImGui::Button(active?"结束地形编辑":"地形编辑工具")){editor.editing=!active;editor.target=object.id();editor.status.clear();}
            if(ImGui::IsItemHovered())ImGui::SetTooltip("%s",EditorPresentation::text("presentation/TerrainPanel/text/Shift + 左键：反向抬高/降低，擦除颜色\\nCtrl + 左键：取样压平高度","Shift + 左键：反向抬高/降低，擦除颜色\nCtrl + 左键：取样压平高度").c_str());
            if(active)ImGui::PopStyleColor();
            const bool managed=mesh.terrainOwner==object.id();
            resolutionControl(scene,object);
            int tool=static_cast<int>(editor.brush.tool);
            if(EditWidgets::parameter(tool,int(TerrainBrush{}.tool),ImGui::Combo(EditorPresentation::label("presentation/TerrainPanel/text/笔刷工具","笔刷工具").c_str(),&tool,"抬高\0降低\0平滑\0压平\0绘制颜色\0绘制纹理\0")))editor.brush.tool=static_cast<TerrainTool>(tool);
            EditWidgets::parameter(editor.brush.radius,TerrainBrush{}.radius,ImGui::DragFloat(EditorPresentation::label("presentation/TerrainPanel/text/笔刷半径（米）","笔刷半径（米）").c_str(),&editor.brush.radius,EditorPresentation::number<float>("presentation/TerrainPanel/DragFloat/笔刷半径（米）/speed/1",.05f),EditorPresentation::number<float>("presentation/TerrainPanel/DragFloat/笔刷半径（米）/minimum/1",.01f),EditorPresentation::number<float>("presentation/TerrainPanel/DragFloat/笔刷半径（米）/maximum/1",10000),"%.2f",ImGuiSliderFlags_AlwaysClamp));
            EditWidgets::parameter(editor.brush.strength,TerrainBrush{}.strength,ImGui::DragFloat(EditorPresentation::label("presentation/TerrainPanel/text/笔刷强度","笔刷强度").c_str(),&editor.brush.strength,EditorPresentation::number<float>("presentation/TerrainPanel/DragFloat/笔刷强度/speed/1",.05f),EditorPresentation::number<float>("presentation/TerrainPanel/DragFloat/笔刷强度/minimum/1",.01f),EditorPresentation::number<float>("presentation/TerrainPanel/DragFloat/笔刷强度/maximum/1",100),"%.2f",ImGuiSliderFlags_AlwaysClamp));
            EditWidgets::parameter(editor.brush.hardness,TerrainBrush{}.hardness,ImGui::SliderFloat(EditorPresentation::label("presentation/TerrainPanel/text/边缘硬度","边缘硬度").c_str(),&editor.brush.hardness,EditorPresentation::number<float>("presentation/TerrainPanel/SliderFloat/边缘硬度/minimum/1",0),EditorPresentation::number<float>("presentation/TerrainPanel/SliderFloat/边缘硬度/maximum/1",.99f),"%.2f"));
            if(editor.brush.tool==TerrainTool::Flatten)EditWidgets::parameter(editor.brush.targetHeight,TerrainBrush{}.targetHeight,ImGui::DragFloat(EditorPresentation::label("presentation/TerrainPanel/text/目标高度（米）","目标高度（米）").c_str(),&editor.brush.targetHeight,EditorPresentation::number<float>("presentation/TerrainPanel/DragFloat/目标高度（米）/speed/1",.05f),EditorPresentation::number<float>("presentation/TerrainPanel/DragFloat/目标高度（米）/minimum/1",-10000),EditorPresentation::number<float>("presentation/TerrainPanel/DragFloat/目标高度（米）/maximum/1",10000),"%.2f",ImGuiSliderFlags_AlwaysClamp));
            if(editor.brush.tool==TerrainTool::Texture){
                auto& library=TerrainSurfaceLibrary::instance();library.poll();
                if(!library.error.empty())ImGui::TextWrapped("%s",library.error.c_str());
                if(!library.surfaces.empty()){
                    editor.brush.texture=std::clamp(editor.brush.texture,0,int(library.surfaces.size())-1);
                    if(ImGui::BeginCombo("地形纹理",library.surfaces[editor.brush.texture].name.c_str())){for(int i=0;i<int(library.surfaces.size());++i)if(ImGui::Selectable(library.surfaces[i].name.c_str(),i==editor.brush.texture))editor.brush.texture=i;ImGui::EndCombo();}
                    EditWidgets::resetOnRightClick(editor.brush.texture,TerrainBrush{}.texture);
                    auto& surface=library.surfaces[editor.brush.texture];
                    library.request(editor.brush.texture);
                    if(ImGui::TreeNodeEx("纹理材质参数",ImGuiTreeNodeFlags_DefaultOpen)){
                        const auto before=TerrainSurfaceHistory::capture(surface);
                        EditWidgets::parameter(surface.tileMeters,surface.referenceTileMeters,ImGui::DragFloat("纹理尺寸（米）",&surface.tileMeters,.02f,.1f,1000.f,"%.2f",ImGuiSliderFlags_AlwaysClamp));
                        EditWidgets::parameter(surface.roughnessScale,TerrainSurfaceLibrary::Surface{}.roughnessScale,ImGui::DragFloat("粗糙度倍率",&surface.roughnessScale,.01f,0.f,2.f,"%.2f",ImGuiSliderFlags_AlwaysClamp));
                        EditWidgets::parameter(surface.roughnessOffset,TerrainSurfaceLibrary::Surface{}.roughnessOffset,ImGui::DragFloat("粗糙度偏移",&surface.roughnessOffset,.01f,-1.f,1.f,"%.2f",ImGuiSliderFlags_AlwaysClamp));
                        EditWidgets::parameter(surface.normalStrength,TerrainSurfaceLibrary::Surface{}.normalStrength,ImGui::DragFloat("法线强度",&surface.normalStrength,.01f,0.f,4.f,"%.2f",ImGuiSliderFlags_AlwaysClamp));
                        if(surface.hasHeightMap)EditWidgets::parameter(surface.pom,TerrainSurfaceLibrary::Surface{}.pom,ImGui::Checkbox("视差遮挡 (POM)",&surface.pom));
                        if(surface.pomEnabled())EditWidgets::parameter(surface.heightMeters,surface.referenceHeightMeters,ImGui::DragFloat("凹凸幅度（米）",&surface.heightMeters,.001f,0.f,2.f,"%.3f",ImGuiSliderFlags_AlwaysClamp));
                        TerrainSurfaceHistory::record(surface,before);
                        ImGui::TreePop();
                    }
                    if(terrainPomShadows)EditWidgets::parameter(*terrainPomShadows,false,ImGui::Checkbox("POM 阴影",terrainPomShadows));
                    if(!surface.error.empty())ImGui::TextWrapped("%s",surface.error.c_str());
                    else if(surface.pending.valid())ImGui::TextUnformatted("纹理后台加载中…");
                }
            }
            if(editor.brush.tool==TerrainTool::Paint)EditWidgets::parameter(editor.brush.color,TerrainBrush{}.color,ImGui::ColorEdit3(EditorPresentation::label("presentation/TerrainPanel/text/笔刷颜色","笔刷颜色").c_str(),&editor.brush.color.x,ImGuiColorEditFlags_NoOptions));
            if(ImGui::Button(EditorPresentation::label("presentation/TerrainPanel/text/重置","重置").c_str()))try {
                if(managed)scene.resetTerrainWorld(object.id(),[](Object& tile){EditorHistory::touch(&tile);});
                else {EditorHistory::touch(&object);object.setTerrain(std::make_shared<TerrainData>(mesh.terrain->resolution),true);}
                editor.status.clear();
            }catch(const std::exception& e){editor.status=e.what();}
        }
        if(editor.target==object.id()||!editor.editing)if(!editor.status.empty())ImGui::TextWrapped("%s",editor.status.c_str());
        ImGui::PopID();
    }
};
}
