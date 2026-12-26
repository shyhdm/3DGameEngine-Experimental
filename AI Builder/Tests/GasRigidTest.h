#include "Editor/SceneArchive.h"
#include <fstream>
#include "Physics/Flow/GasGenerator.h"
#include <iostream>
#include <thread>
namespace {
using namespace engine;
struct GasScene final:Scene {
    PhysicsWorld world{false};
    gas::Generators generators;
    GasScene(){gas::install(*this);}
    ~GasScene(){objects_.clear();}
    void render(float,int,int)override{}
    PhysicsWorld* editorPhysicsWorld()noexcept override{return &world;}
};
void exercise(){
    GasScene scene;
    std::ifstream f("gas.json");
    SceneArchive::restore(scene,nlohmann::json::parse(f));
    std::vector<Object*> objects;
    for(auto& o:scene.objects())if(o->particleGenerator==gas::typeId)objects.push_back(o.get());
    if(objects.size()!=2||gas::smoke(*objects[0])||!gas::smoke(*objects[1]))throw std::runtime_error("Expected GasTest pair");
    auto& g=scene.generators;
    auto& world=scene.world.GetScene();
    const particles::Camera camera{glm::lookAt(glm::vec3(0,4,11),glm::vec3(0,4,0),glm::vec3(0,1,0)),
        glm::perspective(glm::radians(60.f),4.f/3,.1f,100.f)};
    const auto clear=[](){glClearColor(.12f,.16f,.21f,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);};
    auto check=[&]{
        for(auto* obj:objects)if(!gas::runtime(*obj).error.empty())throw std::runtime_error(gas::runtime(*obj).error);
        if(glGetError())throw std::runtime_error("GL error");
    };
    using namespace std::chrono;
    const auto start=steady_clock::now();
    do{
        g.update(scene,world,0);check();
        if(steady_clock::now()-start>minutes(3))throw std::runtime_error("Flow startup timeout");
        std::this_thread::sleep_for(milliseconds(5));
    }while(!gas::runtime(*objects[1]).grid);
    if(gas::runtime(*objects[0]).device->domain!=gas::runtime(*objects[1]).device->domain)
        throw std::runtime_error("Separate grids");

    using namespace physx;
    for(int j=0;j<2;j++){
        auto& o=*objects[j];auto pose=o.transform();
        pose.position={j?3.f:-3.f,.6f,0};pose.rotationDegrees={0,0,0};o.setTransform(pose);
        o.specialData[gas::key(j==1)]={{"upwardVelocity",12.f},{"radius",.85f},{"cellSize",.1f}};
    }
    for(int mode=0;mode<5;mode++){
        if(mode==4){
            scene.destroyObject(objects[0]->id());
            objects.erase(objects.begin());
        }
        for(auto* o:objects)gas::runtime(*o).grid->Reset();
        std::vector<Object::Id> ids;
        std::vector<PxRigidDynamic*> targets;
        if(mode!=0)for(int j=0;j<3;j++){
            auto& cube=scene.createObject("Probe");
            RigidBodyDesc d;d.position={j==2?9.f:(j?3.f:-3.f)+.25f,2.f,0.f};d.size={1.3f,.38f,1.3f};
            cube.body=std::make_unique<RigidBody>(scene.world,d);
            cube.body->SetMass(mode==2?15.f:1.f);
            auto* a=const_cast<PxRigidActor*>(cube.body->GetActor())->is<PxRigidDynamic>();
            a->setActorFlag(PxActorFlag::eDISABLE_GRAVITY,mode!=4);
            if(mode==3){a->setRigidBodyFlag(PxRigidBodyFlag::eENABLE_CCD,false);a->setRigidBodyFlag(PxRigidBodyFlag::eKINEMATIC,true);}
            else if(mode!=4)a->putToSleep();
            targets.push_back(a);ids.push_back(cube.id());
        }
        for(int block=0;block<4;++block){
            glFinish();auto t=steady_clock::now();
            for(int i=0;i<45;++i){
                clear();
                scene.world.Update(1.f/60,[&](float dt){g.applyRigidForces(scene,world,dt);});
                g.update(scene,world,1.f/60);g.draw(scene,camera,480,360);check();
            }
            glFinish();
            std::cout<<"mode "<<mode<<" step "<<(block+1)*45<<" ms "<<duration<double,std::milli>(steady_clock::now()-t).count()/45;
            for(auto* a:targets){
                const auto h=a->getGlobalPose().p.y-2.f;
                const auto w=a->getAngularVelocity().magnitude();
                std::cout<<" dy "<<h<<" spin "<<w;
                if(!std::isfinite(h+w)||((mode==3||(mode!=4&&a==targets.back()))&&std::abs(h)>.0001f))
                    throw std::runtime_error("Invalid force target");
                if(mode==4&&block==0&&a==targets[1]&&h<.05f)throw std::runtime_error("Single plume under gravity");
                if(block==3&&mode==1&&a!=targets.back()&&h<.08f)throw std::runtime_error("No upward push");
            }
            std::cout<<std::endl;
            std::vector<unsigned char> buffer(480*360*3);
            glReadPixels(0,0,480,360,GL_RGB,GL_UNSIGNED_BYTE,buffer.data());
            std::ofstream image(std::to_string(mode)+"-"+std::to_string(block)+".ppm",std::ios::binary);
            image<<"P6\n480 360\n255\n";
            for(int y=359;y>=0;--y)image.write((char*)buffer.data()+y*1440,1440);
        }
        for(auto id:ids)scene.destroyObject(id);
        g.update(scene,world,0);
    }
    scene.destroyObject(objects[0]->id());
    if(g.active())throw std::runtime_error("Flow lifetime");
}
}
int main(){
    if(!glfwInit())return 2;
    glfwWindowHint(GLFW_VISIBLE,0);
    auto* w=glfwCreateWindow(480,360,"Flow lifecycle",nullptr,nullptr);
    if(!w){glfwTerminate();return 3;}
    glfwMakeContextCurrent(w);
    int result=0;
    try{exercise();std::cout<<"PASS gas rigid"<<std::endl;}
    catch(const std::exception& e){std::cerr<<e.what()<<std::endl;result=1;}
    glfwDestroyWindow(w);
    glfwTerminate();
    return result;
}
