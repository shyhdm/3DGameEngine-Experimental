#pragma once
#include "Imgui/MaterialEditor.h"
#include "Scene/Scene.h"
#include "Scene/Object.h"
#include <imgui.h>
#include <imgui_stdlib.h>
#include <cfloat>
#include <limits>

namespace engine {
// Content for the peer hierarchy/properties tabs; selection stays in the scene.
class ObjectPanels final {
public:
    static bool drawHierarchy(Scene* scene,const std::string& sceneName) {
        bool openProperties=false;
        ImGui::TextWrapped("Scene: %s    Objects: %zu",scene?sceneName.c_str():"None",scene?scene->objectCount():std::size_t{0});
        ImGui::Separator();
        if(ImGui::BeginChild("HierarchyObjects",ImVec2(0,0))) {
            if(scene) {
                auto* selected=scene->selectedObject();
                const auto selectedId=selected?selected->id():0;
                ImGuiListClipper clipper;
                clipper.Begin(static_cast<int>(std::min(scene->objectCount(),static_cast<std::size_t>(std::numeric_limits<int>::max()))));
                while(clipper.Step()) for(int i=clipper.DisplayStart;i<clipper.DisplayEnd;++i) {
                    auto* object=scene->objectAt(static_cast<std::size_t>(i));
                    if(!object) continue;
                    const auto id=std::to_string(object->id());
                    ImGui::PushID(id.c_str());
                    if(ImGui::Selectable(object->name.c_str(),selectedId==object->id(),ImGuiSelectableFlags_AllowDoubleClick)) {
                        scene->selectObject(object);
                        openProperties=ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
                    }
                    ImGui::PopID();
                }
            }
        }
        ImGui::EndChild();
        return openProperties;
    }
    static void drawProperties(Scene* scene) {
        auto* object=scene?scene->selectedObject():nullptr;
        if(!object) ImGui::TextUnformatted("未选中对象");
        else properties(*object);
    }

private:
    static void beginReadOnly(const char* label) {
        ImGui::PushID(label);
        ImGui::BeginDisabled();
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x*0.60f);
    }
    static void endReadOnly() {
        ImGui::EndDisabled(); ImGui::PopID();
    }
    static void readOnlyText(const char* label,const char* value) {
        std::string text=value;
        beginReadOnly(label);
        ImGui::InputText("##Value",&text,ImGuiInputTextFlags_ReadOnly);
        ImGui::SameLine(); ImGui::TextWrapped("%s",label);
        endReadOnly();
    }
    static void readOnlyVector(const char* label,glm::vec3 value) {
        beginReadOnly(label);
        ImGui::DragFloat3("##Value",&value.x,0,0,0,"%.3f",ImGuiSliderFlags_NoInput);
        ImGui::SameLine(); ImGui::TextWrapped("%s",label);
        endReadOnly();
    }
    static bool editVector(const char* label,glm::vec3& value,float speed=0.05f) {
        ImGui::PushID(label); ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x*0.60f);
        const bool changed=ImGui::DragFloat3("##Value",&value.x,speed,0,0,"%.3f");
        ImGui::SameLine(); ImGui::TextWrapped("%s",label);
        ImGui::PopID();
        return changed && std::isfinite(value.x)&&std::isfinite(value.y)&&std::isfinite(value.z);
    }
    static bool editFloat(const char* label,float& value,float minimum,float maximum,float speed=0.01f) {
        ImGui::PushID(label); ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x*0.60f);
        const bool changed=ImGui::DragFloat("##Value",&value,speed,minimum,maximum,"%.3f",minimum<maximum?ImGuiSliderFlags_AlwaysClamp:ImGuiSliderFlags_None);
        ImGui::SameLine(); ImGui::TextWrapped("%s",label);
        ImGui::PopID(); return changed && std::isfinite(value);
    }
    static void properties(Object& object) {
        const auto id=std::to_string(object.id());
        ImGui::PushID(id.c_str());
        ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x*0.60f);
        ImGui::InputText("名称",&object.name);
        readOnlyText("ID",id.c_str());
        if(object.body) {
            ImGui::PushID("RigidBody");
            auto p=object.body->GetProperties();
            readOnlyText("类型",p.isStatic?"静态刚体":"动态刚体");
            if(editVector("位置",p.position)) object.body->SetPose(p.position,p.rotationDegrees);
            if(editVector("旋转（度）",p.rotationDegrees,0.5f)) object.body->SetPose(p.position,p.rotationDegrees);
            readOnlyVector("缩放",p.scale);
            if(!p.isStatic) {
                if(editFloat("质量（kg）",p.mass,0.001f,1000000.0f,0.1f)) object.body->SetMass(p.mass);
                if(editVector("线速度",p.velocity)) object.body->SetVelocity(p.velocity);
                if(editVector("角速度（rad/s）",p.angularVelocity)) object.body->SetAngularVelocity(p.angularVelocity);
                bool damping=editFloat("线性阻尼",p.linearDamping,0,1000);
                damping|=editFloat("角阻尼",p.angularDamping,0,1000);
                if(damping) object.body->SetDamping(p.linearDamping,p.angularDamping);
                readOnlyText("状态",p.sleeping?"休眠":"活动");
            }
            bool material=editFloat("静摩擦",p.staticFriction,0,1000);
            material|=editFloat("动摩擦",p.dynamicFriction,0,1000);
            material|=editFloat("恢复系数",p.restitution,0,1);
            if(material) object.body->SetMaterial(p.staticFriction,p.dynamicFriction,p.restitution);
            ImGui::PopID();
        }
        if(object.camera) {
            ImGui::PushID("Camera");
            auto& camera=*object.camera;
            readOnlyText("类型","相机");
            auto position=camera.position;
            if(editVector("位置",position)) camera.position=position;
            float yaw=camera.yaw,pitch=camera.pitch,fov=camera.fieldOfView;
            if(editFloat("偏航（度）",yaw,-360,360,0.5f)) camera.yaw=yaw;
            if(editFloat("俯仰（度）",pitch,-89,89,0.5f)) camera.pitch=pitch;
            if(editFloat("视野（度）",fov,1,120,0.1f)) camera.fieldOfView=fov;
            float nearPlane=camera.nearPlane,farPlane=camera.farPlane;
            if(editFloat("近裁剪",nearPlane,0.001f,camera.farPlane-0.001f)) camera.nearPlane=nearPlane;
            if(editFloat("远裁剪",farPlane,camera.nearPlane+0.001f,1000000,1)) camera.farPlane=farPlane;
            ImGui::PopID();
        }
        if(object.light) {
            ImGui::PushID("DirectionalLight");
            auto& light=*object.light;
            readOnlyText("类型","平行光");
            float azimuth=light.azimuth,elevation=light.elevation;
            if(editFloat("光源方位（度）",azimuth,0,0,0.5f)) light.azimuth=azimuth;
            if(editFloat("光源仰角（度）",elevation,0,0,0.5f)) light.elevation=elevation;
            ImGui::ColorEdit3("颜色 RGB",&light.color.x);
            float intensity=light.intensity;
            if(editFloat("光照强度",intensity,0,1000,0.01f)) light.intensity=intensity;
            ImGui::PopID();
        }
        if(object.meshRenderer) {
            ImGui::PushID("MeshRenderer");
            auto& mesh=*object.meshRenderer;
            readOnlyText("模型",mesh.modelLabel.empty()?Object::ModelName(mesh.model):mesh.modelLabel.c_str());
            if(!object.body&&!object.camera) {
                auto transform=object.transform();
                bool changed=editVector("位置",transform.position);
                changed|=editVector("旋转（度）",transform.rotationDegrees,0.5f);
                changed|=editVector("缩放",transform.scale);
                if(changed)object.setTransform(transform);
            }
            MaterialEditor::draw(mesh.material,mesh.color,mesh.surface);
            ImGui::PopID();
        } else if(!object.body&&!object.camera&&!object.light) {
            readOnlyText("类型","对象");
            auto transform=object.transform();
            bool changed=editVector("位置",transform.position);
            changed|=editVector("旋转（度）",transform.rotationDegrees,0.5f);
            changed|=editVector("缩放",transform.scale);
            if(changed)object.setTransform(transform);
        }
        ImGui::PopItemWidth();
        ImGui::PopID();
    }
};
} // namespace engine
