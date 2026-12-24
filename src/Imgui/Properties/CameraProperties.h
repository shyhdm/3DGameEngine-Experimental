#pragma once
#include "Core/EditorPresentation.h"
#include "Imgui/Properties/PropertyWidgets.h"
#include "Scene/Scene.h"
#include "Tools/Camera.h"
#include <string_view>

namespace engine {
class CameraProperties final : private PropertyWidgets {
public:
    static void draw(Scene& scene,Object& object) {
        ImGui::PushID("Camera");
        const SceneCamera defaults{};
        auto& camera=*object.camera;
        EditorHistory::ValueEdit cameraEdit([]{});
        const auto action=[&](const char* raw){
            const std::string_view key=raw;
            if(key=="type")readOnlyText("类型","相机");
            else if(key=="position"){auto value=camera.position;if(editVector("位置",value,.05f,defaults.position))EditorHistory::setCameraValue(scene,object,"position",&SceneCamera::position,value);}
            else if(key=="cameraGroup")return ImGui::CollapsingHeader(EditorPresentation::label("presentation/CameraProperties/text/相机参数","相机参数").c_str(),ImGuiTreeNodeFlags_DefaultOpen);
            else {
                const auto edit=[&](const char* label,const char* id,float SceneCamera::* member,float lo,float hi,float step){float value=camera.*member;if(editFloat(label,value,defaults.*member,lo,hi,step))EditorHistory::setCameraValue(scene,object,id,member,value);};
                if(key=="yaw")edit("偏航（度）","yaw",&SceneCamera::yaw,-360,360,.5f);
                else if(key=="pitch")edit("俯仰（度）","pitch",&SceneCamera::pitch,-89,89,.5f);
                else if(key=="fov")edit("视野（度）","fieldOfView",&SceneCamera::fieldOfView,1,120,.1f);
                else if(key=="speed")edit("移动速度（米/秒）","moveSpeed",&SceneCamera::moveSpeed,0,10000,.1f);
                else if(key=="near")edit("近裁剪","nearPlane",&SceneCamera::nearPlane,.001f,camera.farPlane-.001f,.01f);
                else if(key=="far")edit("远裁剪","farPlane",&SceneCamera::farPlane,camera.nearPlane+.001f,1000000,1);
            }
            return true;
        };
        if(EditorCode::panel("camera",action)){ImGui::PopID();return;}
        readOnlyText("类型","相机");
        auto position=camera.position;
        if(editVector("位置",position,.05f,defaults.position)) EditorHistory::setCameraValue(scene,object,"position",&SceneCamera::position,position);
        float yaw=camera.yaw,pitch=camera.pitch,fov=camera.fieldOfView;
        if(editFloat("偏航（度）",yaw,defaults.yaw,-360,360,0.5f)) EditorHistory::setCameraValue(scene,object,"yaw",&SceneCamera::yaw,yaw);
        if(editFloat("俯仰（度）",pitch,defaults.pitch,-89,89,0.5f)) EditorHistory::setCameraValue(scene,object,"pitch",&SceneCamera::pitch,pitch);
        if(ImGui::CollapsingHeader(EditorPresentation::label("presentation/CameraProperties/text/相机参数","相机参数").c_str(),ImGuiTreeNodeFlags_DefaultOpen)){
            if(editFloat("视野（度）",fov,defaults.fieldOfView,1,120,0.1f)) EditorHistory::setCameraValue(scene,object,"fieldOfView",&SceneCamera::fieldOfView,fov);
            float moveSpeed=camera.moveSpeed;
            if(editFloat("移动速度（米/秒）",moveSpeed,defaults.moveSpeed,0,10000,.1f)) EditorHistory::setCameraValue(scene,object,"moveSpeed",&SceneCamera::moveSpeed,moveSpeed);
            float nearPlane=camera.nearPlane,farPlane=camera.farPlane;
            if(editFloat("近裁剪",nearPlane,defaults.nearPlane,0.001f,camera.farPlane-0.001f)) EditorHistory::setCameraValue(scene,object,"nearPlane",&SceneCamera::nearPlane,nearPlane);
            if(editFloat("远裁剪",farPlane,defaults.farPlane,camera.nearPlane+0.001f,1000000,1)) EditorHistory::setCameraValue(scene,object,"farPlane",&SceneCamera::farPlane,farPlane);
        }
        ImGui::PopID();
    }

};
} // namespace engine
