#pragma once
#include "Scene/Scene.h"
#include "Editor/EditorHistory.h"
#include "Imgui/EditWidgets.h"
#include "FlowGLInterop.h"
#include <glm/gtc/quaternion.hpp>
#include <future>
#include <utility>

namespace engine::gas {
using Settings=FlowSimulation::Settings;
using Json=nlohmann::json;
inline constexpr char typeId[]="particles.gas";
inline bool smoke(const Object& o){return o.specialData.value("preset","fire")=="smoke";}
inline const char* key(bool mist){return mist?"smoke":"fire";}

// One Flow grid per scene. Each object retains an independent simulation/render layer.
struct Device {
    FlowContext context;
    std::shared_ptr<FlowSimulation::SharedGrid> domain=std::make_shared<FlowSimulation::SharedGrid>(context);
    std::unique_ptr<FlowGLInterop> renderer;
};
struct Runtime final:ObjectRuntime {
    std::shared_ptr<Device> device;
    std::unique_ptr<FlowSimulation> grid;
    std::string error;
    void fail(const std::exception& e){
        error=e.what();
        grid.reset();
        device.reset();
    }
};
inline Runtime& runtime(Object& o){
    if(!o.specialRuntime)o.specialRuntime=std::make_shared<Runtime>();
    return static_cast<Runtime&>(*o.specialRuntime);
}

inline glm::vec3 emissionDirection(const Transform& pose){
    return glm::normalize(glm::quat(glm::radians(pose.rotationDegrees))*glm::vec3(0,1,0));
}
enum class Section { Read,Physics,Material };
inline Settings settings(Object& o,Section section=Section::Read){
    const bool mist=smoke(o);
    const auto defaults=FlowSimulation::Defaults(mist);
    Settings s=defaults;
    const auto& data=o.specialData;
    const auto preset=key(mist);
    static const Json empty=Json::object();
    const auto& j=data.contains(preset)?data.at(preset):empty;
    s.displayMode=data.value("voxels",false)?1:0;
    s.emitting=data.value("emitting",true);
    auto store=[&](const char* name,const auto& value){
        EditorHistory::touch(&o);
        o.specialData[preset][name]=value;
    };
    const bool physics=section==Section::Physics,material=section==Section::Material;
    auto number=[&](const char* name,const char* label,float& v,float speed,float lo,float hi,bool show){
        const float initial=v;
        v=std::clamp(j.value(name,initial),lo,hi);
        if(show&&ParameterReset::edit(v,initial,ImGui::DragFloat(label,&v,speed,lo,hi,"%.3f",ImGuiSliderFlags_AlwaysClamp)))store(name,v);
    };
    number("radius","发射半径",s.radius,.02f,.1f,5,physics);
    number("upwardVelocity","发射速度",s.upwardVelocity,.05f,0,30,physics);
    if(physics&&ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
        ImGui::SetTooltip("沿生成器局部 +Y 轴发射。调整 X 或 Z 旋转改变朝向，离开发射区后仍受浮力影响。");
    number("coupleRateVelocity","速度耦合强度",s.coupleRateVelocity,.1f,0,Settings::MaxVelocityCoupling,physics);
    if(physics&&ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
        ImGui::SetTooltip("控制发射区内气体速度接近目标速度的快慢。设为 0 时不施加发射速度，浮力仍生效。");
    number("smoke","烟雾",s.smoke,.02f,0,5,physics);
    if(!mist){
        number("temperature","温度",s.temperature,.05f,0,10,physics);
        number("fuel","燃料",s.fuel,.02f,0,5,physics);
        number("coolingRate","冷却速度",s.coolingRate,.02f,0,10,physics);
        number("ignitionTemperature","点火温度",s.ignitionTemperature,.01f,0,5,physics);
        number("burnRate","燃烧速率",s.burnRate,.05f,0,20,physics);
        number("temperatureBuoyancy","温度浮力",s.temperatureBuoyancy,.02f,0,10,physics);
        number("smokePerBurn","燃烧产烟",s.smokePerBurn,.05f,0,10,physics);
    }
    number("vorticityStrength","涡量强度",s.vorticityStrength,.01f,0,5,physics);
    number("velocityDamping","速度阻尼",s.velocityDamping,.005f,0,.99f,physics);
    number("smokeDissipation","烟雾消散",s.smokeDissipation,.01f,0,5,physics);
    number("cellSize","体素大小",s.cellSize,.01f,.08f,1,physics);
    if(material&&ParameterReset::edit(s.displayMode,0,ImGui::Combo("显示模式",&s.displayMode,"渲染\0体素\0"))){
        EditorHistory::touch(&o);o.specialData["voxels"]=s.displayMode==1;
    }
    number("detail","体积细节",s.detail,.01f,0,1,material);
    if(!mist)number("spill","火光照明",s.spill,.01f,0,3,material);
    number("shadowStrength","自阴影强度",s.shadowStrength,.01f,0,3,material);
    number("renderDensity","体积浓度",s.renderDensity,.05f,.1f,10,material);
    number("fireBrightness",mist?"烟雾亮度":"火焰亮度",s.fireBrightness,.05f,0,20,material);
    s.raySteps=std::clamp(j.value("raySteps",defaults.raySteps),32,256);
    if(material&&ParameterReset::edit(s.raySteps,defaults.raySteps,
       ImGui::DragInt("渲染步数",&s.raySteps,1,32,256,"%d",ImGuiSliderFlags_AlwaysClamp)))store("raySteps",s.raySteps);
    const bool colors=material&&ImGui::TreeNode(mist?"烟雾色表":"温度色表");
    if(mist){
        number("smokeColorDensity","密度上限",s.smokeColorDensity,.02f,.01f,10,colors);
        number("smokeOpacity","不透明度",s.smokeOpacity,.02f,0,5,colors&&!s.displayMode);
        s.smokeColors=j.value("smokeColors",defaults.smokeColors);
        constexpr const char* labels[]={"稀薄颜色","中等颜色","浓密颜色"};
        if(colors)for(int i=0;i<3;++i){
            auto& c=s.smokeColors[i];
            if(ParameterReset::edit(c,defaults.smokeColors[i],ImGui::ColorEdit3(labels[i],c.data(),ImGuiColorEditFlags_NoOptions)))
                store("smokeColors",s.smokeColors);
        }
    }else{
        number("colormapMaxTemperature","色表温度上限",s.colormapMaxTemperature,.01f,.01f,10,colors);
        s.colormapPositions=j.value("colormapPositions",defaults.colormapPositions);
        s.colormapColors=j.value("colormapColors",defaults.colormapColors);
        s.colormapIntensities=j.value("colormapIntensities",defaults.colormapIntensities);
        auto& p=s.colormapPositions;
        for(int i=0;i<6;++i)p[i]=std::clamp(p[i],i?p[i-1]+.001f:0.f,1.f-(5-i)*.001f);
        if(colors)for(int i=0;i<6;++i){
            ImGui::PushID(i);
            ImGui::Text("节点 %d",i+1);
            const float lo=i?p[i-1]+.001f:0.f,hi=std::max(lo,i<5?p[i+1]-.001f:1.f);
            if(ParameterReset::edit(p[i],defaults.colormapPositions[i],ImGui::DragFloat("温度位置",&p[i],.005f,lo,hi,"%.3f",ImGuiSliderFlags_AlwaysClamp))){
                p[i]=std::clamp(p[i],lo,hi);
                store("colormapPositions",p);
            }
            auto& c=s.colormapColors[i];
            if(ParameterReset::edit(c,defaults.colormapColors[i],ImGui::ColorEdit4("颜色",c.data(),ImGuiColorEditFlags_NoOptions|ImGuiColorEditFlags_AlphaBar)))
                store("colormapColors",s.colormapColors);
            auto& intensity=s.colormapIntensities[i];
            if(ParameterReset::edit(intensity,defaults.colormapIntensities[i],ImGui::DragFloat("发光强度",&intensity,.05f,0,100,"%.2f",ImGuiSliderFlags_AlwaysClamp)))
                store("colormapIntensities",s.colormapIntensities);
            ImGui::PopID();
        }
    }
    if(colors){
        if(ImGui::Button("恢复色表")){
            EditorHistory::touch(&o);
            auto& saved=o.specialData[preset];
            if(saved.is_object())for(auto name:{"smokeColorDensity","smokeOpacity","smokeColors","colormapMaxTemperature","colormapPositions","colormapColors","colormapIntensities"})saved.erase(name);
        }
        ImGui::TreePop();
    }
    return s;
}
inline void panel(Scene&,Object& o){
    auto& data=o.specialData;
    int mode=smoke(o)?1:0;
    if(ParameterReset::edit(mode,0,ImGui::Combo("生成器预设",&mode,"火焰\0烟雾\0"))){
        EditorHistory::touch(&o);data["preset"]=key(mode==1);
    }
    bool emit=data.value("emitting",true);
    if(ParameterReset::edit(emit,true,ImGui::Checkbox("持续发射",&emit))){
        EditorHistory::touch(&o);data["emitting"]=emit;
    }
    if(o.specialRuntime&&!runtime(o).grid&&runtime(o).error.empty())ImGui::TextUnformatted("正在初始化 NVIDIA Flow…");
    if(o.specialRuntime&&!runtime(o).error.empty())ImGui::TextWrapped("Flow: %s",runtime(o).error.c_str());
}
inline float worldRadius(const Object& o,float radius){
    const auto scale=glm::abs(o.transform().scale);
    return std::clamp(radius*std::max({scale.x,scale.y,scale.z}),.1f,5.f);
}
inline void install(Scene& scene){
    ParticleGeneratorType t;
    t.id=typeId;t.name="气体生成器";t.scaleLabel="发射缩放";
    t.create=[](Scene&,glm::vec3 p){
        auto o=std::make_unique<Object>("气体生成器");
        o->specialBox=true;o->specialData["preset"]="fire";
        Transform pose;pose.position=p;o->setTransform(pose);
        return o;
    };
    t.restore=[](Scene&,Object& o){
        o.specialBox=true;
        if(o.specialData.is_object())o.specialData.erase("hideBox");
    };
    t.debugEmissionDirection=[](const Object& o){return emissionDirection(o.transform());};
    t.debugSphereRadius=[](const Object& o){
        const bool mist=smoke(o);
        const auto it=o.specialData.find(key(mist));
        const float initial=FlowSimulation::Defaults(mist).radius;
        const float radius=it!=o.specialData.end()&&it->is_object()?it->value("radius",initial):initial;
        return worldRadius(o,std::clamp(radius,.1f,5.f));
    };
    t.drawIcon=[](ImDrawList& draw,glm::vec2 p,float d,bool selected){
        const auto color=selected?IM_COL32_WHITE:IM_COL32(255,166,98,255);
        for(float x:{-5.f,0.f,5.f}){
            const float y=x==0?-2.f:1.f;
            draw.AddBezierCubic({p.x+x*d,p.y+(y+6)*d},{p.x+(x+5)*d,p.y+(y+1)*d},
                {p.x+(x-5)*d,p.y+(y-1)*d},{p.x+x*d,p.y+(y-6)*d},color,1.8f*d);
        }
    };
    t.actions["gasParticleStats"]=[](Scene&,Object& o,const Json&){
        auto& r=runtime(o);
        if(!r.error.empty())throw std::runtime_error(r.error);
        if(!r.device)return Json{};
        auto& p=r.device->domain->exchange.mesh.particles;
        return Json{{"cells",p.submittedCells},{"wind",p.sampledWind},{"impulse",p.reaction}};
    };
    t.actions["gasParticleVerify"]=[](Scene&,Object& o,const Json&){
        auto& r=runtime(o);
        if(!r.error.empty())throw std::runtime_error(r.error);
        if(!r.device)return Json{};
        auto& p=r.device->domain->exchange.mesh.particles;
        p.verify=true;
        return Json{{"impulse",p.reaction},{"wind",p.sampledWind},{"cells",p.submittedCells},
                    {"checks",p.checks},{"max_change",p.maxChange}};
    };
    t.setDisplayMode=[](Object& o,bool voxels){
        if(voxels)o.specialData["voxels"]=true;
        else o.specialData.erase("voxels");
    };
    t.drawParameters=panel;
    t.parameterSections={
        {"物理参数",[](Scene&,Object& o){settings(o,Section::Physics);}},
        {"材质参数",[](Scene&,Object& o){settings(o,Section::Material);}}
    };
    scene.registerParticleGenerator(std::move(t));
}
class Generators {
    std::weak_ptr<Device> device_;
    // Cold Vulkan pipeline creation can take seconds. The worker owns a private
    // device until the first grid is ready. It never touches GL or scene objects.
    struct Startup {
        std::shared_ptr<Device> device=std::make_shared<Device>();
        std::unique_ptr<FlowSimulation> grid=std::make_unique<FlowSimulation>(device->context,device->domain);
    };
    std::future<Startup> startup_;
    bool prepare(Runtime& r,bool mist){
        if(auto d=device_.lock()){
            r.device=std::move(d);
            r.grid=std::make_unique<FlowSimulation>(r.device->context,r.device->domain);
            return true;
        }
        if(!startup_.valid()){
            startup_=std::async(std::launch::async,[mist]{
                Startup result;
                result.grid->SetSmoke(mist);
                result.grid->SetSceneActive(true);
                return result;
            });
        }
        if(startup_.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return false;
        auto first=startup_.get();
        GL::Load();
        first.device->renderer=std::make_unique<FlowGLInterop>(first.device->context);
        device_=r.device=std::move(first.device);
        r.grid=std::move(first.grid);
        return true;
    }
public:
    bool active()const{return !device_.expired();}
    static void bindBodies(Scene& scene,physx::PxScene& world,FlowRigidFeedback& rigid){
        rigid.begin();
        for(auto& o:scene.objects())o->forEachCollisionBody([&](RigidBody& b){
            if(b.GetActor()&&b.GetActor()==b.simulationActor())rigid.add(o->id(),b.GetActor(),world);
        });
    }
    void applyRigidForces(Scene& scene,physx::PxScene& world,float dt){
        if(auto d=device_.lock()){
            auto& rigid=d->domain->exchange.rigid;
            bindBodies(scene,world,rigid);
            rigid.apply(dt);
            auto& mesh=d->domain->exchange.mesh;
            auto* cuda=world.getCudaContextManager();
            if(!cuda)return;
            mesh.advance(dt);
            auto* physics=scene.editorPhysicsWorld();
            mesh.particles.step(physics?physics->particleManager.get():nullptr,dt);
            if(!mesh.active())return;
            for(auto& o:scene.objects()){
                o->forEachSoftBody([&](SoftBody& b){
                    auto& a=b.GetActor();
                    if(!b.IsStatic()&&a.getScene()==&world&&mesh.apply(b.flowId(),*cuda,a.getSimVelocityBufferD(),dt)){
                        a.markDirty(physx::PxDeformableVolumeDataFlag::eSIM_VELOCITY);
                        a.setWakeCounter(.4f);
                    }
                });
                if(auto* b=o->surfaceBody.get();b&&!b->fixed()&&b->flowActor().getScene()==&world){
                    if(b->cloth())b->setWind(mesh.wind(b->flowId()));
                    else if(mesh.apply(b->flowId(),*cuda,b->flowActor().getVelocityBufferD(),dt))b->wakeFromFlow();
                }
            }
        }
    }
    void update(Scene& scene,physx::PxScene& world,float dt){

        std::vector<FlowSimulation*> layers;
        bool requested=false;
        float largestCell=0;
        for(auto& obj:scene.objects()){
            if(obj->particleGenerator!=typeId)continue;
            auto& r=runtime(*obj);
            if(!r.error.empty())continue;
            requested=true;
            try{
                if(!r.grid&&!prepare(r,smoke(*obj)))continue;
                auto s=settings(*obj);
                if(auto* light=scene.light()){
                    const auto sun=-light->direction();
                    s.sunDirection={sun.x,sun.y,sun.z};
                    const auto rgb=glm::max(light->radiance()/3.f,glm::vec3(0));
                    s.sunColor={rgb.x,rgb.y,rgb.z};
                }else s.sunColor={0,0,0};
                const auto pose=obj->transform();
                const auto axis=emissionDirection(pose);
                s.emissionDirection={axis.x,axis.y,axis.z};
                for(int i=0;i<3;++i)s.position[i]=pose.position[i];
                // Flow uses a spherical world-space emitter. Enclose nonuniform scales.
                s.radius=worldRadius(*obj,s.radius);
                r.grid->SetSmoke(smoke(*obj));
                r.grid->GetSettings()=s;
                r.grid->SetSceneActive(true);
                largestCell=std::max(largestCell,s.cellSize);
                layers.push_back(r.grid.get());
            }catch(const std::exception& e){r.fail(e);}
        }
        if(!layers.empty())try{
            auto& grid=*layers.front();
            auto& rigid=device_.lock()->domain->exchange.rigid;
            bindBodies(scene,world,rigid);
            if(!(dt>0)||!rigid.active())rigid.invalidate();
            auto& mesh=device_.lock()->domain->exchange.mesh;
            mesh.begin();
            if(dt>0){
                if(auto* cuda=world.getCudaContextManager())for(auto& item:scene.objects()){
                    item->forEachSoftBody([&](SoftBody& b){
                        auto& a=b.GetActor();
                        if(a.getScene()==&world&&mesh.overlapsGas(a.getWorldBounds(),layers))mesh.add(b.flowId(),*cuda,a.getSimPositionInvMassBufferD(),
                            a.getSimVelocityBufferD(),a.getSimulationMesh()->getNbVertices(),nullptr,&a,b.IsStatic(),1,1);
                    });
                    if(auto* b=item->surfaceBody.get();b&&b->flowActor().getScene()==&world){
                        auto& a=b->flowActor();
                        if(!mesh.overlapsGas(a.getWorldBounds(),layers))continue;
                        mesh.add(b->flowId(),*cuda,a.getPositionInvMassBufferD(),a.getVelocityBufferD(),
                            b->flowCount(),&b->flowFaces(),nullptr,b->fixed(),b->flowDrag(),b->flowLift(),b->cloth()!=nullptr,b->takeReaction());
                    }
                }
                grid.SyncRigidBodies(world,{},largestCell);
            }
            mesh.finish();
            std::sort(layers.begin(),layers.end(),[](auto* a,auto* b){return a->LayerId()<b->LayerId();});
            layers.front()->UpdateLayers(dt,layers);
        }catch(const std::exception& e){
            for(auto& o:scene.objects())if(o->particleGenerator==typeId&&o->specialRuntime)runtime(*o).fail(e);
        }
        // Discard completed work if the user deleted the emitter while it was loading.
        if(!requested&&startup_.valid()&&startup_.wait_for(std::chrono::seconds(0))==std::future_status::ready)
            startup_={};
    }
    void draw(Scene& scene,const Camera& camera,int w,int h,unsigned waterFront=0){
        if(!active())return;
        std::vector<FlowSimulation*> layers;
        for(auto& obj:scene.objects())if(obj->particleGenerator==typeId&&obj->specialRuntime){
            auto& r=runtime(*obj);
            if(r.grid){
                // Draw also runs while the simulation is paused.
                r.grid->GetSettings().displayMode=obj->specialData.value("voxels",false)?1:0;
                layers.push_back(r.grid.get());
            }
        }
        if(layers.empty())return;
        // Stable reduction order even when the editor reorders objects.
        std::sort(layers.begin(),layers.end(),[](auto* a,auto* b){return a->LayerId()<b->LayerId();});
        try{device_.lock()->renderer->Draw(camera,w,h,layers.front(),layers,waterFront);}
        catch(const std::exception& e){
            for(auto& obj:scene.objects())if(obj->particleGenerator==typeId&&obj->specialRuntime)runtime(*obj).fail(e);
        }
    }
};
}
