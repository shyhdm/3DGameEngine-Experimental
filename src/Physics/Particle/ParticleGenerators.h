#pragma once
#include "Scene/Scene.h"
#include "Editor/EditorHistory.h"
#include "Physics/Particle/LiquidGpu.h"
#include "ReferenceView.h"
#include <imgui.h>

namespace engine::particles {
using Json=nlohmann::json;
inline bool isEmitter(const Object& o){return o.particleGenerator=="particles.fluid"||o.particleGenerator=="particles.solid";}
struct Population final:ObjectRuntime {
    std::shared_ptr<ParticleWorld> world;
    std::unique_ptr<LiquidGpu> gpu;
    bool spraying=false;
    double fraction=0;
    std::string error;
};
inline Population& runtime(Object& o){
    if(!o.specialRuntime)o.specialRuntime=std::make_shared<Population>();
    return static_cast<Population&>(*o.specialRuntime);
}
inline bool sand(const Object& o){return o.particleGenerator=="particles.solid";}
inline float radius(const Object& o){
    return std::clamp(o.specialData.value("waterRadius",SharedParticleSimulation::DefaultWaterRadius),.01f,.15f)/(sand(o)?.6f:1.f);
}
inline void configure(Object& o,LiquidGpu& g,bool edit){
    auto& j=o.specialData;
    auto field=[&](const char* key,const char* label,float& v,float lo,float hi,float speed=.01f){
        v=std::clamp(j.value(key,v),lo,hi);
        if(edit&&ImGui::DragFloat(label,&v,speed,lo,hi,"%.3f",ImGuiSliderFlags_AlwaysClamp)){
            EditorHistory::touch(&o);j[key]=v;
        }
    };
    auto color=[&](const char* key,const char* label,glm::vec3& v){
        if(j.contains(key))for(int i=0;i<3;i++)v[i]=j.at(key).at(i).get<float>();
        if(edit&&ImGui::ColorEdit3(label,&v.x)){EditorHistory::touch(&o);j[key]={v.x,v.y,v.z};}
    };
    if(edit){
        if(ImGui::Button("恢复模拟参数")){
            EditorHistory::touch(&o);
            for(auto key:{"viscosity","damping","tension","cohesion","vorticity","friction","adhesion",
                          "gravity","frictionScale","adhesionScale","adhesionRadius"})j.erase(key);
        }
        ImGui::SameLine();
        if(ImGui::Button("恢复渲染参数")){
            EditorHistory::touch(&o);
            for(auto key:{"sandScale","color","thinColor","thin","deep","absorption","reflection",
                          "refraction","thickness","scale","smooth","sharpness","reject","iterations",
                          "foam","foamOpacity","roughness","sparkle","mineral","micro","occlusion"})j.erase(key);
        }
    }
    float density=sand(o)?LiquidGpu::SandDensity:LiquidGpu::WaterDensity;
    field("density","密度",density,.001f,100000.f,.05f);
    g.SetDensity(density);
    if(sand(o)){
        LiquidGpu::SandSimulationParameters p;
        field("friction","摩擦系数",p.friction,0,2);
        field("frictionScale","颗粒间摩擦倍率",p.particleFrictionScale,0,5);
        field("damping","速度阻尼",p.damping,0,10);
        field("adhesion","黏附强度",p.adhesion,0,10);
        field("adhesionScale","颗粒间黏附倍率",p.particleAdhesionScale,0,5);
        field("adhesionRadius","黏附范围倍率",p.adhesionRadiusScale,1.01f,5);
        field("gravity","重力倍率",p.gravityScale,-2,5);
        g.SetSandSimulationParameters(p);
        if(edit)ImGui::SeparatorText("沙粒材质与光照");
        SandRenderer::Parameters m;
        float scale=LiquidGpu::DefaultSandRenderScale;
        field("sandScale","多边形渲染缩放",scale,.5f,2.5f);
        color("color","沙子颜色",m.color);
        field("roughness","粗糙度",m.roughness,.15f,.8f);
        field("sparkle","闪光强度",m.sparkle,0,4);
        field("mineral","反光矿物比例",m.mineralFraction,0,1);
        field("micro","微沙粒细节",m.microScale,2,20);
        field("occlusion","颗粒遮蔽",m.occlusion,0,2);
        g.SetSandRenderScale(scale);g.SetSandRenderParameters(m);
    }else{
        LiquidGpu::Parameters p;
        field("viscosity","黏度",p.viscosity,0,100);
        field("damping","速度阻尼",p.damping,0,10);
        field("tension","表面张力",p.surfaceTension,0,10);
        field("cohesion","内聚力",p.cohesion,0,10);
        field("vorticity","涡量强度",p.vorticity,0,10);
        field("friction","摩擦",p.friction,0,2);
        field("adhesion","黏附",p.adhesion,0,10);
        field("gravity","重力倍率",p.gravityScale,-2,5);
        g.SetParameters(p);
        if(edit)ImGui::SeparatorText("水面与白水");
        LiquidSurface::RenderParameters m;
        color("color","深水颜色",m.color);color("thinColor","浅水颜色",m.thinColor);
        field("thin","浅水阈值",m.colorRange.x,0,19.99f,.0001f);
        field("deep","深水阈值",m.colorRange.y,0,20,.0001f);
        field("absorption","吸收",m.absorption,0,5);
        field("reflection","反射",m.reflection,0,2);
        field("refraction","折射",m.refraction,0,3);
        field("thickness","厚度",m.thickness,.1f,3);
        field("scale","粒子渲染倍率",m.particleScale,.5f,1.5f);
        field("smooth","平滑半径",m.smoothRadius,0,1);
        field("sharpness","平滑锐度",m.smoothSharpness,.1f,2);
        field("reject","深度阈值",m.depthRejection,0,20);
        m.smoothIterations=j.value("iterations",m.smoothIterations);
        if(edit&&ImGui::SliderInt("平滑次数",&m.smoothIterations,0,5)){EditorHistory::touch(&o);j["iterations"]=m.smoothIterations;}
        field("foam","白水生成",m.foamEmission,0,10);
        field("foamOpacity","白水不透明度",m.foamOpacity,0,1);
        g.SetRenderParameters(m);
    }
    g.SetDisplayMode(j.value("points",false)?1:0);
}
class Generators {
    std::weak_ptr<ParticleWorld> world_;
    std::unique_ptr<ReferenceView> backdrop_;
    std::shared_ptr<SkyEnvironment> sky_;
    bool useReference_=true;
    Object::Id firingId_=0;
    double shotRemainder_=0;
    PhysicsSettings::ParticleJet jet_{};
    glm::vec3 origin_{},direction_{};
    std::string room_;
    glm::vec3 lightCenter_{},lightSize_{};
    bool tankOwner(const Object& o)const{
        return !room_.empty()&&o.specialData.value("tankOwner",false);
    }
    LiquidGpu& ensure(Scene& scene,Object& o){
        auto& r=runtime(o);
        if(!r.gpu){
            auto* physics=scene.editorPhysicsWorld();
            if(!physics||!physics->UsesGpu())throw std::runtime_error("请先在物理设置中启用 GPU");
            auto w=world_.lock();
            if(!w)world_=w=std::make_shared<ParticleWorld>(*physics);
            r.world=w;r.gpu=std::make_unique<LiquidGpu>(*w,false,sand(o));
        }
        return *r.gpu;
    }
    void generate(Scene& scene,Object& o,bool baseline=false){
        auto& r=runtime(o);
        auto& g=ensure(scene,o);
        const float h=2*radius(o);
        bool resize=false;
        for(auto& item:scene.objects())if(isEmitter(*item)&&item->specialRuntime){
            auto& other=runtime(*item);
            if(other.gpu&&(other.gpu->Count()||other.spraying)&&
                std::abs(other.gpu->ActiveParticleRadius()*(sand(*item)?.6f:1.f)-radius(o)*(sand(o)?.6f:1.f))>1.e-5f)
                resize=true;
        }
        g.position=o.transform().position;g.size=o.transform().scale;g.SetParticleRadius(radius(o));
        if(!glm::all(glm::greaterThan(g.size,glm::vec3(0))))throw std::runtime_error("生成尺寸必须为正数");
        const auto n=resize?(g.PreviewCount()<=LiquidGpu::MaxParticles?unsigned(g.PreviewCount()):0):g.RequestedCount();
        if(!n&&!o.specialData.value("spray",false)&&!(sand(o)&&o.specialData.value("beach",false)))throw std::runtime_error("生成范围小于粒径，或超出水沙合计 100 万粒子的容量");
        if(resize){
            for(auto& item:scene.objects())if(isEmitter(*item)&&item->specialRuntime){
                auto& old=runtime(*item);
                if(old.gpu)old.gpu->ClearForRadiusChange();
                old.fraction=0;old.spraying=false;
            }
        }
        // The reset control must bypass all editor defaults, including material and scale.
        if(baseline&&tankOwner(o)&&room_!="beach"){
            if(sand(o))g.ResetSandTest();else g.ResetForScene();
            r.error.clear();
            return;
        }
        configure(o,g,false);
        if(tankOwner(o))g.EnableTank(lightCenter_,lightSize_);
        if(room_!="beach"&&glm::all(glm::greaterThan(lightSize_,glm::vec3(0))))g.SetLightBounds(lightCenter_,lightSize_);
        const bool aligned=o.parentId()==0&&o.transform().rotationDegrees==glm::vec3(0);
        r.spraying=false;r.fraction=0;
        if(o.specialData.value("spray",false)){
            g.ClearForRadiusChange();r.spraying=true;
        }else if(sand(o)&&o.specialData.value("beach",false)){
            const auto placement=o.matrix();
            if(!g.ResetBeach(g.position,g.size,aligned?nullptr:&placement))throw std::runtime_error("沙滩每边至少 1 米，请检查尺寸及剩余容量");
        }else{
            if(aligned)g.Reset();
            else {
                std::vector<glm::vec3> points;points.reserve(n);
                const glm::ivec3 dims(glm::floor(g.size/h));
                const auto matrix=o.matrix();
                for(int z=0;z<dims.z;++z)for(int y=0;y<dims.y;++y)for(int x=0;x<dims.x;++x){
                    const auto local=(glm::vec3(x,y,z)-.5f*glm::vec3(dims-1))*h/g.size;
                    points.emplace_back(matrix*glm::vec4(local,1));
                }
                g.Reset(&points);
            }
        }
        r.error.clear();
    }
    void panel(Scene& scene,Object& o){
        auto& r=runtime(o);auto& j=o.specialData;
        ImGui::SeparatorText("生成器参数");
        if(!room_.empty()){
            ImGui::Checkbox("原项目渲染（仅水沙与测试房间）",&useReference_);
        }
        if(ImGui::Button(r.spraying?"停止喷射":"生成")){
            try{if(r.spraying)r.spraying=false;else generate(scene,o);}
            catch(const std::exception& e){r.error=e.what();}
        }
        ImGui::SameLine();
        if(ImGui::Button("清空")){o.specialRuntime.reset();return;}
        ImGui::SameLine();
        if(ImGui::Button("清空全部粒子")){
            for(auto& obj:scene.objects())if(isEmitter(*obj))obj->specialRuntime.reset();
            return;
        }
        ImGui::Text("%s  %u",sand(o)?"沙子":"水体",r.gpu?r.gpu->Count():0);
        if(!r.error.empty())ImGui::TextWrapped("%s",r.error.c_str());
        auto flag=[&](const char* key,const char* label){
            bool b=j.value(key,false);if(ImGui::Checkbox(label,&b)){EditorHistory::touch(&o);j[key]=b;}return b;
        };
        o.specialBox=!flag("hideBox","隐藏线框");ImGui::SameLine();flag("points","粒子显示");
        if(!sand(o)&&room_.empty())flag("originalSky","使用原项目天空反射");
        float f=radius(o),ratio=sand(o)?.6f:1.f;
        if(ImGui::DragFloat("粒子半径",&f,.001f,.01f/ratio,.15f/ratio,"%.4f",ImGuiSliderFlags_AlwaysClamp)){
            for(auto& a:scene.objects())if(isEmitter(*a)){EditorHistory::touch(a.get());a->specialData["waterRadius"]=f*ratio;}
        }
        if(ImGui::IsItemHovered())ImGui::SetTooltip("水半径 = 沙半径 × 0.6，更改半径后重新生成会清空全部旧粒子");
        if(flag("spray","连续喷射")){
            float speed=j.value("speed",3.f),nozzle=j.value("nozzle",.5f);int rate=j.value("rate",2000);
            bool beach=!sand(o)&&flag("beachJet","沙滩斜向水流");
            if(ImGui::DragFloat("喷口半径",&nozzle,.01f,.01f,5,"%.2f",ImGuiSliderFlags_AlwaysClamp)){EditorHistory::touch(&o);j["nozzle"]=nozzle;}
            if(ImGui::DragFloat("喷射速度",&speed,.1f,0,100,"%.2f",ImGuiSliderFlags_AlwaysClamp)){EditorHistory::touch(&o);j["speed"]=speed;}
            if(!beach&&ImGui::DragInt("每秒粒子数",&rate,10,1,1000000,"%d",ImGuiSliderFlags_AlwaysClamp)){EditorHistory::touch(&o);j["rate"]=rate;}
        }
        if(sand(o)&&!j.value("spray",false))flag("beach","沙滩斜坡");
        try{
        auto& g=ensure(scene,o);g.size=o.transform().scale;g.position=o.transform().position;
        g.SetParticleRadius(radius(o));
        ImGui::Text("填充数量 %llu   可用 %u",(unsigned long long)g.PreviewCount(),g.GenerationCapacity());
        configure(o,g,true);
        }catch(const std::exception& e){ImGui::TextWrapped("%s",e.what());}
    }
public:
    void settings(const Json& settings){
        room_=settings.value("particleRoom",std::string{});
        if(auto it=settings.find("particleLightBox");it!=settings.end()){
            for(int i=0;i<3;++i){
                lightCenter_[i]=it->at(i).get<float>();
                lightSize_[i]=it->at(3+i).get<float>();
            }
        }
    }
    void install(Scene& scene){
        for(bool solid:{false,true}){
            ParticleGeneratorType t;
            t.id=solid?"particles.solid":"particles.fluid";t.name=solid?"固体生成器":"流体生成器";t.scaleLabel="生成尺寸";
            t.create=[solid](Scene& s,glm::vec3 p){
                auto a=std::make_unique<Object>(solid?"固体生成器":"流体生成器");
                a->specialBox=true;a->specialData["material"]=solid?"sand":"water";
                for(auto& o:s.objects())if(isEmitter(*o)){a->specialData["waterRadius"]=o->specialData.value("waterRadius",SharedParticleSimulation::DefaultWaterRadius);break;}
                Transform tr;tr.position=p;tr.scale={2,1,2};a->setTransform(tr);return a;
            };
            t.restore=[](Scene&,Object& a){a.specialRuntime.reset();a.specialBox=!a.specialData.value("hideBox",false);};
            t.drawParameters=[this](Scene& s,Object& o){panel(s,o);};
            t.actions["generate"]=[this](Scene& s,Object& o,const Json& args){generate(s,o,args.is_object()&&args.value("baseline",false));return Json(runtime(o).gpu->Count());};
            t.actions["testShot"]=[this](Scene& s,Object& o,const Json&){
                PhysicsSettings settings;
                settings.projectileKind=sand(o)?2:1;
                aim(s,settings,true);
                if(firingId_!=o.id())throw std::runtime_error("Particle launch target unavailable");
                step(s,1.f/60.f);
                aim(s,settings,false);
                return Json(runtime(o).gpu->Count());
            };
            t.actions["stats"]=[](Scene&,Object& o,const Json&){
                auto& r=runtime(o);if(!r.gpu)return Json{{"count",0}};
                auto& g=*r.gpu;
                std::vector<physx::PxVec4> x(g.Count()),v(g.Count());
                if(x.empty())return Json{{"count",0}};
                physx::PxScopedCudaLock lock(*r.world->GetCuda());
                auto* ctx=r.world->GetCuda()->getCudaContext();
                if(ctx->memcpyDtoH(x.data(),reinterpret_cast<CUdeviceptr>(g.buffer()->getPositionInvMasses()),x.size()*sizeof(x[0]))||
                   ctx->memcpyDtoH(v.data(),reinterpret_cast<CUdeviceptr>(g.buffer()->getVelocities()),v.size()*sizeof(v[0])))
                    throw std::runtime_error("Particle diagnostic readback failed");
                glm::vec3 lo(1.e30f),hi(-1.e30f);double y=0;float speed=0;
                for(size_t i=0;i<x.size();i++){
                    if(!x[i].isFinite()||!v[i].getXYZ().isFinite())throw std::runtime_error("Nonfinite particle");
                    glm::vec3 point{x[i].x,x[i].y,x[i].z};lo=glm::min(lo,point);hi=glm::max(hi,point);
                    speed=std::max(speed,v[i].getXYZ().magnitude());y+=point.y;
                }
                return Json{{"count",g.Count()},{"sand_scale",sand(o)?g.SandRenderScale():0.f},{"radius",g.ActiveParticleRadius()},{"low",{lo.x,lo.y,lo.z}},{"high",{hi.x,hi.y,hi.z}},{"mean_y",y/x.size()},{"speed",speed},{"render_ms",g.GetRenderGpuMs()}};
            };
            t.actions["clear"]=[](Scene&,Object& o,const Json&){o.specialRuntime.reset();return Json(true);};
            t.drawIcon=[solid](ImDrawList& draw,glm::vec2 p,float d,bool selected){
                ImVec2 c(p.x,p.y);auto color=solid?IM_COL32(255,188,79,255):IM_COL32(68,203,255,255);
                draw.AddCircleFilled(c,11*d,IM_COL32(16,25,38,220));
                if(selected)draw.AddCircle(c,12*d,IM_COL32_WHITE,24,2*d);
                if(solid)for(auto q:{glm::vec2(0,-4),glm::vec2(-4,3),glm::vec2(4,3)})draw.AddCircleFilled({p.x+q.x*d,p.y+q.y*d},3*d,color);
                else{draw.AddTriangleFilled({p.x,p.y-8*d},{p.x-5*d,p.y+1*d},{p.x+5*d,p.y+1*d},color);draw.AddCircleFilled({p.x,p.y+d},5*d,color);}
            };
            scene.registerParticleGenerator(std::move(t));
        }
    }
    void aim(Scene& scene,const PhysicsSettings& settings,bool firing){
        if(!firing||!settings.projectileKind||!scene.camera()||scene.paused()){
            firingId_=0;shotRemainder_=0;return;
        }
        auto* camera=scene.camera();
        const bool solid=settings.projectileKind==2;
        const auto type=solid?"particles.solid":"particles.fluid";
        auto* target=scene.selectedObject();
        if(!target||target->particleGenerator!=type){
            target=nullptr;
            for(auto& a:scene.objects())if(a->particleGenerator==type){target=a.get();break;}
        }
        if(!target){
            const auto before=scene.objectCount();
            auto selection=EditorState::selection(scene);
            target=&scene.createParticleGenerator(type,camera->position);
            target->specialBox=false;target->specialData["hideBox"]=true;
            EditorHistory::finishCreation(scene,std::move(selection),before);
        }
        if(firingId_!=target->id()){
            shotRemainder_=0;
            auto& r=runtime(*target);
            try{
                auto& g=ensure(scene,*target);
                if(!g.Count()){
                    float water=radius(*target)*(solid?.6f:1.f);
                    for(auto& a:scene.objects())if(isEmitter(*a)&&a->specialRuntime){
                        auto& other=runtime(*a);
                        if(other.gpu&&other.gpu->Count())water=other.gpu->ActiveParticleRadius()*(sand(*a)?.6f:1.f);
                    }
                    g.SetParticleRadius(water/(solid?.6f:1.f));
                    configure(*target,g,false);
                    if(tankOwner(*target))g.EnableTank(lightCenter_,lightSize_);
                    if(room_!="beach"&&lightSize_.x>0)g.SetLightBounds(lightCenter_,lightSize_);
                }
            }catch(const std::exception& e){r.error=e.what();firingId_=0;return;}
        }
        firingId_=target->id();
        jet_=settings.jets[solid];
        origin_=camera->position;direction_=camera->forward();
    }
    void afterStep(Scene& scene){
        if(world_.expired())return;
        for(auto& a:scene.objects())if(isEmitter(*a)&&a->specialRuntime){
            auto& r=runtime(*a);
            if(r.gpu)r.gpu->CleanupFallenParticles();
        }
    }
    void step(Scene& scene,float dt){
        if(world_.expired())return;
        for(auto& a:scene.objects())if(isEmitter(*a)&&a->specialRuntime){
            auto& r=runtime(*a);if(!r.gpu)continue;
            auto& g=*r.gpu;
            if(firingId_&&a->id()==firingId_&&g.RemainingEmissionCapacity()){
                const float duration=std::min(dt,1.f/60.f);
                shotRemainder_+=double(jet_.rate)*duration;
                const auto requested=unsigned(shotRemainder_);shotRemainder_-=requested;
                if(requested)g.Emit(origin_+direction_*std::max(.6f,jet_.radius+.3f),direction_,
                                    jet_.speed,jet_.radius,requested,duration);
            }
            if(!r.spraying)continue;
            auto& j=a->specialData;
            const auto tr=a->transform();
            if(!glm::all(glm::greaterThan(tr.scale,glm::vec3(0)))){r.spraying=false;r.error="生成尺寸必须为正数";continue;}
            const auto m=a->matrix();
            const float speed=std::clamp(j.value("speed",3.f),0.f,100.f);
            float nozzle=std::clamp(j.value("nozzle",.5f),.01f,std::max(.01f,.5f*std::min(tr.scale.x,tr.scale.z)));
            glm::vec3 origin=tr.position,dir=-glm::normalize(glm::vec3(m[1]));
            double rate=std::clamp(j.value("rate",2000),1,1000000);
            if(!sand(*a)&&j.value("beachJet",false)){
                const float radius=g.ActiveParticleRadius(),diameter=2*radius;
                nozzle=std::min(nozzle,std::max(.01f,std::min({tr.scale.x,tr.scale.y,tr.scale.z})*.5f-radius));
                float inset=nozzle+radius;
                origin=glm::vec3(m*glm::vec4(glm::vec3(-1,1,-1)*(.5f-inset/tr.scale),1));
                float diagonal=glm::length(glm::vec2(tr.scale.x,tr.scale.z));
                dir=glm::normalize(glm::mat3(m)*glm::vec3(1,diagonal*.0523f/tr.scale.y,1));
                rate=3.141592653589793*nozzle*nozzle*speed/(diameter*diameter*diameter);
            }
            r.fraction=std::min(r.fraction+rate*dt,double(LiquidGpu::MaxParticles));
            const auto n=unsigned(r.fraction);r.fraction-=n;
            if(n)g.Emit(origin,dir,speed,nozzle,n,dt);
            if(!g.RemainingEmissionCapacity())r.spraying=false;
        }
    }
    Scene::ParticleStats stats;
    bool reference(Scene& scene,int w,int h){
        if(room_.empty()||!useReference_||world_.expired()||!scene.camera()||w<=0||h<=0)return false;
        bool populated=false;
        for(auto& a:scene.objects())if(isEmitter(*a)&&a->specialRuntime){
            auto& r=runtime(*a);
            if(r.gpu&&r.gpu->Count()){populated=true;break;}
        }
        if(!populated)return false;
        const auto& c=*scene.camera();
        Camera view{glm::lookAt(c.position,c.position+c.forward(),glm::vec3(0,1,0)),
            glm::perspective(glm::radians(c.fieldOfView),float(w)/h,.1f,100.f),0,c.position};
        const float az=glm::radians(21.f),el=glm::radians(59.f);
        draw(scene,view,w,h,{std::sin(az)*std::cos(el),std::sin(el),std::cos(az)*std::cos(el)},true);
        return true;
    }
    void draw(Scene& scene,Camera view,int w,int h,glm::vec3 sun,bool reference=false){
        stats={};
        if(world_.expired())return;
        SceneLight::sun=sun;SceneLight::interiorPower=0;
        struct Bindings {
            GLint program=0,unit=0,sampler[8]{};
            Bindings(){
                glGetIntegerv(0x8B8D,&program);glGetIntegerv(0x84E0,&unit);
                for(unsigned i=0;i<8;++i){
                    gl::ActiveTexture(gl::Texture0+i);
                    glGetIntegerv(0x8919,&sampler[i]);gl::BindSampler(i,0);
                }
                gl::ActiveTexture(unit);
            }
            ~Bindings(){
                for(unsigned i=0;i<8;++i)gl::BindSampler(i,sampler[i]);
                gl::ActiveTexture(unit);gl::UseProgram(program);
            }
        } bindings;
        if(reference){
            glDisable(GL_CULL_FACE);glDisable(GL_BLEND);glDisable(GL_SCISSOR_TEST);
            glDisable(0x8DB9);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
            if(!backdrop_)backdrop_=std::make_unique<ReferenceView>();
            backdrop_->draw(view,w,h,room_=="enclosed");
        }
        for(bool solid:{true,false})for(auto& a:scene.objects())if(isEmitter(*a)&&sand(*a)==solid&&a->specialRuntime){
            auto& r=runtime(*a);
            if(!r.gpu||!r.gpu->Count())continue;
            auto& g=*r.gpu;
            Camera particleView=view;
            if(!solid&&!reference&&a->specialData.value("originalSky",false)){
                if(!sky_)sky_=SkyEnvironment::Shared();
                particleView.environment=sky_->Texture();
            }
            g.Draw(particleView,w,h);
            if(reference&&tankOwner(*a)&&scene.toolsVisible()&&a->specialBox)
                g.DrawDebugBounds(view,w,h,room_!="beach");
            (solid?stats.sand:stats.water)+=g.Count();
            if(g.HasRenderTiming())(solid?stats.sandMs:stats.waterMs)+=g.GetRenderGpuMs();
            if(g.HasSandPassTiming()){
                stats.sandReady=true;stats.depth+=g.SandDepthMs();stats.shade+=g.SandShadeMs();
            }
            if(g.HasWaterPassTiming()){
                stats.waterReady=true;
                for(int k=0;k<LiquidSurface::TimingCount;++k)stats.passes[k]+=g.WaterPassMs(LiquidSurface::TimingPass(k));
            }
        }
    }
};
}
