#include "Core/Window.h"
#include "Editor/SceneArchive.h"
#include "Physics/Particle/ParticleGenerators.h"
#include "Editor/ObjectDuplicator.h"
#include "Editor/SceneInteraction.h"
#include <atomic>
#include <fstream>
#include <iostream>
namespace engine::particles {
// Test-only stable IDs follow RemoveBelow's tail swaps. Never mistake a
// reclaimed particle that already exited for a new crossing of a panel.
struct ParticleTrace {
    static void start(LiquidGpu& g){g.cleanup_->AssignIds(0,g.Count(),0);}
    static CUdeviceptr ids(LiquidGpu& g){return g.cleanup_->Ids();}
};
}
using namespace engine;
static void check(bool ok,const char* msg){if(!ok)throw std::runtime_error(msg);}
class TankScene final:public Scene {
public:
    explicit TankScene(bool gpu,PhysicsSolver solver=PhysicsSolver::PGS):world(gpu,0,solver){}
    PhysicsWorld world;
    ~TankScene(){objects_.clear();}
    PhysicsWorld* editorPhysicsWorld()noexcept override{return &world;}
    void render(float,int,int)override{}
    Object& tank(){
        for(auto& o:objects_)if(o->persistentId=="water-sand:tank")return *o;
        throw std::runtime_error("Missing glass tank");
    }
};
static void drop(const std::filesystem::path& path,bool gpu){
    TankScene scene(gpu);
    check(scene.world.UsesGpu()==gpu,"Wrong PhysX backend");
    std::ifstream file(path);
    const auto archive=nlohmann::json::parse(file);
    SceneArchive::restore(scene,archive,path.parent_path());
    {
        SceneInteraction hand(scene);
        auto& group=scene.tank();
        const glm::vec3 eye{0,9,0},down{0,-1,0};
        hand.beginPointer(scene.world,eye,down);
        check(!hand.active(),"Static tank should not drag");
        hand.releasePhysicsDrag();
        scene.setPhysicsStatic(group,false);
        hand.beginPointer(scene.world,eye,down);
        check(hand.active()&&scene.selectedObject()==&group,"Lid hit did not grab tank");
        const float start=group.transform().position.y;
        for(int i=0;i<120;++i){
            hand.movePointer(eye+glm::vec3(0,std::min(2.f,(i+1)/30.f),0),down);
            scene.syncFixedJoints();scene.world.Update(1.f/60);scene.followFixedJoints();
            check(group.fixedJointCount()==5,"Lost joint during grab");
        }
        const float rise=group.transform().position.y-start;
        std::cout<<(gpu?"GPU":"CPU")<<" grab rise="<<rise<<std::endl;
        check(rise>1.f,"Mouse spring did not lift tank");
        hand.releasePhysicsDrag();
        check(!hand.active(),"Release failed");
        for(int i=0;i<120;++i){scene.syncFixedJoints();scene.world.Update(1.f/60);scene.followFixedJoints();}
        check(group.transform().position.y<start+.1f,"Tank did not fall after release");
    }
    SceneArchive::restore(scene,archive,path.parent_path());
    auto& tank=scene.tank();
    auto* base=scene.findObject(tank.fixedBaseId);
    check(base&&base->persistentId=="water-sand:3"&&base->parentId()==tank.id(),"Wrong fixed base");
    check(scene.physicsStaticState(tank)==1,"Expected static tank");
    auto clone=ObjectDuplicator::copy(scene,tank);
    check(clone->fixedBaseId&&clone->fixedBaseId!=tank.fixedBaseId,"Clone links to original");
    clone.reset();
    auto t=tank.transform();t.position.y+=5.f;t.rotationDegrees={17,24,-11};
    scene.setEditorTransform(tank,t);
    scene.setPhysicsStatic(tank,false);
    check(tank.fixedJointCount()==5&&scene.physicsStaticState(tank)==0,"Missing dynamic links");
    auto pose=[](Object* o){return o->body->GetActor()->getGlobalPose();};
    auto* root=base->body->GetActor();
    check(root->getNbShapes()==6&&root->getNbConstraints()==0,"Expected one compound actor");
    std::vector<std::pair<Object*,physx::PxTransform>> rest;
    for(auto* o:scene.descendants(tank.id()))if(o!=base)rest.emplace_back(o,pose(base).getInverse()*pose(o));
    check(rest.size()==5,"Unexpected member count");
    float sum=base->body->GetProperties().mass;
    for(auto& [o,t0]:rest)sum+=o->body->GetProperties().mass;
    auto* dynamic=root->is<physx::PxRigidDynamic>();
    check(dynamic&&std::abs(dynamic->getMass()-sum)<sum*1.e-5f,"Lost member mass");
    physx::PxU32 pos,vel;dynamic->getSolverIterationCounts(pos,vel);
    check(pos<16,"Fixed joint iteration override survived");
    base->body->SetVelocity({4,-2,1});
    float distance=0,angle=0,raw=0;
    for(int i=0;i<600;++i){
        scene.syncFixedJoints();scene.world.Update(1.f/60);
        for(auto& [o,initial]:rest){
            const auto& shapes=o->body->compoundShapes();
            check(shapes.size()==1&&o->body->simulationActor()==root,"Detached compound shape");
            physx::PxShape* local=nullptr;o->body->GetActor()->getShapes(&local,1);
            raw=std::max(raw,(shapes.front()->getLocalPose().p-(initial*local->getLocalPose()).p).magnitude());
        }
        scene.followFixedJoints();
        check(tank.fixedJointCount()==5,"Lost a joint");
        for(auto& [o,initial]:rest){
            auto relative=pose(base).getInverse()*pose(o);
            check(relative.isValid(),"Invalid pose");
            distance=std::max(distance,(relative.p-initial.p).magnitude());
            auto q=relative.q*initial.q.getConjugate();
            angle=std::max(angle,glm::degrees(2.f*std::atan2(q.getImaginaryPart().magnitude(),std::abs(q.w))));
        }
    }
    auto y=tank.transform().position.y;
    std::cout<<(gpu?"GPU":"CPU")<<" raw="<<raw<<" finalY="<<y<<" maxDistance="<<distance<<" maxDegrees="<<angle<<std::endl;
    check(y>1.f&&y<4.f,"Tank did not land");
    check(raw<.1f&&distance<.001f&&angle<.02f,"Excessive drift");
    scene.setPhysicsStatic(tank,true);check(!tank.fixedJointCount(),"Stale links");
    scene.setPhysicsStatic(tank,false);check(tank.fixedJointCount()==5,"Failed to reconnect");
    auto saved=SceneArchive::capture(scene);
    scene.detachObject(*rest.back().first);scene.syncFixedJoints();
    check(tank.fixedJointCount()==4,"Detached panel remains constrained");
    scene.destroyObject(base->id());scene.syncFixedJoints();
    check(!tank.fixedJointCount(),"Deleted base retained joints");
    SceneArchive::restore(scene,saved);scene.syncFixedJoints();
    check(scene.tank().fixedJointCount()==5,"Archive lost dynamic constraints");
}
static bool stress(const std::filesystem::path& path,int mode,int opening){
    using namespace physx;
    particles::Generators generators;
    std::ifstream settingsFile(path.parent_path().parent_path()/"physics.json");
    const auto settings=nlohmann::json::parse(settingsFile);
    generators.settings(settings);
    TankScene scene(true,settings.at("solver")=="PGS"?PhysicsSolver::PGS:defaultPhysicsSolver);
    generators.install(scene);
    std::ifstream file(path);
    SceneArchive::restore(scene,nlohmann::json::parse(file),path.parent_path());
    auto& tank=scene.tank();
    auto& base=*scene.findObject(tank.fixedBaseId);
    auto center=[&]{return base.body->GetActor()->getGlobalPose()*PxTransform(PxVec3(0,1.82f,0));};
    auto parts=scene.descendants(tank.id());
    struct Samples {Object* o;unsigned count;unsigned leaks=0,exits=0,crossings=0;std::vector<PxVec3> last;std::vector<unsigned char> left;};
    std::vector<Samples> populations;
    for(auto& o:scene.objects())if(particles::isEmitter(*o)){
        const unsigned n=scene.particleGeneratorAction(*o,"generate").get<unsigned>();
        check(n==(particles::sand(*o)?2592u:33852u),"Unexpected particle count");
        particles::ParticleTrace::start(*particles::runtime(*o).gpu);
        populations.push_back({o.get(),n});
    }
    check(populations.size()==2&&parts.size()==6,"Missing tank components");
    scene.setPhysicsStatic(tank,false);
    for(auto& s:populations){
        auto sim=particles::runtime(*s.o).gpu->simulation();
        check(sim->getParticleFlags().isSet(PxParticleFlag::eENABLE_SPECULATIVE_CCD),"Particle CCD disabled");
    }
    SceneInteraction hand(scene);
    const glm::vec3 eye{0,9,0},down{0,-1,0};
    std::vector<PxVec4> points;
    struct Panel { PxTransform from,to; PxVec3 half; int thin; };
    std::vector<Panel> panels;
    float speed=0,spin=0,height=0,tilt=1;
    auto previousPose=center();
    for(int i=-45;i<300;++i){
        if(i==-10&&opening){
            const int axis=opening==1?1:0;
            auto local=[&](Object* part){return center().transformInv(part->body->GetActor()->getGlobalPose().p);};
            auto it=std::max_element(parts.begin(),parts.end(),[&](auto a,auto b){return local(a)[axis]<local(b)[axis];});
            auto* wall=*it;
            parts.erase(it);
            if(opening==1){
                scene.detachObject(*wall);
                scene.setPhysicsStatic(*wall,true);
                auto tr=wall->transform();tr.position.x+=40.f;scene.setEditorTransform(*wall,tr);
            }else scene.destroyObject(wall->id());
            scene.syncFixedJoints();
        }
        if(mode==0){
            if(i==0){hand.beginPointer(scene.world,eye,down);check(hand.active(),"Grab failed");}
            if(i>=0&&i<220)hand.movePointer(eye+glm::vec3(4.f*std::sin(i*.155f),4.f+2.5f*std::sin(i*.13f),3.f*std::sin(i*.19f)),down);
            if(i==220)hand.releasePhysicsDrag();
        }else if(i>=0&&i<100){
            const auto c=center().p;
            const PxVec3 w=mode==1?PxVec3(0,5,0):mode==2?PxVec3(4,0,0):PxVec3(0,0,0);
            const PxVec3 v(0,mode==3?5.f:(c.y<5?4.f:.16f),0);
            for(auto* o:parts){
                auto* a=const_cast<PxRigidActor*>(o->body->GetActor())->is<PxRigidDynamic>();
                a->setAngularVelocity(w);
                a->setLinearVelocity(v+w.cross(a->getGlobalPose().p-c));
            }
        }else if(i==100&&mode==3)for(auto* o:parts)o->body->SetVelocity({4,-16,1});
        scene.syncFixedJoints();
        panels.clear();
        for(auto* part:parts){
            const auto* actor=part->body->GetActor();
            PxShape* shape=nullptr;
            check(actor->getShapes(&shape,1)==1&&shape->getGeometry().getType()==PxGeometryType::eBOX,"Expected glass panel");
            auto h=static_cast<const PxBoxGeometry&>(shape->getGeometry()).halfExtents;
            panels.push_back({actor->getGlobalPose()*shape->getLocalPose(),PxTransform(PxIdentity),h,
                h.x<h.y&&h.x<h.z?0:(h.y<h.z?1:2)});
        }
        scene.world.Update(1.f/60,[&](float dt){generators.step(scene,dt);},{},generators.substeps(scene),[&]{generators.afterStep(scene);});
        scene.followFixedJoints();generators.afterStep(scene);
        for(size_t k=0;k<parts.size();++k){
            auto* actor=parts[k]->body->GetActor();
            PxShape* shape=nullptr;
            actor->getShapes(&shape,1);
            panels[k].to=actor->getGlobalPose()*shape->getLocalPose();
        }
        check(tank.fixedJointCount()+1==parts.size(),"Lost fixed joint");
        const auto pose=center();
        const auto* actor=base.body->GetActor()->is<PxRigidDynamic>();
        speed=std::max(speed,actor->getLinearVelocity().magnitude());
        spin=std::max(spin,actor->getAngularVelocity().magnitude());
        height=std::max(height,pose.p.y);tilt=std::min(tilt,pose.q.rotate(PxVec3(0,1,0)).y);
        for(auto& s:populations){
            auto& r=particles::runtime(*s.o);
            auto& g=*r.gpu;
            check(g.Count()<=s.count,"Unexpected emission");
            std::vector<unsigned> ids(g.Count());
            points.resize(g.Count());
            PxScopedCudaLock lock(*r.world->GetCuda());
            if(g.Count())check(!r.world->GetCuda()->getCudaContext()->memcpyDtoH(points.data(),reinterpret_cast<CUdeviceptr>(g.buffer()->getPositionInvMasses()),points.size()*sizeof(PxVec4)),"Particle readback failed");
            if(g.Count())check(!r.world->GetCuda()->getCudaContext()->memcpyDtoH(ids.data(),particles::ParticleTrace::ids(g),ids.size()*sizeof(unsigned)),"ID readback failed");
            std::vector<bool> present(s.count);
            for(auto id:ids){check(id<s.count&&!present[id],"Invalid particle ID");present[id]=true;}
            if(g.Count()!=s.count)for(unsigned j=0;j<s.count;++j)
                check(present[j]||(!s.left.empty()&&s.left[j]),"Reclaimed before a valid exit");
            const PxVec3 half(3,1.72f,2);
            if(s.last.empty()){s.last.resize(s.count,PxVec3(0.f));s.left.resize(s.count);}
            for(size_t j=0;j<points.size();++j){
                auto id=ids[j];
                check(points[j].isFinite(),"Nonfinite particle");
                const auto p=pose.transformInv(points[j].getXYZ());
                const auto a=s.last[id];s.last[id]=p;
                // Continue checking both directions after a legitimate exit.
                // Test the actual moving mid-plane inside each finite panel.
                if(i>-45){
                    const auto old=previousPose.transform(a);
                    for(const auto& panel:panels){
                        int k=panel.thin;
                        auto u=panel.from.transformInv(old),v=panel.to.transformInv(points[j].getXYZ());
                        if(u[k]*v[k]>=0)continue;
                        auto hit=u+(v-u)*(u[k]/(u[k]-v[k]));
                        int m=(k+1)%3,n=(k+2)%3;
                        if(std::abs(hit[m])<panel.half[m]&&std::abs(hit[n])<panel.half[n]){
                            if(s.crossings++<6)std::cout<<"cross step="<<i<<" axis="<<k<<" h="<<panel.half[k]<<" from="<<u.x<<","<<u.y<<","<<u.z<<" to="<<v.x<<","<<v.y<<","<<v.z<<" worldY="<<old.y<<","<<points[j].y<<" exited="<<int(s.left[id])<<std::endl;
                        }
                    }
                }
                if(s.left[id])continue;
                float first=2;int face=0;
                for(int k=0;k<3;++k)if(std::abs(p[k])>half[k]+.002f){
                    float t=(std::copysign(half[k],p[k])-a[k])/(p[k]-a[k]);
                    if(t<first){first=t;face=(p[k]>0?1:-1)*(k+1);}
                }
                if(!face)continue;
                s.left[id]=1;
                if(i>=-10&&opening&&face==(opening==1?2:1))++s.exits;
                else if(!s.leaks++)std::cout<<"unexpected crossing step="<<i<<" face="<<face<<" p="<<p.x<<","<<p.y<<","<<p.z<<std::endl;
            }
        }
        previousPose=pose;
    }
    std::cout<<"opening="<<opening<<" ";
    std::cout<<"mode="<<mode<<" speed="<<speed<<" spin="<<spin<<" height="<<height<<" minUp="<<tilt<<std::endl;
    check(mode!=0||speed>8,"Insufficient drag speed");
    check(mode!=1||spin>4,"Insufficient rotation");
    check(mode!=2||tilt<-.95f,"Tank did not invert");
    check(mode!=3||(speed>15&&height>8&&center().p.y<4),"Impact was not exercised");
    bool ok=true;
    for(auto& s:populations){
        std::cout<<s.o->particleGenerator<<" count="<<s.count<<" exits="<<s.exits<<" leaks="<<s.leaks<<" panelCrossings="<<s.crossings<<std::endl;
        ok&=!s.leaks&&!s.crossings;
        if(opening&&mode==2)ok&=s.exits>0;
    }
    return ok;
}
// Exercise the editor path that changes the collision set while CUDA/GL
// particle buffers are registered. Include a free-standing panel.
static void openWhileRunning(const std::filesystem::path& path){
    using namespace physx;
    particles::Generators generators;
    TankScene scene(true);
    generators.install(scene);
    std::ifstream file(path);
    SceneArchive::restore(scene,nlohmann::json::parse(file),path.parent_path());
    auto& tank=scene.tank();
    auto parts=scene.descendants(tank.id());
    auto* lid=*std::max_element(parts.begin(),parts.end(),[](auto* a,auto* b){return a->transform().position.y<b->transform().position.y;});
    auto initial=lid->transform();
    const particles::Camera camera{glm::lookAt(glm::vec3(5,5,8),glm::vec3(0,1,0),glm::vec3(0,1,0)),
        glm::perspective(glm::radians(48.f),1.f,.1f,100.f),0,{5,5,8}};
    std::vector<Object*> emitters;
    for(auto& o:scene.objects())if(particles::isEmitter(*o))emitters.push_back(o.get());
    check(emitters.size()==2,"Lifecycle generators");
    for(int i=0;i<120;++i){
        if(i==0||i==30||i==60||i==90)for(auto* o:emitters)scene.particleGeneratorAction(*o,"generate");
        if(i==8||i==40||i==80)scene.setPhysicsStatic(tank,false);
        if(i==28||i==58||i==88)scene.setPhysicsStatic(tank,true);
        if(i<90){
            auto tr=initial;
            tr.position.x+=7.5f*std::abs(std::sin(float(i)*.25f));
            scene.setEditorTransform(*lid,tr);
        }
        if(i==90)scene.detachObject(*lid);
        if(i==100)scene.destroyObject(lid->id());
        if(i==105)emitters[0]->specialRuntime.reset();
        if(i==110)scene.particleGeneratorAction(*emitters[0],"generate");
        scene.syncFixedJoints();
        scene.world.Update(1.f/60,[&](float dt){generators.step(scene,dt);});
        scene.followFixedJoints();generators.afterStep(scene);
        for(auto* o:emitters)if(o->specialRuntime){
            auto& r=particles::runtime(*o);
            r.gpu->SetDisplayMode(1);
            r.gpu->Draw(camera,256,256);
            PxScopedCudaLock lock(*r.world->GetCuda());
            CudaDiagnostics::check(r.world->GetCuda()->getCudaContext()->streamSynchronize(nullptr).value,"tank upload",i);
        }
    }
    glFinish();
    for(auto* o:emitters)check(scene.particleGeneratorAction(*o,"stats").at("count")>0,"Lost population during lid edits");
    std::cout<<"PASS moving lid, joint rebuild, detach, delete, regenerate and CUDA/GL upload"<<std::endl;
}
// Isolate the extra sweep from native contacts. Send particles through both
// faces in one tick, past the end of the panel, and away from its surface.
static void independentPanel(const std::filesystem::path& path){
    using namespace physx;
    particles::Generators generators;
    TankScene scene(true);
    generators.install(scene);
    std::ifstream file(path);
    SceneArchive::restore(scene,nlohmann::json::parse(file),path.parent_path());
    auto parts=scene.descendants(scene.tank().id());
    auto* wall=*std::max_element(parts.begin(),parts.end(),[](auto* a,auto* b){return a->transform().position.x<b->transform().position.x;});
    scene.detachObject(*wall);
    auto tr=wall->transform();tr.position={0,10,0};scene.setEditorTransform(*wall,tr);
    particles::ColliderSweeps shapes;
    shapes.begin(scene.world);
    shapes.finish(scene.world);
    for(auto& o:scene.objects())if(particles::isEmitter(*o)){
        scene.particleGeneratorAction(*o,"generate");
        auto& r=particles::runtime(*o);auto& gpu=*r.gpu;
        const std::vector<glm::vec3> start={{-1,10,0},{1,10,0},{-1,10,3},{1,10,1}};
        gpu.Reset(&start);
        auto& buffer=*gpu.buffer();auto& cuda=*r.world->GetCuda();
        particles::WallSweep sweep(cuda);
        sweep.begin(buffer);
        PxVec4 points[4]={{1,10,0,1},{-1,10,0,1},{1,10,3,1},{2,10,1,1}};
        {
            PxScopedCudaLock lock(cuda);
            check(!cuda.getCudaContext()->memcpyHtoD(reinterpret_cast<CUdeviceptr>(buffer.getPositionInvMasses()),points,sizeof(points)),"Sweep fixture upload");
        }
        sweep.finish(buffer,shapes,gpu.ActiveParticleRadius());
        {
            PxScopedCudaLock lock(cuda);
            check(!cuda.getCudaContext()->memcpyDtoH(points,reinterpret_cast<CUdeviceptr>(buffer.getPositionInvMasses()),sizeof(points)),"Sweep fixture download");
        }
        check(points[0].x<-.06f&&points[1].x>.06f&&points[2].x==1&&points[3].x==2,"Independent finite panel sweep failed");
    }
    tr.rotationDegrees.y=-60;
    scene.setEditorTransform(*wall,tr);
    shapes.begin(scene.world);
    tr.rotationDegrees.y=60;
    scene.setEditorTransform(*wall,tr);
    shapes.finish(scene.world);
    for(auto& o:scene.objects())if(particles::isEmitter(*o)){
        auto& r=particles::runtime(*o);
        const std::vector<glm::vec3> probes={{0,10,1},{0,10,3}};
        r.gpu->Reset(&probes);
        auto& buffer=*r.gpu->buffer();auto& cuda=*r.world->GetCuda();
        particles::WallSweep sweep(cuda);
        sweep.begin(buffer);
        sweep.finish(buffer,shapes,r.gpu->ActiveParticleRadius());
        PxVec4 result[2];
        PxScopedCudaLock lock(cuda);
        check(!cuda.getCudaContext()->memcpyDtoH(result,reinterpret_cast<CUdeviceptr>(buffer.getPositionInvMasses()),sizeof(result)),"Rotation readback");
        check((result[0].getXYZ()-PxVec3(0,10,1)).magnitude()>.5f&&
            (result[1].getXYZ()-PxVec3(0,10,3)).magnitude()<1.e-5f,"Rotating wall missed contact or blocked free edge");
    }
    // A moving slanted panel compresses the gap above the ground. Both
    // constraints must hold, even if alternating normal projections stall.
    tr.position={12,.4f,0};tr.rotationDegrees={0,0,80};
    scene.setEditorTransform(*wall,tr);
    shapes.begin(scene.world);
    tr.position.y=.12f;
    scene.setEditorTransform(*wall,tr);
    shapes.finish(scene.world);
    const auto pose=wall->body->GetActor()->getGlobalPose();
    for(auto& o:scene.objects())if(particles::isEmitter(*o)){
        auto& r=particles::runtime(*o);
        const float radius=r.gpu->ActiveParticleRadius();
        const std::vector<glm::vec3> probe={{12,radius,0}};
        r.gpu->Reset(&probe);
        auto& buffer=*r.gpu->buffer();auto& cuda=*r.world->GetCuda();
        particles::WallSweep sweep(cuda);
        sweep.begin(buffer);
        sweep.finish(buffer,shapes,radius);
        PxVec4 result;
        PxScopedCudaLock lock(cuda);
        check(!cuda.getCudaContext()->memcpyDtoH(&result,reinterpret_cast<CUdeviceptr>(buffer.getPositionInvMasses()),sizeof(result)),"Wedge readback");
        check(result.y>=radius-1.e-5f&&pose.transformInv(result.getXYZ()).x<=-.06f-radius+1.e-5f,"Particle trapped between panel and floor");
    }
    std::cout<<"PASS closing wedge against ground"<<std::endl;
    std::cout<<"PASS independent two-sided panel, 120 degree sweep and free edge"<<std::endl;
}
static void generationHistory(const std::filesystem::path& path){
    particles::Generators generators;
    TankScene scene(true);
    generators.install(scene);
    std::ifstream file(path);
    SceneArchive::restore(scene,nlohmann::json::parse(file),path.parent_path());
    Object *water=nullptr,*sand=nullptr;
    for(auto& o:scene.objects())if(particles::isEmitter(*o))(particles::sand(*o)?sand:water)=o.get();
    check(water&&sand,"Missing generators");
    ImGui::CreateContext();
    auto& io=ImGui::GetIO();io.IniFilename=nullptr;io.DisplaySize={800,600};io.DeltaTime=1.f/60;
    unsigned char* pixels;int w,h;io.Fonts->GetTexDataAsRGBA32(&pixels,&w,&h);
    EditorHistory history;
    auto edit=[&](auto operation){
        ImGui::NewFrame();history.beginFrame(&scene);operation();history.endFrame();ImGui::Render();
    };
    auto generate=[&](Object& obj){edit([&]{scene.particleGeneratorAction(obj,"generate");});};
    auto count=[](Object& obj){return obj.specialRuntime&&particles::runtime(obj).gpu?particles::runtime(obj).gpu->Count():0u;};
    generate(*water);
    check(history.undo()&&!count(*water)&&scene.findObject(water->id())==water,"Undo first fill");
    check(history.redo()&&count(*water)==33852,"Redo first fill");
    generate(*sand);
    check(history.undo()&&!count(*sand)&&count(*water)==33852,"Independent sand undo");
    check(history.redo()&&count(*sand)==2592,"Redo sand");
    for(int i=0;i<12;++i){scene.world.Update(1.f/60);generators.afterStep(scene);}
    const auto sandRuntime=sand->specialRuntime.get();
    generate(*water);
    check(history.undo()&&!water->specialRuntime&&count(*sand)==2592&&sandRuntime==sand->specialRuntime.get(),"Undo replacement must delete only water");
    check(history.redo()&&count(*water)==33852&&history.undo()&&!count(*water),"Repeated replacement history");
    edit([&]{EditorHistory::touch(sand);sand->specialData["points"]=true;});
    check(!history.canRedo()&&history.undo()&&count(*sand)==2592,"Parameter undo lost particles");
    generate(*water);
    const auto original=water->specialRuntime.get();
    edit([&]{EditorHistory::touch(sand);sand->specialData["particleRadius"]=.05f;});
    generate(*sand);
    const auto nw=count(*water),ns=count(*sand);
    check(nw==33852&&ns&&ns!=2592&&original==water->specialRuntime.get(),"Solid resize changed fluid");
    check(history.undo()&&count(*water)==nw&&!count(*sand),"Undo changed fluid");
    check(history.undo()&&count(*water)==nw&&!count(*sand),"Radius undo revived solid");
    check(history.redo()&&history.redo()&&count(*water)==nw&&count(*sand)==ns,"Independent redo failed");
    generate(*sand);
    check(history.undo()&&!count(*sand)&&count(*water)==nw,"Sand replacement undo");
    check(history.redo()&&count(*sand)==ns&&count(*water)==nw,"Sand replacement redo");
    ImGui::DestroyContext();
    std::cout<<"PASS GPU generation undo deletes replacement, independent radius and redo"<<std::endl;
}
static void ratioCases(const std::filesystem::path& path){
    using namespace physx;
    using namespace particles;
    const float cases[][2]={{.01f,.1f},{.02f,.1f},{.05f,.1f},{.05f,.05f},{.1f,.05f},{.1f,.02f},{.1f,.01f}};
    Generators generators;
    std::ifstream config(path.parent_path().parent_path()/"physics.json");
    generators.settings(nlohmann::json::parse(config));
    TankScene scene(true);
    generators.install(scene);
    std::ifstream file(path);
    SceneArchive::restore(scene,nlohmann::json::parse(file),path.parent_path());
    Object* emitter[2]={};
    for(auto& o:scene.objects())if(isEmitter(*o))emitter[sand(*o)]=o.get();
    check(emitter[0]&&emitter[1],"Both generators required");
    for(auto& radii:cases){
        std::cout<<"ratio fluid="<<radii[0]<<" solid="<<radii[1]<<std::endl;
        LiquidGpu* g[2]={};
        unsigned counts[2]={};
        for(int k:{0,1}){
            auto& o=*emitter[k];
            o.specialData["particleRadius"]=radii[k];
            auto tr=o.transform();
            // Same glass, floor, gravity and solver. Keep the smallest
            // spacing below the global particle limit for all seven runs.
            tr.scale=k?glm::vec3(.81f,.41f,.81f):glm::vec3(1.21f,.61f,1.21f);
            tr.position={0,k?1.32f:.55f,0};
            scene.setEditorTransform(o,tr);
            counts[k]=scene.particleGeneratorAction(o,"generate").get<unsigned>();
            g[k]=runtime(o).gpu.get();
            check(g[k]->ActiveParticleRadius()==radii[k],"Radius linked");
        }
        check(g[0]->simulation()!=g[1]->simulation()&&scene.world.GetScene().getNbPBDParticleSystems()==2,"Expected independent actors");
        auto& world=*runtime(*emitter[0]).world;
        auto& cuda=*world.GetCuda();
        float worst=0,transfer[2]={},positionsMass[2]={};
        // Isolate tangential exchange from gravity, walls and native PBD.
        // Reverse the driver to detect a one-way or a mass-incorrect pass.
        for(int driver:{0,1}){
            WallSweep a(cuda),b(cuda);
            std::vector<PhaseCoupling::Batch> batches;
            PxVec4 inputs[2],outputs[2],positions[2];
            for(int k:{0,1}){
                std::vector<glm::vec3> one={{k?radii[0]+radii[1]:0.f,1,0}};
                g[k]->Reset(&one);
                auto* buf=g[k]->buffer();
                inputs[k]=PxVec4(0,0,float(k==driver),0);
                {
                    PxScopedCudaLock lock(cuda);
                    auto* ctx=cuda.getCudaContext();
                    check(!ctx->memcpyHtoD(reinterpret_cast<CUdeviceptr>(buf->getVelocities()),inputs+k,16),"Drive upload");
                    check(!ctx->memcpyDtoH(positions+k,reinterpret_cast<CUdeviceptr>(buf->getPositionInvMasses()),16),"Mass readback");
                }
                positionsMass[k]=positions[k].w;
                auto& snapshot=k?b:a;
                snapshot.begin(*buf);
                batches.push_back({buf,snapshot.start(*buf),radii[k],bool(k)});
            }
            world.couple(batches,1.f/60);
            PxScopedCudaLock lock(cuda);
            for(int k:{0,1})check(!cuda.getCudaContext()->memcpyDtoH(outputs+k,reinterpret_cast<CUdeviceptr>(g[k]->buffer()->getVelocities()),16),"Impulse readback");
            float loss=(1-outputs[driver].z)/positions[driver].w;
            float gain=outputs[1-driver].z/positions[1-driver].w;
            check(loss>0&&gain>0&&outputs[driver].z>0&&outputs[1-driver].z<1,"Missing reciprocal transfer");
            transfer[driver]=gain;
            worst=std::max(worst,std::abs(loss-gain)*positions[driver].w);
        }
        check(worst<2.e-6f,"Pair momentum imbalance");
        for(int k:{0,1})scene.particleGeneratorAction(*emitter[k],"generate");
        float peak=0;
        double exchanged=0,imbalance=0;
        int coupledFrames=0;
        std::vector<PxVec4> velocities;
        auto momentum=[&](int k){
            PxScopedCudaLock lock(cuda);
            velocities.resize(counts[k]);
            auto* buf=g[k]->buffer();
            check(buf->getNbActiveParticles()==counts[k],"Unexpected batch change");
            check(!cuda.getCudaContext()->memcpyDtoH(velocities.data(),reinterpret_cast<CUdeviceptr>(buf->getVelocities()),counts[k]*16ull),"Velocity readback");
            glm::dvec3 sum(0);
            for(auto v:velocities)sum+=glm::dvec3(v.x,v.y,v.z);
            return sum/double(positionsMass[k]);
        };
        for(int frame=0;frame<120;++frame){
            scene.world.Update(1.f/60,[&](float dt){generators.step(scene,dt);});
            // Measure only the actual cross-phase pass. Native PBD, gravity
            // and wall impulses would obscure the momentum balance.
            auto f0=momentum(0),s0=momentum(1);
            generators.couplePhases(scene);
            auto df=momentum(0)-f0,ds=momentum(1)-s0;
            double signal=glm::length(df)+glm::length(ds);
            if(signal>1.e-8)++coupledFrames;
            exchanged+=signal;
            imbalance+=glm::length(df+ds);
            generators.afterStep(scene);
            for(int k:{0,1}){
                auto info=scene.particleGeneratorAction(*emitter[k],"stats");
                check(info.at("count")==counts[k],"Particle loss");
                auto lo=info.at("low"),hi=info.at("high");
                check(lo[0]>=-3.002&&lo[1]>=.218&&lo[2]>=-2.002&&hi[0]<=3.002&&hi[1]<=3.662&&hi[2]<=2.002,"Closed panel leak");
                peak=std::max(peak,info.at("speed").get<float>());
                check(peak<50,"Unstable speed");
            }
        }
        std::cout<<"mixedFrames="<<coupledFrames<<" summedImpulse="<<exchanged*.5<<" mixedError="<<imbalance/std::max(exchanged,1.e-30)<<std::endl;
        check(coupledFrames>5&&exchanged>1.e-6&&imbalance<.001*exchanged,"Missing or unbalanced bulk coupling");
        std::cout<<"PASS ratio counts="<<counts[0]<<","<<counts[1]<<" FtoS="<<transfer[0]<<" StoF="<<transfer[1]
            <<" relativeError="<<worst<<" peakSpeed="<<peak<<std::endl;
    }
}

