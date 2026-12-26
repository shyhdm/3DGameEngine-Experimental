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

    SurfaceContactRecovery recovery;
    world.setGravity(PxVec3(0,-9.81f,0));
    for(int rep=0;rep<3;rep++)for(float density:{.035f,.075f,.16f,.32f}){
        for(auto* obj:objects)gas::runtime(*obj).grid->Reset();
        auto draw=[&]{clear();g.update(scene,world,1.f/60);g.draw(scene,camera,480,360);check();};
        for(int i=0;i<90;i++)draw();
        std::vector<SurfaceBody*> surfaces;
        std::vector<Object*> targets;
        auto props=clothPresets[0].properties;props.density=density;
        for(auto* emitter:objects){
            const float x=emitter->transform().position.x;
            auto& o=scene.createObject("Silk");
            auto pose=glm::scale(glm::translate(glm::mat4(1),glm::vec3(x,1.5f,0)),glm::vec3(1.6f));
            o.surfaceBody=std::make_shared<SurfaceBody>(scene.world,pose,true,&clothPresets[0],&props);
            surfaces.push_back(o.surfaceBody.get());targets.push_back(&o);
        }
        glFinish();auto t=steady_clock::now();
        double physics=0;
        for(int i=1;i<=120;i++){
            auto now=steady_clock::now();
            for(auto* b:surfaces){b->prepare(nlohmann::json::object());while(!b->ready())std::this_thread::yield();}
            scene.world.Update(1.f/60,[&](float dt){
                g.applyRigidForces(scene,world,dt);
                for(auto* b:surfaces)b->submit();
            });
            SurfaceBody::finish(surfaces,recovery);
            physics+=duration<double,std::milli>(steady_clock::now()-now).count();
            draw();
            if(i%5==0){
                std::cout<<"sample "<<rep<<" "<<density<<" "<<i;
                for(auto* b:surfaces){
                    auto y=b->center().y;
                    if(!std::isfinite(y))throw std::runtime_error("invalid position");
                    if(i==120&&density==.075f&&y<1.6f)throw std::runtime_error("Missing silk response");
                    std::cout<<" "<<y;
                }
                std::cout<<"\n";
            }
        }
        glFinish();
        std::cout<<"cost "<<rep<<" "<<density<<" "<<physics/120<<" "<<duration<double,std::milli>(steady_clock::now()-t).count()/120<<std::endl;
        for(auto* o:targets)scene.destroyObject(o->id());
        g.update(scene,world,0);
    }
    // Cancel relative wind with a co-moving patch. Then hold the patch at
    // rest and check the vertex impulse ledger before PhysX or gravity.
    for(float speed:{2.f,0.f}){
        SurfaceBody cloth(scene.world,glm::mat4(1),true,&clothPresets[0]);
        auto& cuda=*world.getCudaContextManager();
        const auto n=cloth.flowCount();
        std::vector<PxVec4> wind(n,PxVec4(0,2,0,1)),v(n),x(n),reaction(n);
        auto& actor=cloth.flowActor();
        const auto bytes=n*sizeof(PxVec4);
        auto read=[&](auto& a,CUdeviceptr src){
            if(cuda.getCudaContext()->memcpyDtoH(a.data(),src,bytes).value)throw std::runtime_error("read");
        };
        const auto vel=reinterpret_cast<CUdeviceptr>(actor.getVelocityBufferD());
        {
            PxScopedCudaLock lock(cuda);
            read(x,reinterpret_cast<CUdeviceptr>(actor.getPositionInvMassBufferD()));
            for(unsigned j=0;j<n;j++)v[j]=PxVec4(0,speed,0,x[j].w);
            if(cuda.getCudaContext()->memcpyHtoD(vel,v.data(),bytes).value)throw std::runtime_error("write");
        }
        cloth.setWind(&wind);
        cloth.prepare(nlohmann::json::object());
        while(!cloth.ready())std::this_thread::yield();
        auto ptr=cloth.takeReaction();
        if(!ptr||cloth.takeReaction())throw std::runtime_error("reaction lifetime");
        {
            PxScopedCudaLock lock(cuda);read(v,vel);read(reaction,ptr);
        }
        float residual=0,total=0;
        for(unsigned j=0;j<n;j++){
            auto impulse=(v[j].getXYZ()-PxVec3(0,speed,0))/x[j].w;
            total+=impulse.y;
            residual+=(impulse+reaction[j].getXYZ()).magnitude();
        }
        std::cout<<"relative "<<2-speed<<" impulse "<<total<<" residual "<<residual<<std::endl;
        if(!std::isfinite(total+residual)||residual>1.e-5f||(speed?std::abs(total)>1.e-6f:total<=0))
            throw std::runtime_error("air-frame impulse mismatch");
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
    try{exercise();std::cout<<"PASS gas cloth air"<<std::endl;}
    catch(const std::exception& e){std::cerr<<e.what()<<std::endl;result=1;}
    glfwDestroyWindow(w);
    glfwTerminate();
    return result;
}
