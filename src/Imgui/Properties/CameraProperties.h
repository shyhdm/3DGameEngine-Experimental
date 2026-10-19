#pragma once
#include "Imgui/Properties/PropertyWidgets.h"
#include "Scene/Scene.h"
#include "Tools/Camera.h"

namespace engine {
class CameraProperties final : private PropertyWidgets {
public:
    static void draw(Scene& scene,Object& object) {
        ImGui::PushID("Camera");
        auto& camera=*object.camera;
        EditorHistory::ValueEdit cameraEdit([]{});
        readOnlyText("类型","相机");
        auto position=camera.position;
        if(editVector("位置",position)) EditorHistory::setCameraValue(scene,object,"position",&SceneCamera::position,position);
        float yaw=camera.yaw,pitch=camera.pitch,fov=camera.fieldOfView;
        if(editFloat("偏航（度）",yaw,-360,360,0.5f)) EditorHistory::setCameraValue(scene,object,"yaw",&SceneCamera::yaw,yaw);
        if(editFloat("俯仰（度）",pitch,-89,89,0.5f)) EditorHistory::setCameraValue(scene,object,"pitch",&SceneCamera::pitch,pitch);
        if(ImGui::CollapsingHeader("相机参数",ImGuiTreeNodeFlags_DefaultOpen)){
            if(editFloat("视野（度）",fov,1,120,0.1f)) EditorHistory::setCameraValue(scene,object,"fieldOfView",&SceneCamera::fieldOfView,fov);
            float moveSpeed=camera.moveSpeed;
            if(editFloat("移动速度（米/秒）",moveSpeed,0,10000,.1f)) EditorHistory::setCameraValue(scene,object,"moveSpeed",&SceneCamera::moveSpeed,moveSpeed);
            float nearPlane=camera.nearPlane,farPlane=camera.farPlane;
            if(editFloat("近裁剪",nearPlane,0.001f,camera.farPlane-0.001f)) EditorHistory::setCameraValue(scene,object,"nearPlane",&SceneCamera::nearPlane,nearPlane);
            if(editFloat("远裁剪",farPlane,camera.nearPlane+0.001f,1000000,1)) EditorHistory::setCameraValue(scene,object,"farPlane",&SceneCamera::farPlane,farPlane);
        }
        ImGui::PopID();
    }

};
} // namespace engine