static void multiEmitter(const std::filesystem::path& path){
    using namespace physx;
    using namespace particles;
    Generators generators;
    std::ifstream settings(path.parent_path().parent_path()/"physics.json");
    generators.settings(nlohmann::json::parse(settings));
    TankScene scene(true);
    generators.install(scene);
    std::ifstream file(path);
    SceneArchive::restore(scene,nlohmann::json::parse(file),path.parent_path());
    Object* objects[4]={};
    for(auto& o:scene.objects())if(isEmitter(*o))objects[sand(*o)?2:0]=o.get();
    objects[1]=&scene.createParticleGenerator("particles.fluid",{0,1,0});
    objects[3]=&scene.createParticleGenerator("particles.solid",{0,2,0});
    check(objects[0]&&objects[2],"Missing source generators");
    const float radii[]={.116f,.035f,.02f,.075f};
    LiquidGpu* gpu[4]={};
    unsigned counts[4]={};
    auto generate=[&](int i,float radius){
        auto& o=*objects[i];
        o.specialData["particleRadius"]=radius;
        counts[i]=scene.particleGeneratorAction(o,"generate").get<unsigned>();
        gpu[i]=runtime(o).gpu.get();
        check(counts[i]&&gpu[i]->ActiveParticleRadius()==radius,"Independent radius ignored");
    };
    for(int i=0;i<4;++i){
        auto tr=objects[i]->transform();
        tr.scale={1.18f,.71f,1.18f};
        tr.position={i%2?.6f:-.6f,i<2?.65f:1.65f,0};
        scene.setEditorTransform(*objects[i],tr);
        generate(i,radii[i]);
    }
    auto systems=[&]{return scene.world.GetScene().getNbPBDParticleSystems();};
    auto& world=*runtime(*objects[0]).world;
    auto& cuda=*world.GetCuda();
    auto simulate=[&]{
        scene.world.Update(1.f/60,[&](float dt){generators.step(scene,dt);});
    };
    check(systems()==4,"Expected four grids");
    // Same-radius buffers cohabit a native actor. Split them again while
    // other generators are live, with no reset of the untouched buffers.
    for(int i:{1,3}){
        auto* peer=gpu[i-1]->buffer();
        auto* actor=gpu[i-1]->simulation();
        generate(i,radii[i-1]);
        check(systems()==3&&gpu[i]->simulation()==actor,"Grid join failed");
        simulate();generators.afterStep(scene);
        generate(i,radii[i]);
        check(systems()==4&&gpu[i]->simulation()!=actor&&gpu[i-1]->buffer()==peer&&
            gpu[i-1]->simulation()==actor&&gpu[i-1]->Count()==counts[i-1],"Peer changed while splitting");
        simulate();generators.afterStep(scene);
    }
    // Exercise every ordered pair in the presence of all four buffers.
    // Bystanders are placed outside the interaction range.
    double worst=0;
    for(int i=0;i<4;++i)for(int j=0;j<4;++j)if(i!=j){
        std::vector<PhaseCoupling::Batch> batches;
        std::vector<std::unique_ptr<WallSweep>> snapshots;
        PxVec4 p[4],v[4];
        for(int k=0;k<4;++k){
            float x=k==i?0.f:k==j?.9999f*(radii[i]+radii[j]):3.f+k;
            const std::vector<glm::vec3> point={{x,1,0}};
            gpu[k]->Reset(&point);
            auto* b=gpu[k]->buffer();
            {
                PxScopedCudaLock lock(cuda);
                PxVec4 drive(k==i?1.f:0.f,0,0,0);
                auto* ctx=cuda.getCudaContext();
                check(!ctx->memcpyHtoD(reinterpret_cast<CUdeviceptr>(b->getVelocities()),&drive,16),"Driver upload failed");
                check(!ctx->memcpyDtoH(p+k,reinterpret_cast<CUdeviceptr>(b->getPositionInvMasses()),16),"Mass readback failed");
            }
            auto& start=*snapshots.emplace_back(std::make_unique<WallSweep>(cuda));
            start.begin(*b);
            batches.push_back({b,start.start(*b),radii[k],k>=2});
        }
        world.couple(batches,1.f/60);
        PxScopedCudaLock lock(cuda);
        for(int k=0;k<4;++k){
            check(!cuda.getCudaContext()->memcpyDtoH(v+k,reinterpret_cast<CUdeviceptr>(gpu[k]->buffer()->getVelocities()),16),"Pair readback failed");
            if(k!=i&&k!=j)check(v[k].getXYZ().magnitudeSquared()==0,"Distant emitter received impulse");
        }
        double loss=(1.-v[i].x)/p[i].w,gain=double(v[j].x)/p[j].w;
        double error=std::abs(loss-gain)*p[i].w;
        worst=std::max(worst,error);
        std::cout<<"pair "<<i<<"->"<<j<<" loss="<<loss<<" gain="<<gain<<" error="<<error<<std::endl;
        check(loss>0&&gain>0&&error<2.e-6,"Invalid directed impulse");
    }
    for(int k=0;k<4;++k)generate(k,radii[k]);
    std::vector<PxVec4> data;
    auto momentum=[&](int k){
        auto* b=gpu[k]->buffer();
        check(b->getNbActiveParticles()==counts[k],"Active count mismatch");
        PxScopedCudaLock lock(cuda);
        data.resize(counts[k]);
        check(!cuda.getCudaContext()->memcpyDtoH(data.data(),reinterpret_cast<CUdeviceptr>(b->getVelocities()),data.size()*16),"Velocity readback failed");
        glm::dvec3 sum(0);
        for(auto v:data)sum+=glm::dvec3(v.x,v.y,v.z);
        double spacing=2.*radii[k];
        return sum*(double(gpu[k]->GetDensity())*spacing*spacing*spacing);
    };
    double total=0,residual=0,signal[4]={};
    float peak=0;
    for(int step=0;step<180;++step){
        simulate();
        glm::dvec3 before[4],net(0);
        for(int k=0;k<4;++k)before[k]=momentum(k);
        generators.couplePhases(scene);
        for(int k=0;k<4;++k){
            auto dp=momentum(k)-before[k];
            net+=dp;signal[k]+=glm::length(dp);total+=glm::length(dp);
        }
        residual+=glm::length(net);
        generators.afterStep(scene);
        for(int k=0;k<4;++k){
            auto stats=scene.particleGeneratorAction(*objects[k],"stats");
            check(stats.at("radius").get<float>()==radii[k]&&stats.at("count")==counts[k],"Radius or count changed");
            const auto lo=stats.at("low"),hi=stats.at("high");
            check(lo[0]>=-3.002&&lo[1]>=.218&&lo[2]>=-2.002&&hi[0]<=3.002&&hi[1]<=3.662&&hi[2]<=2.002,"Four-emitter panel leak");
            peak=std::max(peak,stats.at("speed").get<float>());
        }
    }
    for(int k=0;k<4;++k){
        std::cout<<"emitter="<<k<<" radius="<<radii[k]<<" count="<<counts[k]<<" impulse="<<signal[k]<<std::endl;
        check(signal[k]>1.e-6,"Uncoupled emitter");
    }
    check(peak<50&&residual<1.e-3*total,"Unstable four-emitter step");
    std::cout<<"PASS four emitters steps=180 peak="<<peak<<" netError="<<residual/total<<" pairError="<<worst<<std::endl;
    auto& manager=ParticleManager::get(scene.world);
    unsigned expected=4;
    for(int k:{1,3}){
        auto id=objects[k]->id();
        auto before=manager.count(),removed=gpu[k]->Count();
        scene.destroyObject(id);
        check(manager.count()==before&&systems()==expected,"Deletion removed live particles");
        simulate();generators.afterStep(scene);
        manager.clear(Source::Generator,id);
        --expected;
        check(systems()==expected&&manager.count()==before-removed,"Explicit population clear failed");
    }
    std::cout<<"PASS grid join, split and deletion"<<std::endl;
}


