#pragma once
#include "Core/EditorPresentation.h"
#include "Imgui/Properties/PropertyWidgets.h"
#include "Imgui/CheckboxFlow.h"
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
            else if(key=="sceneCamera"){
                CheckboxFlow flags;
                flags.next("设置为场景相机");sceneCamera(scene,object);
                flags.next("调试网格");
                bool grid=camera.debugGrid;
                if(EditWidgets::parameter(grid,defaults.debugGrid,ImGui::Checkbox("调试网格",&grid)))
                    EditorHistory::setCameraValue(scene,object,"debugGrid",&SceneCamera::debugGrid,grid);
            }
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
        if(!EditorCode::panel("camera",action)){
            action("type");action("position");action("yaw");action("pitch");action("sceneCamera");
            if(action("cameraGroup")){action("fov");action("speed");action("near");action("far");}
        }
        ImGui::PopID();
    }
private:
    static void sceneCamera(Scene& scene,Object& object){
        bool active=scene.camera()==object.camera.get();
        ImGui::BeginDisabled(active);
        const bool select=ImGui::Checkbox("设置为场景相机",&active);
        ImGui::EndDisabled();
        const bool reset=ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)&&ImGui::IsMouseClicked(ImGuiMouseButton_Right);
        if(!select&&!reset)return;
        auto target=object.id();
        if(reset)for(const auto& item:scene.objects())if(item->camera){target=item->id();break;}
        const auto previous=EditorState::selection(scene).activeCamera;
        if(previous==target)return;
        const auto apply=[&scene](Object::Id id){
            if(scene.playerView())scene.setPlayerView(0);
            scene.setActiveCamera(id);
        };
        apply(target);
        EditorHistory::record("scene-camera",previous,target,apply,100,true);
    }
};
} // namespace engine
