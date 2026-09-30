#pragma once
#include "Scene/Scene.h"
#include "Scene/Object.h"
#include <imgui.h>
#include <limits>

namespace engine {
// Content for the peer hierarchy/properties tabs; selection stays in the scene.
class ObjectPanels final {
public:
    static void drawHierarchy(Scene* scene,const std::string& sceneName) {
        if(!scene) { ImGui::TextUnformatted("没有活动场景"); return; }
        ImGui::TextWrapped("%s · %zu 个对象",sceneName.c_str(),scene->objectCount());
        auto* selected=scene->selectedObject();
        const auto selectedId=selected?selected->id():0;
        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(std::min(scene->objectCount(),static_cast<std::size_t>(std::numeric_limits<int>::max()))));
        while(clipper.Step()) for(int i=clipper.DisplayStart;i<clipper.DisplayEnd;++i) {
            auto* object=scene->objectAt(static_cast<std::size_t>(i));
            if(!object) continue;
            const auto id=std::to_string(object->id());
            ImGui::PushID(id.c_str());
            if(ImGui::Selectable(object->name.c_str(),selectedId==object->id())) scene->selectObject(object);
            ImGui::PopID();
        }
    }
    static void drawProperties(Scene* scene) {
        auto* object=scene?scene->selectedObject():nullptr;
        if(!object) ImGui::TextUnformatted("未选中对象");
        else properties(*object);
    }

private:
    static void vector(const char* label,const glm::vec3& value) {
        ImGui::TextWrapped("%s：%.3f / %.3f / %.3f",label,value.x,value.y,value.z);
    }
    static void properties(const Object& object) {
        ImGui::TextWrapped("名称：%s",object.name.c_str());
        ImGui::Text("ID：%llu",static_cast<unsigned long long>(object.id()));
        if(object.body) {
            const auto p=object.body->GetProperties();
            ImGui::Text("类型：%s",p.isStatic?"静态刚体":"动态刚体");
            ImGui::Text("模型：%s",Object::ModelName(object.model));
            vector("位置",p.position);
            vector("旋转（度）",p.rotationDegrees);
            vector("缩放",p.scale);
            vector("颜色 RGB",object.color);
            if(!p.isStatic) {
                ImGui::Text("质量：%.3f kg",p.mass);
                vector("线速度",p.velocity);
                vector("角速度（rad/s）",p.angularVelocity);
                ImGui::Text("线性阻尼：%.3f",p.linearDamping);
                ImGui::Text("角阻尼：%.3f",p.angularDamping);
                ImGui::Text("状态：%s",p.sleeping?"休眠":"活动");
            }
            ImGui::Text("静摩擦：%.3f",p.staticFriction);
            ImGui::Text("动摩擦：%.3f",p.dynamicFriction);
            ImGui::Text("恢复系数：%.3f",p.restitution);
        } else if(object.camera) {
            ImGui::TextUnformatted("类型：相机");
            vector("位置",object.camera->position);
            ImGui::Text("偏航 / 俯仰：%.3f / %.3f",object.camera->yaw,object.camera->pitch);
            ImGui::Text("视野：%.3f",object.camera->fieldOfView);
            ImGui::Text("近裁剪：%.3f",object.camera->nearPlane);
            ImGui::Text("远裁剪：%.3f",object.camera->farPlane);
        } else {
            ImGui::TextUnformatted("类型：平行光");
            vector("方向",object.lightDirection);
            vector("颜色 RGB",object.color);
        }
    }
};
} // namespace engine