// Optional high-memory regression. Keep the archive untouched.
static void largeTank(const std::filesystem::path& path,bool million,bool deep=false,bool dry=false){
    using namespace particles;
    Generators generators;
    std::ifstream config(path.parent_path().parent_path()/"physics.json");
    generators.settings(nlohmann::json::parse(config));
    TankScene scene(true);
    generators.install(scene);
    std::ifstream file(path);
    SceneArchive::restore(scene,nlohmann::json::parse(file),path.parent_path());
    Object* emitter[2]={};
    for(auto& o:scene.objects())if(isEmitter(*o))emitter[sand(*o)]=o.get();
    check(emitter[0]&&emitter[1],"Both generators required");
    struct Monitor final:physx::PxErrorCallback{
        std::atomic<bool> failed{false};
        Monitor(){PxGetFoundation().registerErrorCallback(*this);}
        ~Monitor(){PxGetFoundation().deregisterErrorCallback(*this);}
        void reportError(physx::PxErrorCode::Enum code,const char*,const char*,int)override{
            if(code!=physx::PxErrorCode::eDEBUG_INFO&&code!=physx::PxErrorCode::eDEBUG_WARNING)
                failed.store(true);
        }
    } monitor;
    const unsigned counts[]={deep?33852u:(million?800000u:240000u),deep?394716u:(million?200000u:60000u)};
    for(int k=dry?1:0;k<2;++k){
        auto& o=*emitter[k];
        float r=deep?(k?.02f:.045f):(million?(k?.015f:.0125f):(k?.02f:.016f));
        glm::vec3 cells=million?(k?glm::vec3(100,20,100):glm::vec3(200,40,100))
                               :(k?glm::vec3(100,10,60):glm::vec3(150,16,100));
        o.specialData["particleRadius"]=r;
        auto tr=o.transform();
        tr.scale=(cells+glm::vec3(.1f))*(2*r);
        tr.position={0,(k?(million?1.31f:.82f):.24f)+cells.y*r,0};
        if(deep){
            tr.scale=k?glm::vec3(5.1f,1.51f,3.364f):glm::vec3(5.6f,1.28f,3.6f);
            tr.position=k?glm::vec3(.18220925f,2.55f,0):glm::vec3(0,1.03f,0);
        }
        scene.setEditorTransform(o,tr);
        auto n=scene.particleGeneratorAction(o,"generate").get<unsigned>();
        std::cout<<"large emitter="<<k<<" radius="<<r<<" particles="<<n<<std::endl;
        check(n==counts[k],"Unexpected stress population");
    }
    check(generators.substeps(scene)==1,"Unloaded particles must start at 60 Hz");
    unsigned maxSteps=1;
    float peak=0;
    for(int step=1;step<=240;++step){
        auto revision=scene.world.SimulationRevision();
        const unsigned subdivisions=generators.substeps(scene);
        maxSteps=std::max({maxSteps,subdivisions,runtime(*emitter[1]).world->grainSpan()});
        scene.world.Update(1.f/60,[&](float dt){generators.step(scene,dt);},{},
            subdivisions,[&]{generators.afterStep(scene);});
        check(scene.world.SimulationRevision()==revision+1,"Unexpected clock advance");
        generators.afterStep(scene);
        check(!monitor.failed.load(),"PhysX error in stress run");
        for(int k=dry?1:0;k<2;++k){
            auto stats=scene.particleGeneratorAction(*emitter[k],"stats");
            check(stats.at("count")==counts[k],"Stress particle loss");
            if(deep&&k&&step>=60)
                check(stats.at("mean_y").get<float>()>.36f,"Granular pile collapsed onto the floor");
            const auto lo=stats.at("low"),hi=stats.at("high");
            check(lo[0]>=-3.002&&lo[1]>=.218&&lo[2]>=-2.002&&hi[0]<=3.002&&hi[1]<=3.662&&hi[2]<=2.002,"Stress panel leak");
            auto speed=stats.at("speed").get<float>();
            check(std::isfinite(speed)&&speed<100,"Stress velocity unstable");
            peak=std::max(peak,speed);
        }
        if(step%20==0)std::cout<<"step="<<step<<" peak="<<peak<<std::endl;
    }
    check(maxSteps>1,"Loaded grain bed did not trigger protection");
    std::cout<<"PASS large tank n="<<(dry?0u:counts[0])+counts[1]<<std::endl;
}

