#include "Editor/SceneArchive.h"
#include "Editor/ObjectDuplicator.h"
#include "Editor/SceneInteraction.h"
#include <fstream>
#include <iostream>
using namespace engine;
static void check(bool ok,const char* msg){if(!ok)throw std::runtime_error(msg);}
class TankScene final:public Scene {
public:
    explicit TankScene(bool gpu):world(gpu,0,PhysicsSolver::PGS){}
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
    std::vector<std::pair<Object*,physx::PxTransform>> rest;
    for(auto* o:scene.descendants(tank.id()))if(o!=base)rest.emplace_back(o,pose(base).getInverse()*pose(o));
    check(rest.size()==5,"Unexpected member count");
    base->body->SetVelocity({4,-2,1});
    float distance=0,angle=0,raw=0;
    for(int i=0;i<600;++i){
        scene.syncFixedJoints();scene.world.Update(1.f/60);
        for(auto& [o,initial]:rest)raw=std::max(raw,((pose(base).getInverse()*pose(o)).p-initial.p).magnitude());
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
int main(int argc,char** argv)try{
    check(argc==2,"Missing archive");drop(argv[1],false);drop(argv[1],true);
    std::cout<<"PASS fixed tank"<<std::endl;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<std::endl;return 1;}
