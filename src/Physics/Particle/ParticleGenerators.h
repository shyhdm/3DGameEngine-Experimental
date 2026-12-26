#pragma once
#include "Scene/Scene.h"
#include "Editor/EditorHistory.h"
#include "Imgui/EditWidgets.h"
#include "ParticleManager.h"
#include "ReferenceView.h"
#include "WallSweep.h"
#include "Wetting.h"
#include <imgui.h>

namespace engine::particles {
using Json=nlohmann::json;
inline bool isEmitter(const Object& o){return o.particleGenerator=="particles.fluid"||o.particleGenerator=="particles.solid";}
inline Population& runtime(Object& o){
    if(!o.specialRuntime)o.specialRuntime=std::make_shared<Population>();
    return static_cast<Population&>(*o.specialRuntime);
}
inline bool sand(const Object& o){return o.particleGenerator=="particles.solid";}
inline float radius(const Object& o){
    float value=defaultMaterial(sand(o)).radius;
    if(o.specialData.contains("particleRadius"))value=o.specialData.at("particleRadius").get<float>();
    else if(o.specialData.contains("waterRadius")){
        // Only old archives encoded both radii as the fluid radius.
        value=std::clamp(o.specialData.at("waterRadius").get<float>(),.01f,.15f);
        if(sand(o))value/=.6f;
    }
    return std::clamp(value,LiquidGpu::MinParticleRadius,LiquidGpu::MaxParticleRadius);
}
enum class Section {ApplyAll,Physics,Material};
inline glm::vec2 colorThresholds(Object& o,bool edit,glm::vec2 defaults){
    auto& j=o.specialData;
    const glm::vec2 saved{j.value("thin",defaults.x),j.value("deep",defaults.y)};
    auto range=LiquidSurface::ClampColorRange(saved);
    if(edit){
        constexpr float speed=.01f;
        constexpr auto flags=ImGuiSliderFlags_AlwaysClamp;
        // Let shallow push deep forward, even from the minimum-width default.
        ImGui::DragFloat("浅水阈值",&range.x,speed,0,LiquidSurface::MaxShallow,"%.3f",flags);
        if(ImGui::IsItemClicked(ImGuiMouseButton_Right))range.x=defaults.x;
        range=LiquidSurface::ClampColorRange(range);
        ImGui::DragFloat("深水阈值",&range.y,speed,range.x+LiquidSurface::MinTransition,
                         LiquidSurface::MaxDeep,"%.3f",flags);
        if(ImGui::IsItemClicked(ImGuiMouseButton_Right)){
            range.y=defaults.y;
            range.x=std::min(range.x,range.y-LiquidSurface::MinTransition);
        }
        range=LiquidSurface::ClampColorRange(range);
    }
    if(range!=saved){
        if(edit)EditorHistory::touch(&o);
        j["thin"]=range.x;
        j["deep"]=range.y;
    }
    return range;
}
inline void configure(Object& o,LiquidGpu* g,Section section=Section::ApplyAll){
    const bool edit=section!=Section::ApplyAll;
    ParticlePreset preset(defaultMaterial(sand(o)));
    auto& j=o.specialData;
    auto field=[&](const char* key,const char* label,float& v,float lo,float hi,float speed=.01f){
        const float initial=v;
        v=std::clamp(j.value(key,v),lo,hi);
        if(edit&&ImGui::DragFloat(label,&v,speed,lo,hi,"%.3f",ImGuiSliderFlags_AlwaysClamp)){
            EditorHistory::touch(&o);j[key]=v;
        }
        if(edit&&EditWidgets::resetOnRightClick(v,initial,&o))j.erase(key);
    };
    auto color=[&](const char* key,const char* label,glm::vec3& v){
        const auto initial=v;
        if(j.contains(key))for(int i=0;i<3;i++)v[i]=j.at(key).at(i).get<float>();
        if(edit&&ImGui::ColorEdit3(label,&v.x,ImGuiColorEditFlags_NoOptions)){EditorHistory::touch(&o);j[key]={v.x,v.y,v.z};}
        if(edit&&EditWidgets::resetOnRightClick(v,initial,&o))j.erase(key);
    };
    if(section!=Section::Material){
        auto& density=preset.density;
        field("density","密度",density,.001f,100000.f,.05f);
        if(sand(o)){
            auto& p=preset.grains;
            field("friction","摩擦系数",p.friction,0,2);
            field("frictionScale","颗粒间摩擦倍率",p.particleFrictionScale,0,5);
            field("damping","速度阻尼",p.damping,0,10);
            field("adhesion","黏附强度",p.adhesion,0,10);
            field("adhesionScale","颗粒间黏附倍率",p.particleAdhesionScale,0,5);
            field("adhesionRadius","黏附范围倍率",p.adhesionRadiusScale,1.01f,5);
            field("gravity","重力倍率",p.gravityScale,-2,5);
        }else{
            auto& p=preset.fluid;
            field("viscosity","黏度",p.viscosity,0,100);
            field("damping","速度阻尼",p.damping,0,10);
            field("tension","表面张力",p.surfaceTension,0,10);
            field("cohesion","内聚力",p.cohesion,0,10);
            field("vorticity","涡量强度",p.vorticity,0,10);
            field("friction","摩擦",p.friction,0,2);
            field("adhesion","黏附",p.adhesion,0,10);
            field("gravity","重力倍率",p.gravityScale,-2,5);
        }
        if(g)preset.applyPhysics(*g);
    }
    if(section!=Section::Physics){
        const int defaultMode=preset.displayMode;
        auto& mode=preset.displayMode;
        mode=j.value("points",defaultMode==1)?1:0;
        if(edit){
            if(ImGui::Combo("显示模式",&mode,"渲染\0粒子\0")){
                EditorHistory::touch(&o);j["points"]=mode==1;
            }
            if(EditWidgets::resetOnRightClick(mode,defaultMode,&o)){
                j.erase("points");
            }
        }
        if(sand(o)){
            auto& m=preset.sand;
            auto& scale=preset.sandScale;
            field("sandScale","多边形渲染缩放",scale,.5f,2.5f);
            color("color","沙子颜色",m.color);
            field("roughness","粗糙度",m.roughness,.15f,.8f);
            field("sparkle","闪光强度",m.sparkle,0,4);
            field("mineral","反光矿物比例",m.mineralFraction,0,1);
            field("micro","微沙粒细节",m.microScale,2,20);
            field("occlusion","颗粒遮蔽",m.occlusion,0,2);
        }else{
            auto& m=preset.surface;
            color("color","深水颜色",m.color);color("thinColor","浅水颜色",m.thinColor);
            m.colorRange=colorThresholds(o,edit,m.colorRange);
            field("absorption","吸收",m.absorption,0,5);
            field("reflection","反射",m.reflection,0,2);
            field("refraction","折射",m.refraction,0,3);
            field("thickness","厚度",m.thickness,.1f,3);
            field("scale","粒子渲染倍率",m.particleScale,.5f,1.5f);
            field("smooth","平滑半径",m.smoothRadius,0,1);
            field("sharpness","平滑锐度",m.smoothSharpness,.1f,2);
            field("reject","深度阈值",m.depthRejection,0,20);
            const auto defaultIterations=m.smoothIterations;
            m.smoothIterations=j.value("iterations",m.smoothIterations);
            if(edit&&ImGui::SliderInt("平滑次数",&m.smoothIterations,0,5)){EditorHistory::touch(&o);j["iterations"]=m.smoothIterations;}
            if(edit&&EditWidgets::resetOnRightClick(m.smoothIterations,defaultIterations,&o))j.erase("iterations");
            field("foam","白水生成",m.foamEmission,0,10);
            field("foamOpacity","白水不透明度",m.foamOpacity,0,1);
            field("foamLifetime","白水消失时间（秒）",m.foamLifetime,0,30,.05f);
            if(edit&&ImGui::IsItemHovered())
                ImGui::SetTooltip("新白水的寿命在 0 到设定秒数之间随机取值。设为 0 停止生成，已有白水自然消失。");
        }
        if(g)preset.applyMaterial(*g);
    }
}
class Generators {
    static ParticleManager* current(Scene& scene){
        auto* physics=scene.editorPhysicsWorld();
        return physics?physics->particleManager.get():nullptr;
    }
    ColliderSweeps colliders_;
    float couplingStep_=0,wetStep_=0;
    std::unique_ptr<ReferenceView> backdrop_;
    std::shared_ptr<SkyEnvironment> sky_;
    std::weak_ptr<Population> shot_;
    double shotRemainder_=0;
    PhysicsSettings::ParticleJet jet_{};
    glm::vec3 origin_{},direction_{};
    std::string room_;
    glm::vec3 lightCenter_{},lightSize_{};
    bool tankOwner(const Object& o)const{
        return !room_.empty()&&o.specialData.value("tankOwner",false);
    }
    LiquidGpu& ensure(Scene& scene,Object& o){
        auto* physics=scene.editorPhysicsWorld();
        if(!physics||!physics->UsesGpu())throw std::runtime_error("请先在物理设置中启用 GPU");
        auto b=ParticleManager::get(*physics).acquire(Source::Generator,o.id(),defaultMaterial(sand(o)).species,radius(o));
        o.specialRuntime=b;
        b->originalSky=o.specialData.value("originalSky",defaultMaterial(sand(o)).originalSky);
        b->debugTank=tankOwner(o)&&o.specialBox;
        return *b->gpu;
    }
    static uint64_t preview(const Object& o){
        const auto tr=o.transform();
        return LiquidGpu::PreviewCount(tr.position,tr.scale,radius(o));
    }
    void generate(Scene& scene,Object& o,bool baseline=false){

        const auto n=preview(o);
        auto& gpu=ensure(scene,o);
        if(!n||n>gpu.GenerationCapacity())
            throw std::runtime_error("生成范围小于粒径，或超出全局粒子数量上限");
        if(gpu.Count()&&gpu.ActiveParticleRadius()!=radius(o))gpu.ClearForRadiusChange();
        fill(scene,o,baseline);
        if(EditorHistory::recording(scene))EditorHistory::record("generate:"+std::to_string(o.id()),false,true,
            [this,&scene,id=o.id(),baseline](bool redo){
                auto* obj=scene.findObject(id);
                if(!obj||!isEmitter(*obj))throw std::runtime_error("找不到原粒子生成器");
                if(auto* m=current(scene))m->clear(Source::Generator,id);
                obj->specialRuntime.reset();
                if(redo)fill(scene,*obj,baseline);
            },20,true);
    }
    void setupBounds(Object& o,LiquidGpu& g){
        if(tankOwner(o))g.EnableTank(lightCenter_,lightSize_);
        if(room_!="beach"&&glm::all(glm::greaterThan(lightSize_,glm::vec3(0))))g.SetLightBounds(lightCenter_,lightSize_);
    }
    void fill(Scene& scene,Object& o,bool baseline){
        auto& g=ensure(scene,o);
        auto& r=runtime(o);
        const float h=2*radius(o);
        g.position=o.transform().position;g.size=o.transform().scale;g.SetParticleRadius(radius(o));
        const auto n=g.RequestedCount();
        if(!n)throw std::runtime_error("生成范围小于粒径，或超出全局粒子数量上限");
        // The reset control must bypass all editor defaults, including material and scale.
        if(baseline&&tankOwner(o)&&room_!="beach"){
            if(sand(o))g.ResetSandTest();else g.ResetForScene();
            r.sampled=~std::uint64_t{0};r.loadSteps=1;r.calm=0;r.generatedDepth=g.size.y;
            r.error.clear();
            return;
        }
        configure(o,&g);
        setupBounds(o,g);
        const bool aligned=o.parentId()==0&&o.transform().rotationDegrees==glm::vec3(0);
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
        r.sampled=~std::uint64_t{0};r.loadSteps=1;r.calm=0;r.generatedDepth=g.size.y;
        r.error.clear();
    }
    void panel(Scene& scene,Object& o){
        if(ImGui::Button("生成")){
            try{generate(scene,o);}
            catch(const std::exception& e){runtime(o).error=e.what();}
        }
        ImGui::Text("生成数量 %llu",static_cast<unsigned long long>(preview(o)));
        float f=radius(o);
        if(ImGui::DragFloat("粒子半径",&f,.001f,LiquidGpu::MinParticleRadius,LiquidGpu::MaxParticleRadius,"%.4f",ImGuiSliderFlags_AlwaysClamp)){
            EditorHistory::touch(&o);
            o.specialData["particleRadius"]=f;
        }
        const float initial=defaultMaterial(sand(o)).radius;
        if(EditWidgets::resetOnRightClick(f,initial,&o)){
            o.specialData.erase("particleRadius");
            o.specialData.erase("waterRadius");
        }
        if(ImGui::IsItemHovered())ImGui::SetTooltip("半径仅影响当前生成器，点击生成后生效。");
        if(o.specialRuntime&&!runtime(o).error.empty())ImGui::TextWrapped("%s",runtime(o).error.c_str());
    }
    static void physicsPanel(Scene&,Object& o){
        configure(o,nullptr,Section::Physics);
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
            t.defaultScale={2,1,2};
            t.create=[solid,scale=t.defaultScale](Scene& s,glm::vec3 p){
                auto a=std::make_unique<Object>(solid?"固体生成器":"流体生成器");
                a->specialBox=true;
                Transform tr;tr.position=p;tr.scale=scale;a->setTransform(tr);return a;
            };
            t.restore=[](Scene&,Object& a){
                a.specialBox=!a.specialData.value("hideBox",false);
                // Authoring changes apply only on explicit regeneration.
            };
            t.onDestroy=[](Scene& scene,const Object& o){
                if(auto* manager=current(scene);manager&&o.id())
                    manager->clear(Source::Generator,o.id());
            };
            t.setDisplayMode=[](Object& o,bool points){
                if(points)o.specialData["points"]=true;
                else o.specialData.erase("points");
                if(o.specialRuntime)if(auto& gpu=runtime(o).gpu)gpu->SetDisplayMode(points?1:0);
            };
            t.drawParameters=[this](Scene& s,Object& o){panel(s,o);};
            t.parameterSections={
                {"物理参数",physicsPanel},
                {"材质参数",[](Scene&,Object& o){configure(o,o.specialRuntime?runtime(o).gpu.get():nullptr,Section::Material);}}
            };
            t.actions["generate"]=[this](Scene& s,Object& o,const Json& args){generate(s,o,args.is_object()&&args.value("baseline",false));return Json(runtime(o).gpu->Count());};
            t.actions["testShot"]=[this](Scene& s,Object& o,const Json&){
                PhysicsSettings settings;
                settings.projectileKind=1;settings.particleType=sand(o)?1:0;
                aim(s,settings,true,Source::Probe);
                auto batch=shot_.lock();if(!batch)return Json(0);
                auto before=batch->gpu->Count();
                // The inspector emits one shot without advancing scene time.
                step(s,1.f/60.f,true);
                aim(s,settings,false);
                return Json(batch->gpu->Count()-before);
            };
            auto report=[](Object& o,Population& r){
                if(!r.gpu)return Json{{"count",0}};
                auto& g=*r.gpu;
                std::vector<physx::PxVec4> x(g.Count()),v(g.Count());
                if(x.empty())return Json{{"count",0}};
                physx::PxScopedCudaLock lock(*r.world->GetCuda());
                auto* ctx=r.world->GetCuda()->getCudaContext();
                if(ctx->memcpyDtoH(x.data(),reinterpret_cast<CUdeviceptr>(g.buffer()->getPositionInvMasses()),x.size()*sizeof(x[0]))||
                   ctx->memcpyDtoH(v.data(),reinterpret_cast<CUdeviceptr>(g.buffer()->getVelocities()),v.size()*sizeof(v[0])))
                    throw std::runtime_error("Particle diagnostic readback failed");
                glm::vec3 lo(1.e30f),hi(-1.e30f);double y=0,vy=0,vz=0;float speed=0;
                for(size_t i=0;i<x.size();i++){
                    if(!x[i].isFinite()||!v[i].getXYZ().isFinite())throw std::runtime_error("Nonfinite particle");
                    glm::vec3 point{x[i].x,x[i].y,x[i].z};lo=glm::min(lo,point);hi=glm::max(hi,point);
                    speed=std::max(speed,v[i].getXYZ().magnitude());y+=point.y;vy+=v[i].y;vz+=v[i].z;
                }
                Json stats={{"count",g.Count()},{"sand_scale",sand(o)?g.SandRenderScale():0.f},{"radius",g.ActiveParticleRadius()},{"low",{lo.x,lo.y,lo.z}},{"high",{hi.x,hi.y,hi.z}},{"mean_y",y/x.size()},{"mean_vy",vy/x.size()},{"mean_vz",vz/x.size()},{"speed",speed},{"render_ms",g.GetRenderGpuMs()}};
                if(!sand(o)){
                    const auto range=g.GetRenderParameters().colorRange;
                    stats["color_range"]={range.x,range.y};
                    stats["material_range"]={o.specialData.value("thin",0.f),o.specialData.value("deep",.001f)};
                }
                return stats;
            };
            t.actions["stats"]=[report](Scene&,Object& o,const Json&){
                return report(o,runtime(o));
            };
            t.actions["shotStats"]=[report,solid](Scene& scene,Object& o,const Json&){
                if(auto* m=current(scene))for(auto& b:m->batches)
                    if(b->source==Source::Probe&&b->solid==solid)return report(o,*b);
                return Json{{"count",0}};
            };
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
    void aim(Scene& scene,const PhysicsSettings& settings,bool firing,Source source=Source::Launcher){
        auto* physics=scene.editorPhysicsWorld();
        if(!firing||!settings.projectileKind||!scene.camera()||scene.paused()||!physics||!physics->UsesGpu()){
            shot_.reset();shotRemainder_=0;return;
        }
        jet_=settings.jets[std::clamp(settings.particleType,0,1)];
        auto& manager=ParticleManager::get(*physics);
        if(!manager.remaining()){shot_.reset();shotRemainder_=0;return;}
        auto target=manager.acquire(source,0,jet_.species,jet_.particleRadius);
        if(shot_.lock()!=target)shotRemainder_=0;
        shot_=target;
        origin_=scene.camera()->position;
        direction_=scene.camera()->forward();
    }
    // A size gate alone cannot tell a sparse cloud from a compressed bed.
    // Ignore pending emitters. Fine fluid blocks can compact even without grains.
    static constexpr unsigned largeBed=32768;
    static constexpr unsigned largeFluid=131072;
    unsigned substeps(Scene& scene)const{
        auto* manager=current(scene);
        auto world=manager?manager->world:nullptr;
        if(!world||!manager->count())return 1;
        unsigned grains=0,loaded=0,steps=1,fluidSteps=1,fluids=0;
        bool locked=false,compound=false,heldFluid=false;
        for(auto& a:scene.objects()){
            compound|=a->body&&!a->body->compoundShapes().empty();
            locked|=a->hasSurface()||bool(a->player);
            a->forEachSoftBody([&](SoftBody&){locked=true;});
        }
        for(auto& a:manager->batches){
            auto& r=*a;
            if(!r.gpu||!r.gpu->Count()){r.loadSteps=1;r.calm=0;continue;}
            if(r.solid)grains+=r.gpu->Count();
            else {fluids+=r.gpu->Count();heldFluid|=r.loadSteps>1;}
        }
        const bool liquid=fluids!=0;
        if(!grains&&!heldFluid&&fluids<largeFluid){world->finishBoost(4);world->granularSteps(1);return 1;}
        const bool many=grains>=largeBed;
        const bool staticMix=grains&&liquid&&!locked&&world->staticOnly();
        const float gravity=world->GetScene().getGravity().magnitude();
        std::map<physx::PxPBDParticleSystem*,unsigned> iterations;
        for(auto& a:manager->batches){
            auto& r=*a;
            if(!r.gpu||!r.gpu->Count())continue;
            auto& g=*r.gpu;
            const bool solid=r.solid;
            if(solid)iterations.try_emplace(g.simulation(),4u);
            const float d=2*g.ActiveParticleRadius();
            const bool skip=solid ? !many&&(g.Count()<512||d>=.1f||r.generatedDepth<6*d)
                                  : fluids<largeFluid&&r.loadSteps==1;
            if(locked||skip){
                r.loadSteps=1;r.calm=0;continue;
            }
            if(!r.sweep)r.sweep=std::make_unique<WallSweep>(*world->GetCuda());
            // Rendering can ask for a schedule several times before a tick.
            // Sample fetched buffers and advance hysteresis only once per tick.
            const auto revision=world->GetSimulationRevision();
            const bool fresh=r.sampled!=revision;
            const float previous=r.sampled==~std::uint64_t{0}?0.f:r.pressure.occupancy;
            if(fresh){
                r.pressure=r.sweep->measure(*g.buffer(),d);
                r.sampled=revision;
            }
            const auto m=r.pressure;
            constexpr float tick=float(PhysicsDefaults::timeStep);
            const float scale=solid?g.GetSandSimulationParameters().gravityScale:g.GetParameters().gravityScale;
            const float travel=(m.speed+gravity*std::abs(scale)*tick)*tick/d;
            // Cell width 1.98 diameters: a regular lattice peaks at eight.
            const bool packed=m.occupancy>=4.f||m.peak>=14;
            if(!solid){
                // Use the same 1.98d cells at all radii. A regular lattice
                // peaks at eight. Extrapolate compression by at most one
                // quarter-cell load so a single grid crossing cannot dominate.
                if(fresh){
                    const float growth=previous>0?std::clamp(m.occupancy-previous,0.f,2.f):0.f;
                    const float predicted=m.occupancy+growth;
                    const bool closing=packed&&travel>.55f;
                    const bool loaded=m.peak>=40||predicted>=18.f;
                    // Promote before peak compression. A loaded bed stays
                    // supported even when cleanup crosses the population gate.
                    if(closing||loaded){
                        unsigned demand=(m.peak>=56||m.occupancy>=26.f||
                            (packed&&gravity*std::abs(scale)*tick*tick/d>.078f))?3u:2u;
                        r.loadSteps=std::max(r.loadSteps,demand);
                        r.calm=0;
                    }else if(r.loadSteps>1){
                        if(packed||travel>.45f)r.calm=0;
                        else if(++r.calm>=24){--r.loadSteps;r.calm=0;}
                    }
                }
                fluidSteps=std::max(fluidSteps,r.loadSteps);
                continue;
            }
            const bool impact=packed&&travel>.85f;
            const bool compression=m.peak>=20||m.occupancy>10.f;
            if(!many){
                // No extra simulation ticks for small populations. A compact
                // fast falling column can still need extra contact projections
                // for the impact. Drop them again when the load disperses.
                if(fresh){
                    if(!liquid&&(m.peak>=22||(impact&&travel>1.6f)))r.calm=8;
                    else if(r.calm)--r.calm;
                }
                if(r.calm&&!liquid)iterations[g.simulation()]=48;
                r.loadSteps=1;
                continue;
            }
            // Pick one support rate for a loaded bed. Chasing every peak
            // changes effective stiffness and pumps energy into the stack.
            // Calibrated for the 60 Hz impact tests: 4 steps at r=.022,
            // 5 at .020, 6 at .015. Cap the extreme compaction response.
            const unsigned support=std::clamp(unsigned(std::ceil(.168f/d)),3u,8u);
            if(impact||compression){
                r.loadSteps=std::max(r.loadSteps,support);
                if(m.peak>=80||m.occupancy>48.f)r.loadSteps=8;
                r.calm=0;
            }else if(fresh&&r.loadSteps>1){
                // Never classify the same bed as packed and ready to drop
                // to 60 Hz. Release only sustained, genuinely dispersed loads.
                if(packed||(m.occupancy>=2.f&&travel>.85f))r.calm=0;
                else if(++r.calm>=24){--r.loadSteps;r.calm=0;}
            }
            if(r.loadSteps>1)loaded+=g.Count();
            steps=std::max(steps,r.loadSteps);
        }
        if(loaded<largeBed)steps=1;
        // A moving boundary needs an impulse exchange on every shared tick.
        // Preserve the finer clock. Without the D6 group's 16 global iterations
        // a compressed bed needs additional position projections, not more broad phases.
        const auto common=std::max(steps,fluidSteps);
        if(compound&&!staticMix&&liquid&&steps>1){
            // Calibrated with the loaded block: 5 x 12 reduced bed height.
            // Reserve the full 16 only under high load, never on the actor.
            const unsigned projections=std::min(16u,4u*(common-1));
            for(auto& [ps,p]:iterations)p=std::max(p,projections);
        }
        unsigned budget=4;
        for(auto [ps,p]:iterations){
            unsigned old,v;ps->getSolverIterationCounts(old,v);
            if(old!=p)ps->setSolverIterationCounts(p,v);
            budget=std::max(budget,p);
        }
        world->finishBoost(budget);
        // Auxiliary grain steps run inside each native fluid tick.
        world->granularSteps(staticMix?(steps+fluidSteps-1)/fluidSteps:1u);
        return staticMix?fluidSteps:common;
    }
    void couplePhases(Scene& scene){
        auto* manager=current(scene);
        auto world=manager?manager->world:nullptr;
        if(!world)return;
        // Work on fetched buffers, before the rigid sweep and before compaction.
        if(float dt=std::exchange(couplingStep_,0.f);dt>0){
            std::vector<PhaseCoupling::Batch> batches;
            for(auto& a:manager->batches){
                auto& r=*a;
                if(!r.sweep||!r.gpu||!r.gpu->Count())continue;
                auto* b=r.gpu->buffer();
                const auto& path=world->split()&&r.solid?r.interval:r.sweep;
                if(path)if(auto start=path->start(*b))
                    batches.push_back({b,start,r.gpu->ActiveParticleRadius(),r.solid,r.gpu->GetParameters().gravityScale,
                        r.solid?r.gpu->GetSandSimulationParameters().friction:r.gpu->GetParameters().viscosity});
            }
            if(batches.size()>1)world->couple(batches,dt);
        }
    }
    void afterStep(Scene& scene){
        const float wetDt=std::exchange(wetStep_,0.f);
        auto* manager=current(scene);
        if(!manager||manager->batches.empty())return;
        auto world=manager->world;
        if(!world->split())colliders_.finish(*scene.editorPhysicsWorld());
        couplePhases(scene);
        for(auto& a:manager->batches){
            auto& r=*a;
            if(r.sweep&&r.gpu&&r.gpu->Count())
                r.sweep->finish(*r.gpu->buffer(),colliders_,r.gpu->ActiveParticleRadius(),
                    r.solid?0.f:wetDt,r.gpu->GetParameters().surfaceTension);
            if(r.gpu)r.gpu->CleanupFallenParticles();
            if(r.gpu&&!r.gpu->Count()){r.interval.reset();r.sweep.reset();}
        }
        world->releaseIdleStorage();
        std::erase_if(manager->batches,[&](auto& b){
            return !b->gpu->Count()&&b!=shot_.lock()&&(b->source!=Source::Generator||b.use_count()==1);
        });
    }
    void step(Scene& scene,float dt,bool emitOnly=false){
        auto* manager=current(scene);
        if(!manager||manager->batches.empty())return;
        auto world=manager->world;
        if(!emitOnly){
            wetStep_=dt;couplingStep_=dt;
            colliders_.begin(*scene.editorPhysicsWorld());
        }
        bool fluid=false;
        for(auto& a:manager->batches){
            auto& r=*a;if(!r.gpu)continue;
            auto& g=*r.gpu;
            if(shot_.lock()==a&&g.RemainingEmissionCapacity()){
                const float duration=std::min(dt,1.f/60.f);
                shotRemainder_+=double(jet_.rate)*duration;
                const auto requested=unsigned(shotRemainder_);shotRemainder_-=requested;
                if(requested)g.Emit(origin_+direction_*std::max(.6f,jet_.radius+.3f),direction_,
                                    jet_.speed,jet_.radius,requested,duration);
            }
            if(!emitOnly&&g.Count()){
                if(!r.solid)g.PrepareFluidStep(dt);
                fluid|=!r.solid&&g.GetParameters().surfaceTension>0;
                if(!r.sweep)r.sweep=std::make_unique<WallSweep>(*r.world->GetCuda());
                if(world->split()&&r.solid){
                    if(!r.interval)r.interval=std::make_unique<WallSweep>(*world->GetCuda());
                    r.interval->begin(*g.buffer());
                }
                if(!world->split()||!r.solid)r.sweep->begin(*g.buffer());
            }
        }
        if(emitOnly)return;
        if(fluid)for(auto& o:scene.objects()){
            if(o->assembly){
                for(const auto& part:o->assembly->parts())if(!part.soft&&part.body)
                    colliders_.wet(part.body->GetActor(),Wetting::coefficient(*o,part.node));
            }else if(o->body){
                auto value=Wetting::coefficient(*o);
                colliders_.wet(o->body->GetActor(),value);
                for(auto* shape:o->body->compoundShapes())colliders_.wetShape(shape,value);
            }
        }

        if(world->split()){
            colliders_.finish(*scene.editorPhysicsWorld());
            // Fixed shapes cannot exchange momentum. Advance the independent
            // grain scene up to the next common time only when water arrives.
            // Each microstep has CCD; interval stores the entire coupling path.
            for(unsigned i=0;i<world->grainSpan();++i){
                for(auto& a:manager->batches)if(a->solid){
                    auto& r=*a;
                    if(r.gpu&&r.gpu->Count())r.sweep->begin(*r.gpu->buffer());
                }
                world->solveGrains(couplingStep_/world->grainSpan());
                if(i+1<world->grainSpan())for(auto& a:manager->batches)if(a->solid){
                    auto& r=*a;
                    if(r.gpu&&r.gpu->Count())
                        r.sweep->finish(*r.gpu->buffer(),colliders_,r.gpu->ActiveParticleRadius());
                }
            }
        }
    }
    Scene::ParticleStats stats;
    bool populated(Scene& scene)const {
        auto* manager=current(scene);
        return manager&&manager->count()!=0;
    }
    bool reference(Scene& scene,int w,int h){
        if(room_.empty()||!scene.camera()||w<=0||h<=0||!populated(scene))return false;
        const auto& c=*scene.camera();
        Camera view{glm::lookAt(c.position,c.position+c.forward(),glm::vec3(0,1,0)),
            glm::perspective(glm::radians(c.fieldOfView),float(w)/h,.1f,100.f),0,c.position};
        const float az=glm::radians(21.f),el=glm::radians(59.f);
        draw(scene,view,w,h,{std::sin(az)*std::cos(el),std::sin(el),std::cos(az)*std::cos(el)},true);
        return true;
    }
    void draw(Scene& scene,Camera view,int w,int h,glm::vec3 sun,bool reference=false){
        stats={};
        if(!populated(scene))return;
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
        for(bool solid:{true,false})for(auto& a:current(scene)->batches)if(a->solid==solid){
            auto& r=*a;
            if(!r.gpu||!r.gpu->Count())continue;
            auto& g=*r.gpu;
            Camera particleView=view;
            if(!solid&&!reference&&r.originalSky){
                if(!sky_)sky_=SkyEnvironment::Shared();
                particleView.environment=sky_->Texture();
            }
            // Launcher and code populations have no owning material panel.
            const bool forcePoints=r.source!=Source::Generator&&scene.renderSettings().particleVoxels;
            g.Draw(particleView,w,h,forcePoints);
            if(reference&&r.debugTank&&scene.toolsVisible())
                g.DrawDebugBounds(view,w,h,room_!="beach");
            (solid?stats.sand:stats.water)+=g.Count();
            if(g.HasRenderTiming())(solid?stats.sandMs:stats.waterMs)+=g.GetRenderGpuMs();
            if(!forcePoints&&g.HasSandPassTiming()){
                stats.sandReady=true;stats.depth+=g.SandDepthMs();stats.shade+=g.SandShadeMs();
            }
            if(!forcePoints&&g.HasWaterPassTiming()){
                stats.waterReady=true;
                for(int k=0;k<LiquidSurface::TimingCount;++k)stats.passes[k]+=g.WaterPassMs(LiquidSurface::TimingPass(k));
            }
        }
    }
};
}
