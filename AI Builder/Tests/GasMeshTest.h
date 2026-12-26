#include "Physics/SoftBody/SurfaceContactRecovery.h"
#include "Editor/SceneArchive.h"
#include <fstream>
#include "Physics/Flow/GasGenerator.h"
#include <iostream>
#include <thread>
namespace {
using namespace engine;
struct GasScene final:Scene {
    PhysicsWorld world{true};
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
    world.setGravity(PxVec3(0));
    SurfaceContactRecovery recovery;
    double reference=0;
    for(int mode=0;mode<10;mode++){
        if(mode==7)world.setGravity(PxVec3(0,-9.81f,0));
        for(auto* o:objects)gas::runtime(*o).grid->Reset();
        std::vector<Object*> targets;
        std::vector<SurfaceBody*> surfaces;
        for(int j=0;j<2&&mode;j++){
            auto& o=scene.createObject("Mesh");
            const glm::vec3 p(j?3.f:-3.f,2.f,0.f);
            const int kind=1+(mode-1)%3;
            if(kind==1)o.softBody=std::make_shared<SoftBody>(scene.world,ModelType::Box,p,glm::vec3(0),1.35f,1.f);
            else{
                auto pose=glm::scale(glm::rotate(glm::translate(glm::mat4(1),p),.22f,glm::vec3(0,0,1)),glm::vec3(1.6f));
                o.surfaceBody=std::make_shared<SurfaceBody>(scene.world,pose,kind==3,kind==3?&clothPresets[1]:nullptr);
                surfaces.push_back(o.surfaceBody.get());
            }
            if(mode>3&&mode<=6){
                if(o.softBody)o.softBody->SetStatic(true);
                else o.surfaceBody->setFixed(true);
            }
            targets.push_back(&o);
        }
        for(int block=0;block<4;block++){
            glFinish();auto t=steady_clock::now();
            double apply=0,phys=0,flow=0;
            for(int i=0;i<45;++i){
                auto startStep=steady_clock::now();
                clear();
                for(auto* b:surfaces){
                    b->prepare(nlohmann::json::object());
                    while(!b->ready())std::this_thread::yield();
                }
                scene.world.Update(1.f/60,[&](float dt){
                    auto now=steady_clock::now();g.applyRigidForces(scene,world,dt);apply+=duration<double,std::milli>(steady_clock::now()-now).count();
                    for(auto* b:surfaces)b->submit();
                });
                if(!surfaces.empty())SurfaceBody::finish(surfaces,recovery);
                for(auto* o:targets)if(o->softBody)o->softBody->PrepareFrame();
                auto endStep=steady_clock::now();
                phys+=duration<double,std::milli>(endStep-startStep).count();
                g.update(scene,world,1.f/60);
                flow+=duration<double,std::milli>(steady_clock::now()-endStep).count();
                g.draw(scene,camera,480,360);check();
            }
            glFinish();
            std::cout<<"mode "<<mode<<" step "<<(block+1)*45<<" ms "<<duration<double,std::milli>(steady_clock::now()-t).count()/45;
            for(auto* o:targets){
                auto [lo,hi]=o->softBody?o->softBody->GetBounds():o->surfaceBody->placementBounds();
                float dy=(hi.y+lo.y)*.5f-2;
                std::cout<<" dy "<<dy<<" span "<<hi.y-lo.y;
                if(mode>=4&&mode<=6&&std::abs(dy)>.02f)throw std::runtime_error("Pinned mesh moved");
#ifndef GAS_MESH_BASELINE
                if(block==0&&mode<4&&dy<.05f)throw std::runtime_error("Missing plume impulse");
#endif
                if(!std::isfinite(dy+glm::length(hi-lo)))throw std::runtime_error("Invalid bounds");
            }
            std::cout<<" apply "<<apply/45<<" phys "<<phys/45<<" flow "<<flow/45<<std::endl;
            std::vector<unsigned char> buffer(480*360*3);
            glReadPixels(0,0,480,360,GL_RGB,GL_UNSIGNED_BYTE,buffer.data());
            // Compare the smoke above the fixed mesh with the empty jet.
            if(block==3){
                double mass=0;
                for(int y=215;y<360;y++)for(int x=240;x<480;x++)mass+=std::max(0,int(buffer[3*(480*y+x)])-32);
                std::cout<<"upper smoke "<<mass<<std::endl;
                if(mode==0)reference=mass;
#ifndef GAS_MESH_BASELINE
                if(mode>=4&&mode<=6&&(!(reference>0)||mass>.85*reference))throw std::runtime_error("Missing mesh obstruction");
#endif
            }
            std::ofstream image(std::to_string(mode)+"-"+std::to_string(block)+".ppm",std::ios::binary);
            image<<"P6\n480 360\n255\n";
            for(int y=359;y>=0;--y)image.write((char*)buffer.data()+y*1440,1440);
        }
        for(auto* o:targets)scene.destroyObject(o->id());
        g.update(scene,world,0);
    }

    for(auto* o:objects)scene.destroyObject(o->id());
    if(g.active())throw std::runtime_error("Flow lifetime");
}
}
int main(){
    if(!glfwInit())return 2;
    glfwWindowHint(GLFW_VISIBLE,0);
    auto* w=glfwCreateWindow(480,360,"Flow lifecycle",nullptr,nullptr);
    if(!w){glfwTerminate();return 3;}
    glfwMakeContextCurrent(w);engine::gl::initialize();
    int result=0;
    try{exercise();std::cout<<"PASS gas mesh"<<std::endl;}
    catch(const std::exception& e){std::cerr<<e.what()<<std::endl;result=1;}
    glfwDestroyWindow(w);
    glfwTerminate();
    return result;
}
