#pragma once
#include "Scene/Scene.h"
#include "Scene/Prefab.h"
#include "Tools/Input.h"
#include "Editor/EditorHistory.h"

namespace engine {
// 物理调试发射器：读取调试面板参数，不依赖游戏脚本。
class PhysicsLauncher final {
public:
    void reset() noexcept { middleWasDown_=true;firing_=false; }
    void handleInput(Scene& scene,const PhysicsSettings& settings,const Input& input,bool blocked) {
        const auto revision=input.focusRevision();
        status_=blocked?"editor-blocked":!input.focused()?"unfocused":!scene.camera()?"no-camera":!settings.middleLaunch?"disabled":input.mouseDown(GLFW_MOUSE_BUTTON_MIDDLE)?"middle-down":"ready";
        if(revision!=focusRevision_){focusRevision_=revision;reset();}
        if(!input.focused()||blocked||!scene.camera()){
            reset();return;
        }
        const bool down=input.mouseDown(GLFW_MOUSE_BUTTON_MIDDLE);
        if(!settings.middleLaunch){reset();return;}
        if(settings.projectileKind!=0){
            particleButton(scene,settings,down);
            return;
        }
        if(down){
            const double now=glfwGetTime();
            if(now>=nextShot_&&(input.mousePressed(GLFW_MOUSE_BUTTON_MIDDLE)||!middleWasDown_||firing_)){
                fire(scene,settings);
            }
        } else firing_=false;
        middleWasDown_=down;
    }
    void particleButton(Scene& scene,const PhysicsSettings& settings,bool down){
        firing_=down&&(!middleWasDown_||firing_)&&!scene.paused()&&settings.useGpu;
        middleWasDown_=down;
    }
    bool firing()const noexcept{return firing_;}
    const std::string& error()const noexcept{return error_;}
    const std::string& status()const noexcept{return status_;}
    bool fire(Scene& scene,const PhysicsSettings& settings) {
        try {
            error_.clear();
            auto before=EditorState::selection(scene);
            const auto firstIndex=scene.objectCount();
            if(!fireObject(scene,settings))return false;
            EditorHistory::finishCreation(scene,std::move(before),firstIndex);
            return true;
        }
        catch(const std::exception& e){error_=e.what();firing_=false;return false;}
    }
private:
    friend class RuntimeProbe;
    bool fireObject(Scene& scene,const PhysicsSettings& settings) {
        if(settings.projectileType<0||settings.projectileType>2||settings.projectile<0||settings.projectile>=static_cast<int>(ModelType::Imported)||
           !std::isfinite(settings.launchSize)||settings.launchSize<.1f||settings.launchSize>10||
           !std::isfinite(settings.launchMass)||settings.launchMass<=0||!std::isfinite(settings.launchSpeed)||settings.launchSpeed<0)
            throw std::invalid_argument("Invalid projectile settings.");
        if(!scene.camera())return false;
        if(settings.projectileType==1){
            const auto type=static_cast<ModelType>(settings.projectile);
            const auto data=ModelBuilder::Create(type);
            float squared=0;for(const auto& v:data.vertices)squared=std::max(squared,glm::dot(v.position,v.position));
            const float radius=std::sqrt(squared)*settings.launchSize;const auto direction=scene.camera()->forward();
            const auto position=scene.camera()->position+direction*(radius+.25f);
            auto* object=scene.spawnSoftBody(type,position,direction*settings.launchSpeed,settings.launchSize,settings.launchMass);
            if(!object)return false;firing_=true;nextShot_=glfwGetTime()+std::clamp((radius*2+.25f)/std::max(settings.launchSpeed,1.f),.15f,.2f);return true;
        }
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
        const auto id=projectile->id();
        const auto selected=scene.selectionItems();
        try{
            if(settings.projectileType==2){
                scene.choosePhysics(*projectile,2);
                scene.selectHierarchyItems(selected);
            }
            projectile->body->SetMass(settings.launchMass);
            projectile->body->SetVelocity(direction*settings.launchSpeed);
        }catch(...){
            scene.destroyObject(id);scene.selectHierarchyItems(selected);throw;
        }
        firing_=true;
        nextShot_=glfwGetTime()+std::clamp((radius*2.f+.25f)/std::max(settings.launchSpeed,1.f),.15f,.2f);
        return true;
    }
private:
    std::string error_,status_;
    bool middleWasDown_=true,firing_=false;
    unsigned focusRevision_=0;
    double nextShot_=0;
};
} // namespace engine
