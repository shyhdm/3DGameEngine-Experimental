#pragma once
#include "Imgui/ParameterReset.h"
#include "Core/EditorPresentation.h"
#include "Physics/PhysicsWorld/PhysicsWorld.h"
#include <imgui.h>

namespace engine {
class PhysicsConfig final {
public:
    static void draw(PhysicsSettings& settings,bool renderWireframe) {
        if(!ImGui::CollapsingHeader(EditorPresentation::label("presentation/PhysicsConfig/text/物理配置","物理配置").c_str())) return;
        ImGui::PushID("PhysicsConfig");
        static const PhysicsSettings defaults{};
        const float scale=ImGui::GetStyle().FontScaleDpi;
        if(ImGui::BeginTable("SimulationControls",2,ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Parameters",ImGuiTableColumnFlags_WidthStretch,1.1f);
            ImGui::TableSetupColumn("Options",ImGuiTableColumnFlags_WidthStretch,1.f);
            const auto row=[&]{ImGui::TableNextRow();ImGui::TableNextColumn();ImGui::SetNextItemWidth(std::max(EditorPresentation::number("presentation/PhysicsConfig/SetNextItemWidth/layout/width/1",50.f)*scale,ImGui::GetContentRegionAvail().x-EditorPresentation::number("presentation/PhysicsConfig/SetNextItemWidth/layout/width/2",40.f)*scale));};
            row();int compute=settings.useGpu?1:0;
            if(ParameterReset::edit(compute,int(defaults.useGpu),ImGui::Combo(EditorPresentation::label("presentation/PhysicsConfig/text/计算","计算").c_str(),&compute,"CPU\0GPU\0"))){settings.useGpu=compute==1;if(!settings.useGpu&&settings.projectileType==1)settings.projectileType=0;}
            if(ImGui::IsItemHovered()) ImGui::SetTooltip("%s",EditorPresentation::text("presentation/PhysicsConfig/text/切换将重新加载当前场景并清除发射物；软体需要 GPU","切换将重新加载当前场景并清除发射物；软体需要 GPU").c_str());
            ImGui::TableNextColumn();ImGui::BeginDisabled(renderWireframe);ParameterReset::edit(settings.collisionGrid,defaults.collisionGrid,ImGui::Checkbox(EditorPresentation::label("presentation/PhysicsConfig/text/碰撞网格","碰撞网格").c_str(),&settings.collisionGrid));ImGui::EndDisabled();
            row();
            const char* solvers[]={"PGS","TGS"};
            int solver=static_cast<int>(settings.solver);
            if(ParameterReset::edit(solver,int(defaults.solver),ImGui::Combo("求解器",&solver,solvers,2)))settings.solver=static_cast<PhysicsSolver>(solver);
            if(ImGui::IsItemHovered())ImGui::SetTooltip("更换求解器会重新加载场景，未保存的修改将丢失。");
            ImGui::TableNextColumn();ImGui::BeginDisabled(!settings.useGpu);ParameterReset::edit(settings.softSelfCollision,defaults.softSelfCollision,ImGui::Checkbox(EditorPresentation::label("presentation/PhysicsConfig/text/自碰撞","自碰撞").c_str(),&settings.softSelfCollision));ImGui::EndDisabled();
            row();ImGui::BeginDisabled(!settings.useGpu);choice("迭代",settings.softIterations,defaults.softIterations,4,8,16);ImGui::EndDisabled();
            row();ImGui::BeginDisabled(!settings.useGpu);choice("精度",settings.softResolution,defaults.softResolution,4,6,10);ImGui::EndDisabled();
            if(ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))ImGui::SetTooltip("%s",EditorPresentation::text("presentation/PhysicsConfig/text/控制新建体积软体的模拟网格精度","控制新建体积软体的模拟网格精度").c_str());
            ImGui::TableNextRow();ImGui::TableNextColumn();
            ImGui::SetNextItemWidth(-1);
            ParameterReset::edit(settings.particleLimit,defaults.particleLimit,
                ImGui::DragInt("##particleLimit",&settings.particleLimit,1000.f,1,int(particles::IndexCapacity),"%d",ImGuiSliderFlags_AlwaysClamp));
            if(ImGui::IsItemHovered())ImGui::SetTooltip("生成器、中键和代码共享。下调上限保留已有粒子。");
            ImGui::TableNextColumn();ImGui::TextUnformatted("全局粒子总数");
            ImGui::EndTable();
        }
        if(!settings.error.empty()) ImGui::TextWrapped("%s",settings.error.c_str());
        ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x*EditorPresentation::number("presentation/PhysicsConfig/PushItemWidth/layout/width/1",.60f));
        ParameterReset::edit(settings.middleLaunch,defaults.middleLaunch,ImGui::Checkbox(EditorPresentation::label("presentation/PhysicsConfig/text/中键发射","中键发射").c_str(),&settings.middleLaunch));
        if(settings.middleLaunch&&ImGui::TreeNodeEx(EditorPresentation::label("presentation/PhysicsConfig/text/发射参数","发射参数").c_str(),ImGuiTreeNodeFlags_DefaultOpen)) {
            ParameterReset::edit(settings.projectileKind,defaults.projectileKind,ImGui::Combo(EditorPresentation::label("presentation/PhysicsConfig/text/发射物","发射物").c_str(),&settings.projectileKind,"物体\0粒子\0"));
            if(settings.projectileKind!=0){
                ParameterReset::edit(settings.particleType,defaults.particleType,ImGui::Combo("类型",&settings.particleType,"流体\0固体\0"));
                auto& jet=settings.jets[settings.particleType];
                const bool solid=settings.particleType==1;
                auto* selected=particles::findMaterial(jet.species);
                if(!selected||selected->solid!=solid){
                    selected=&particles::defaultMaterial(solid);jet.species=selected->species;
                }
                if(ImGui::BeginCombo("种类",selected->label)){
                    for(auto& m:particles::materials)if(m.solid==solid){
                        if(ImGui::Selectable(m.label,m.species==jet.species)){
                            jet.species=m.species;jet.particleRadius=m.radius;
                        }
                    }
                    ImGui::EndCombo();
                }
                if(ParameterReset::edit(jet.species,particles::defaultMaterial(solid).species))
                    jet.particleRadius=particles::defaultMaterial(solid).radius;
                ParameterReset::edit(jet.particleRadius,particles::findMaterial(jet.species)->radius,
                    ImGui::DragFloat("粒子半径",&jet.particleRadius,.001f,.01f,.25f,"%.4f",ImGuiSliderFlags_AlwaysClamp));
                ParameterReset::edit(jet.speed,defaults.jets[settings.particleType].speed,ImGui::DragFloat("速度",&jet.speed,.25f,0,100,"%.2f",ImGuiSliderFlags_AlwaysClamp));
                ParameterReset::edit(jet.rate,defaults.jets[settings.particleType].rate,ImGui::DragFloat("每秒粒子数",&jet.rate,50,1,1000000,"%.0f",ImGuiSliderFlags_AlwaysClamp));
                ParameterReset::edit(jet.radius,defaults.jets[settings.particleType].radius,ImGui::DragFloat("喷口半径",&jet.radius,.01f,.1f,5,"%.2f",ImGuiSliderFlags_AlwaysClamp));
            }else{
            static constexpr char objectTypes[]="刚体\0体积软体\0"
#ifdef ENGINE_BLAST
                "碎裂刚体\0"
#endif
                ;
            if(ParameterReset::edit(settings.projectileType,defaults.projectileType,ImGui::Combo(EditorPresentation::label("presentation/PhysicsConfig/text/类型","类型").c_str(),&settings.projectileType,objectTypes))&&settings.projectileType==1)settings.useGpu=true;
            ParameterReset::edit(settings.projectile,defaults.projectile,ImGui::Combo(EditorPresentation::label("presentation/PhysicsConfig/text/模型","模型").c_str(),&settings.projectile,"方块\0平面\0球体\0圆柱\0圆锥\0胶囊\0圆环\0三棱柱\0"));
            ParameterReset::edit(settings.launchSpeed,defaults.launchSpeed,ImGui::DragFloat(EditorPresentation::label("presentation/PhysicsConfig/text/速度","速度").c_str(),&settings.launchSpeed,EditorPresentation::number<float>("presentation/PhysicsConfig/DragFloat/速度/speed/1",.25f),EditorPresentation::number<float>("presentation/PhysicsConfig/DragFloat/速度/minimum/1",0),EditorPresentation::number<float>("presentation/PhysicsConfig/DragFloat/速度/maximum/1",100),"%.3f",ImGuiSliderFlags_AlwaysClamp));
            ParameterReset::edit(settings.launchSize,defaults.launchSize,ImGui::DragFloat(EditorPresentation::label("presentation/PhysicsConfig/text/发射大小","发射大小").c_str(),&settings.launchSize,EditorPresentation::number<float>("presentation/PhysicsConfig/DragFloat/发射大小/speed/1",.05f),EditorPresentation::number<float>("presentation/PhysicsConfig/DragFloat/发射大小/minimum/1",.1f),EditorPresentation::number<float>("presentation/PhysicsConfig/DragFloat/发射大小/maximum/1",10),"%.3f",ImGuiSliderFlags_AlwaysClamp));
            ParameterReset::edit(settings.launchMass,defaults.launchMass,ImGui::DragFloat(EditorPresentation::label("presentation/PhysicsConfig/text/质量 (kg)","质量 (kg)").c_str(),&settings.launchMass,EditorPresentation::number<float>("presentation/PhysicsConfig/DragFloat/质量 (kg)/speed/1",.05f),EditorPresentation::number<float>("presentation/PhysicsConfig/DragFloat/质量 (kg)/minimum/1",.01f),EditorPresentation::number<float>("presentation/PhysicsConfig/DragFloat/质量 (kg)/maximum/1",10000),"%.3f",ImGuiSliderFlags_AlwaysClamp));
            }
            ImGui::TreePop();
        }
        ImGui::PopItemWidth();ImGui::PopID();
    }
private:
    static void choice(const char* label,unsigned& value,unsigned initial,unsigned a,unsigned b,unsigned c) {
        const unsigned values[]={a,b,c};const auto current=std::to_string(value);
        if(ImGui::BeginCombo(label,current.c_str())) {
            for(unsigned option:values){const auto text=std::to_string(option);if(ImGui::Selectable(text.c_str(),value==option))value=option;}
            ImGui::EndCombo();
        }else ParameterReset::edit(value,initial);
    }
};
}
