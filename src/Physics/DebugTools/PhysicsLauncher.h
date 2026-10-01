#pragma once
#include "Scene/Scene.h"
#include "Scene/Prefab.h"
#include "Tools/Input.h"

namespace engine {
// 物理调试发射器：读取调试面板参数，不依赖游戏脚本。
class PhysicsLauncher final {
public:
    void reset() noexcept { middleWasDown_=true;firing_=false; }
    void handleInput(Scene& scene,const PhysicsSettings& settings,const Input& input,bool blocked) {
        const auto revision=input.focusRevision();
        if(revision!=focusRevision_||!input.focused()||blocked||!scene.camera()){
            focusRevision_=revision;reset();return;
        }
        const bool down=input.mouseDown(GLFW_MOUSE_BUTTON_MIDDLE);
        if(!settings.middleLaunch){reset();return;}
        if(down){
            const double now=glfwGetTime();
            if(now>=nextShot_&&(!middleWasDown_||firing_)){
                fire(scene,settings);
            }
        } else firing_=false;
        middleWasDown_=down;
    }
    bool fire(Scene& scene,const PhysicsSettings& settings) {
        if(!scene.camera())return false;
        const Prefab* prefab=nullptr;
        for(const auto& candidate:Prefab::all())if(candidate.model==static_cast<ModelType>(settings.projectile)){prefab=&candidate;break;}
        if(!prefab)return false;
        const auto data=ModelBuilder::Create(prefab->model);
        float squared=0;
        for(const auto& vertex:data.vertices)squared=std::max(squared,glm::dot(vertex.position,vertex.position));
        const float radius=std::sqrt(squared)*settings.launchSize;
        const auto direction=scene.camera()->forward();
        auto* projectile=scene.spawnPrefab(prefab->name,scene.camera()->position+direction*(radius+.25f),settings.launchSize);
        if(!projectile||!projectile->body)return false;
        projectile->body->SetMass(settings.launchMass);projectile->body->SetVelocity(direction*settings.launchSpeed);
        firing_=true;
        nextShot_=glfwGetTime()+std::clamp((radius*2.f+.25f)/std::max(settings.launchSpeed,1.f),.15f,.2f);
        return true;
    }
private:
    bool middleWasDown_=true,firing_=false;
    unsigned focusRevision_=0;
    double nextShot_=0;
};
} // namespace engine