static void wetTank(const std::filesystem::path& path,bool fine){
    using namespace particles;
    using namespace physx;
    Generators generators;
    std::ifstream settingsFile(path.parent_path().parent_path()/"physics.json");
    generators.settings(nlohmann::json::parse(settingsFile));
    TankScene scene(true);
    generators.install(scene);
    std::ifstream file(path);
    SceneArchive::restore(scene,nlohmann::json::parse(file),path.parent_path());
    auto& base=*scene.findObject(scene.tank().fixedBaseId);
    Object* source=nullptr;
    for(auto& o:scene.objects())if(isEmitter(*o)&&!sand(*o))source=o.get();
    auto wet=[&]{return Wetting::coefficient(base);};
    check(source&&base.meshRenderer&&std::abs(wet()-.9330127f)<1.e-4f,"Glass not detected");
    auto& mat=base.meshRenderer->material;
    mat.wettability=.125f;
    const auto encoded=SceneArchiveCodec{}.encode(mat);
    check(SceneArchiveCodec{}.decode<MaterialSettings>(encoded).wettability==.125f,"Wetting archive round trip");
    check(wet()==.125f,"Wettability override lost");
    mat.wettability=-1;
    auto t=source->transform();
    t.position={0,.58f,0};t.scale={.55f,.55f,.55f};
    if(fine){
        source->specialData["particleRadius"]=.02f;
        source->specialData["gravity"]=.1f;
        t.position={0,.47f,0};
        t.scale={.402f,.402f,.402f};
    }
    scene.setEditorTransform(*source,t);
    std::ofstream out(fine?"fine.csv":"wet.csv");
    out<<"material,wettability,tick,count,contact,rmsRadius,maxHeight,baseRadius,capAngle"<<std::endl;
    std::ofstream profile(fine?"fine-profile.csv":"wet-profile.csv");
    profile<<"material,x,y,z"<<std::endl;
    double glassRadius=0,dryRadius=0;
    for(auto id:{"material.glass.clear","material.metal.aluminum","material.marble.grid","material.wood","material.standard","same.dry","same.wet"}){
        std::string_view label=id;
        mat.id=label.starts_with("same.")?"material.standard":id;
        mat.wettability=label=="same.dry"?.2f:label=="same.wet"?.8f:-1.f;
        const unsigned count=scene.particleGeneratorAction(*source,"generate").get<unsigned>();
        auto& pop=runtime(*source);
        check(count==(fine?1000:216)&&pop.gpu->GetParameters().adhesion==.07f,"Drop inputs changed");
        std::vector<PxVec4> data(count);
        double contact=0,radius=0;
        for(int tick=0;tick<180;++tick){
            auto finish=[&]{generators.afterStep(scene);};
            scene.syncFixedJoints();
            scene.world.Update(1.f/60,[&](float dt){generators.step(scene,dt);},{},generators.substeps(scene),finish);
            scene.followFixedJoints();finish();
            auto* buf=pop.gpu->buffer();
            check(buf->getNbActiveParticles()==count,"Lost water");
            auto& cuda=*pop.world->GetCuda();PxScopedCudaLock lock(cuda);
            check(!cuda.getCudaContext()->memcpyDtoH(data.data(),reinterpret_cast<CUdeviceptr>(buf->getPositionInvMasses()),count*16ull),"Drop readback");
            std::vector<float> footprint;
            unsigned nearWall=0;
            double r2=0;float high=0;
            for(auto p:data){
                check(p.isFinite()&&p.y>.218f&&p.y<3.662f&&fabsf(p.x)<3.002f&&fabsf(p.z)<2.002f,"Invalid or escaped water");
                if(p.y<(fine?.28f:.355f)){
                    ++nearWall;footprint.push_back(std::sqrt(p.x*p.x+p.z*p.z));
                }
                high=std::max(p.y,high);r2+=p.x*p.x+p.z*p.z;
            }
            double rms=std::sqrt(r2/count);
            if(tick>=120){contact+=nearWall/60.;radius+=rms/60.;}
            // Spherical-cap proxy, not a microscopic measurement.
            std::sort(footprint.begin(),footprint.end());
            const float r=fine?.02f:.045f;
            float a=footprint.empty()?0:footprint[footprint.size()*95/100]+r;
            float angle=a>0?114.59156f*std::atan2(high+r-.22f,a):0;
            out<<id<<","<<wet()<<","<<tick<<","<<count<<","<<nearWall<<","<<rms<<","<<high<<","<<a<<","<<angle<<std::endl;
        }
        for(auto p:data)profile<<id<<","<<p.x<<","<<p.y<<","<<p.z<<"\n";
        if(label=="same.dry")dryRadius=radius;
        if(label=="same.wet")check(radius>dryRadius,"Single slider did not change spreading");
        if(std::string_view(id)=="material.glass.clear")glassRadius=radius;
        if(std::string_view(id)=="material.wood")check(glassRadius>radius,"Contact angle failed to change spreading");
        std::cout<<id<<" wettability="<<wet()<<" contact="<<contact<<" rms="<<radius<<std::endl;
    }
}
static void wetMixTank(const std::filesystem::path& path,bool delayed=false,bool fineWater=false,bool compound=false){
    using namespace particles;
    using namespace physx;
    Generators generators;
    std::ifstream config(path.parent_path().parent_path()/"physics.json");
    generators.settings(nlohmann::json::parse(config));
    TankScene scene(true);
    generators.install(scene);
    std::ifstream file(path);
    SceneArchive::restore(scene,nlohmann::json::parse(file),path.parent_path());
    Object* emitters[2]={};
    for(auto& o:scene.objects())if(isEmitter(*o))emitters[sand(*o)]=o.get();
    check(emitters[0]&&emitters[1],"Missing generator");
    struct Monitor final:PxErrorCallback{
        std::atomic<bool> failed{false};
        Monitor(){PxGetFoundation().registerErrorCallback(*this);}
        ~Monitor(){PxGetFoundation().deregisterErrorCallback(*this);}
        void reportError(PxErrorCode::Enum code,const char*,const char*,int)override{
            if(code!=PxErrorCode::eDEBUG_INFO&&code!=PxErrorCode::eDEBUG_WARNING)failed.store(true);
        }
    } monitor;
    auto& tank=scene.tank();

    auto& base=*scene.findObject(tank.fixedBaseId);
    auto center=[&]{return base.body->GetActor()->getGlobalPose()*PxTransform(PxVec3(0,1.82f,0));};
    if(compound){
        auto w=emitters[0]->transform();
        w.position.y=1.39825308f;w.scale={5.6f,2.11f,3.6f};
        scene.setEditorTransform(*emitters[0],w);
        emitters[0]->specialData["particleRadius"]=.025f;
        emitters[1]->specialData["particleRadius"]=.02f;
        constexpr unsigned expected[]={338688,134670};
        std::vector<PxVec4> data;
        unsigned waterPeak=0,grainPeak=0;
        for(int tick=0;tick<390;++tick){
            if(tick==0||tick==70){
                int k=tick==70;
                check(scene.particleGeneratorAction(*emitters[k],"generate").get<unsigned>()==expected[k],"Wrong block");
            }
            if(tick==170||tick==350)scene.setPhysicsStatic(tank,tick==350);
            if(tick==260){
                auto* root=const_cast<PxRigidActor*>(base.body->GetActor())->is<PxRigidDynamic>();
                check(root&&root->getNbShapes()==6,"Lost dynamic compound");
                root->setLinearVelocity(PxVec3(3,3,0));
                root->setAngularVelocity(PxVec3(.3f,1.f,.1f));
            }
            scene.syncFixedJoints();
            auto n=generators.substeps(scene);
            if(tick>=170&&tick<350)check(n>=5&&!runtime(*emitters[0]).world->split(),"Missed moving boundary");
            auto finish=[&]{generators.afterStep(scene);};
            scene.world.Update(1.f/60,[&](float dt){generators.step(scene,dt);},{},n,finish);
            scene.followFixedJoints();finish();
            check(!monitor.failed.load(),"PhysX reported a solver error");
            const auto pose=center();
            for(int k=0;k<=int(tick>=70);++k){
                auto& r=runtime(*emitters[k]);
                auto& peak=k?grainPeak:waterPeak;
                peak=std::max(peak,r.pressure.peak);
                check(peak<128,"Runaway compression");
                auto* b=r.gpu->buffer();
                check(b->getNbActiveParticles()==expected[k],"Lost particles");
                auto& cuda=*r.world->GetCuda();PxScopedCudaLock lock(cuda);
                data.resize(expected[k]);
                check(!cuda.getCudaContext()->memcpyDtoH(data.data(),reinterpret_cast<CUdeviceptr>(b->getPositionInvMasses()),data.size()*16),"Readback failed");
                double mean=0;
                for(auto v:data){
                    auto q=pose.transformInv(v.getXYZ());
                    check(q.isFinite()&&fabsf(q.x)<3.002f&&fabsf(q.y)<1.722f&&fabsf(q.z)<2.002f,"Escaped compound");
                    mean+=(q.y+1.72)/data.size();
                }
                if(tick>=225&&tick<260)check(mean>(k?.18:.53)&&mean<(k?.40:.80),"Unstable fill height");
            }
        }
        std::cout<<"PASS compound 473358 peaks="<<waterPeak<<","<<grainPeak<<std::endl;
        return;
    }
    if(fineWater){
        auto& source=*emitters[0];
        source.specialData["particleRadius"]=.021f;
        check(scene.particleGeneratorAction(source,"generate").get<unsigned>()==339150,"Wrong water block");
        auto& r=runtime(source);
        unsigned peak=0,first=120;
        for(unsigned tick=0;tick<120;++tick){
            scene.syncFixedJoints();
            const auto n=generators.substeps(scene);
            check(n==generators.substeps(scene)&&!r.world->split(),"Unstable fluid clock");
            if(n>1)first=std::min(first,tick);
            check(n==(tick<first?1u:2u),"Fluid rate oscillation");
            peak=std::max(peak,r.pressure.peak);
            check(peak<80,"Runaway fluid compression");
            auto finish=[&]{generators.afterStep(scene);};
            scene.world.Update(1.f/60,[&](float dt){generators.step(scene,dt);},{},n,finish);
            scene.followFixedJoints();finish();
            check(!monitor.failed.load()&&r.gpu->Count()==339150,"Fluid solver failure");
        }
        check(first>0&&first<14&&peak>=8,"Expected protection before impact");
        source.specialData["particleRadius"]=.045f;
        scene.particleGeneratorAction(source,"generate");
        check(generators.substeps(scene)==1,"Regenerated water retained high rate");
        std::cout<<"PASS pure water first="<<first<<" peak="<<peak<<std::endl;
        return;
    }
    const unsigned expected[]={delayed?33852u:50778u,delayed?100467u:127512u};
    const int release=delayed?90:60;
    if(delayed){
        emitters[1]->specialData["particleRadius"]=.022f;
    }else{
        auto& sandSource=*emitters[1];
        auto tr=sandSource.transform();
        tr.scale={5.2f,1.2f,3.7f};tr.position={.008094f,1.855067f,-.050917f};
        scene.setEditorTransform(sandSource,tr);
        sandSource.specialData["particleRadius"]=.028f;
        auto w=emitters[0]->transform();
        w.scale={5.6f,1.91f,3.59f};w.position={0,1.2456715f,0};
        scene.setEditorTransform(*emitters[0],w);
    }
    auto generate=[&](int k){
        auto n=scene.particleGeneratorAction(*emitters[k],"generate").get<unsigned>();
        check(n==expected[k],"Unexpected generator count");
    };
    generate(0);
    auto& water=*runtime(*emitters[0]).gpu;
    check(water.GetParameters().adhesion==.07f,"Wrong default adhesion");
    const unsigned fluidSteps=generators.substeps(scene);
    check(fluidSteps==1,"Water or a pending emitter reserved substeps");
    unsigned maxGrainSteps=1;
    std::ofstream out(delayed?"stepchange.csv":"mix.csv");
    out<<"tick,steps,center99,p99,high,edge2,sandMean,waterRms"<<std::endl;
    std::vector<PxVec4> data;
    for(int tick=0;tick<(delayed?360:240);++tick){
        if(tick==release)generate(1);
        scene.syncFixedJoints();
        unsigned n=generators.substeps(scene);
        check(n==fluidSteps,"Adding grains changed the active fluid timestep");
        auto& clock=*runtime(*emitters[0]).world;
        if(tick<=release)check(!clock.split(),"Unloaded grains triggered substeps");
        maxGrainSteps=std::max(maxGrainSteps,clock.grainSpan());
        auto finish=[&]{generators.afterStep(scene);};
        scene.world.Update(1.f/60,[&](float dt){generators.step(scene,dt);},{},n,finish);
        scene.followFixedJoints();finish();
        check(!monitor.failed.load(),"PhysX error in wetting test");
        const auto pose=center();
        double sandMean=0,waterSpeed2=0;
        float center99=0,top=0;
        unsigned high=0,edge2=0;
        for(int k=0;k<=int(tick>=release);k++){
            auto& r=runtime(*emitters[k]);
            auto* buf=r.gpu->buffer();
            auto count=buf->getNbActiveParticles();
            check(count==expected[k],"Lost particles");
            auto& cuda=*r.world->GetCuda();PxScopedCudaLock lock(cuda);
            data.resize(count);
            auto read=[&](auto ptr){check(!cuda.getCudaContext()->memcpyDtoH(data.data(),reinterpret_cast<CUdeviceptr>(ptr),count*16ull),"CUDA readback failed");};
            read(buf->getPositionInvMasses());
            std::vector<float> central;
            for(auto p:data){
                auto q=pose.transformInv(p.getXYZ());
                check(q.isFinite()&&fabsf(q.x)<3.002f&&fabsf(q.y)<1.722f&&fabsf(q.z)<2.002f,"Panel leak or invalid position");
                if(k)sandMean+=double(p.y)/count;
                if(!k){
                    bool wall=std::abs(q.x)>2.8f||std::abs(q.z)>1.8f;
                    if(p.y>3)++high;
                    if(p.y>2&&wall)++edge2;
                }
                if(!k&&fabsf(q.x)<2.5f&&fabsf(q.z)<1.5f)central.push_back(p.y);
            }
            if(!k){
                check(!central.empty(),"Empty central region");
                std::sort(data.begin(),data.end(),[](auto a,auto b){return a.y<b.y;});
                top=data[count*99/100].y;
                std::sort(central.begin(),central.end());
                center99=central[central.size()*99/100];
            }
            read(buf->getVelocities());
            for(auto v:data){
                check(v.getXYZ().isFinite(),"Invalid velocity");
                if(!k)waterSpeed2+=double(v.getXYZ().magnitudeSquared())/count;
            }
        }
        out<<tick<<","<<n<<","<<center99<<","<<top<<","<<high<<","<<edge2<<","<<sandMean<<","<<std::sqrt(waterSpeed2)<<std::endl;
        // The grains are still in free fall here. A velocity spike cannot be
        // caused by contact, and indicates a timestep-induced pressure release.
        if(delayed&&tick>=release&&tick<release+5)
            check(waterSpeed2<1.0&&center99<1.3f,"Water surged before grain contact");
        if(delayed&&tick>=240)check(sandMean>.38&&center99<1.25f,"Collapsed pile or elevated central surface");
        if(tick>=180)check(high<100&&edge2<500,"Persistent wall climbing");
    }
    check(maxGrainSteps>1,"Dense falling grains were not protected");
    std::cout<<"PASS fluid=1 grain peak="<<maxGrainSteps<<std::endl;
    if(delayed){
        // A count above the threshold is insufficient on its own. Give the
        // previously loaded population a sparse distribution, then shrink it.
        auto& r=runtime(*emitters[1]);
        std::vector<glm::vec3> points;
        for(int x=0;x<52;++x)for(int z=0;z<34;++z)for(int y=0;y<20;++y)
            points.emplace_back((x-25.5f)*.105f,1.34f+y*.105f,(z-16.5f)*.105f);
        r.gpu->Reset(&points);
        for(int i=0;i<30;++i){
            const unsigned n=generators.substeps(scene);
            check(n==generators.substeps(scene),"Render polling changed clock");
            auto finish=[&]{generators.afterStep(scene);};
            scene.world.Update(1.f/60,[&](float dt){generators.step(scene,dt);},{},n,finish);
            finish();
            if(i==24)check(!r.world->split(),"Sparse cloud did not release protection");
            check(!monitor.failed.load(),"PhysX error on density transition");
        }
        points.resize(1000);
        r.gpu->Reset(&points);
        check(generators.substeps(scene)==1&&!r.world->split(),"Small batch inherited high cadence");
        std::cout<<"PASS sparse 35360 and small 1000"<<std::endl;
    }
}
int main(int argc,char** argv)try{
    if(argc==3&&std::string_view(argv[2])=="--particles"){
        WindowConfig config;config.visible=false;Window window(config);
        generationHistory(argv[1]);
        const char* test=std::getenv("ENGINE_TANK_CASE");
        if(test&&std::string_view(test)=="compound"){wetMixTank(argv[1],false,false,true);return 0;}
        if(test&&std::string_view(test)=="finewater"){wetMixTank(argv[1],false,true);return 0;}
        if(test&&std::string_view(test)=="stepchange"){wetMixTank(argv[1],true);return 0;}
        if(test&&std::string_view(test)=="wetmix"){wetMixTank(argv[1]);return 0;}
        if(test&&std::string_view(test)=="wet"){wetTank(argv[1],false);wetTank(argv[1],true);return 0;}

        if(test&&std::string_view(test)=="deep"){
            largeTank(argv[1],false,true,true);
            largeTank(argv[1],false,true,false);
            return 0;
        }
        if(test&&std::string_view(test)=="large"){
            largeTank(argv[1],false);
            largeTank(argv[1],true);
            return 0;
        }
        if(!test||std::string_view(test)=="multi"){
            multiEmitter(argv[1]);
            if(test)return 0;
        }
        if(!test||std::string_view(test)=="ratios"){
            ratioCases(argv[1]);
            if(test)return 0;
        }
        if(!test||std::string_view(test)=="99"){
            independentPanel(argv[1]);
            openWhileRunning(argv[1]);
            if(test)return 0;
        }
        bool ok=true,ran=false;
        for(int opening:{1,2,0})for(int mode:{2,0,1,3}){
            if(test&&std::to_string(opening*10+mode)!=test)continue;
            ran=true;
            std::cout<<"start opening="<<opening<<" mode="<<mode<<std::endl;
            ok&=stress(argv[1],mode,opening);
        }
        check(ran,"Unknown ENGINE_TANK_CASE");
        check(ok,"Particles crossed an intact wall or failed to exit through an opening");
        std::cout<<"PASS dynamic tank particles"<<std::endl;
        return 0;
    }
    check(argc==2,"Missing archive");drop(argv[1],false);drop(argv[1],true);
    std::cout<<"PASS fixed tank"<<std::endl;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<std::endl;return 1;}
