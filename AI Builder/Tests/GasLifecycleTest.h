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
    auto& emitter=scene.createParticleGenerator(gas::typeId,{0,.32f,0});
    auto& g=scene.generators;
    const particles::Camera camera{glm::lookAt(glm::vec3(0,2,8),glm::vec3(0,2,0),glm::vec3(0,1,0)),
        glm::perspective(glm::radians(60.f),4.f/3,.1f,100.f)};
    // Reproduce the non-HDR material pass leaving a mipmapped sampler on both units.
    void(APIENTRY* generate)(GLsizei,GLuint*)=nullptr;
    void(APIENTRY* bind)(GLuint,GLuint)=nullptr;
    void(APIENTRY* remove)(GLsizei,const GLuint*)=nullptr;
    void(APIENTRY* query)(GLenum,GLuint,GLint*)=nullptr;
    particles::GL::LoadFunction(generate,"glGenSamplers");
    particles::GL::LoadFunction(bind,"glBindSampler");
    particles::GL::LoadFunction(remove,"glDeleteSamplers");
    particles::GL::LoadFunction(query,"glGetIntegeri_v");
    GLuint sampler=0;generate(1,&sampler);bind(0,sampler);bind(1,sampler);
    auto frame=[&](float dt){
        glClearColor(.2f,.3f,.4f,1.f);
        glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
        g.update(scene,scene.world.GetScene(),dt);
        g.draw(scene,camera,480,360);
        for(GLuint unit=0;unit<2;++unit){
            GLint actual=0;query(0x8919,unit,&actual);
            if(GLuint(actual)!=sampler)throw std::runtime_error("Material sampler lost after Flow");
        }
        for(auto& o:scene.objects())if(o->particleGenerator==gas::typeId){
            auto& r=gas::runtime(*o);
            if(!r.error.empty())throw std::runtime_error(r.error);
        }
    };
    using namespace std::chrono;
    const auto start=steady_clock::now();
    do{
        frame(0);
        if(steady_clock::now()-start>minutes(5))throw std::runtime_error("Flow startup timeout");
        std::this_thread::sleep_for(milliseconds(10));
    }while(!g.active());
    std::cout<<"Startup ms "<<duration_cast<milliseconds>(steady_clock::now()-start).count()<<std::endl;
    std::vector<unsigned char> pixels(480*360*4);
    for(int mode=0;mode<4;++mode){
        emitter.specialData["preset"]=mode%2?"smoke":"fire";
        emitter.specialData["voxels"]=mode>=2;
        for(int i=0;i<36;++i)frame(1.f/60.f);
        auto& grid=*gas::runtime(emitter).grid;
        auto last=grid.LastSubmittedFrame();
        frame(0);
        if(grid.LastSubmittedFrame()!=last||grid.IsSmoke()!=bool(mode%2))throw std::runtime_error("Pause or preset failed");
        glReadPixels(0,0,480,360,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
        int changed=0;
        for(size_t i=0;i<pixels.size();i+=4)
            if(abs(int(pixels[i])-51)>3||abs(int(pixels[i+1])-76)>3||abs(int(pixels[i+2])-102)>3)++changed;
        std::cout<<mode<<" changed="<<changed<<" frame="<<last<<std::endl;
        if(glGetError()||changed<50||changed>=480*360)throw std::runtime_error("No visible gas or GL error");
    }
    auto& other=scene.createParticleGenerator(gas::typeId,{2,1,0});
    for(int i=0;i<10;++i)frame(1.f/60.f);
    if(gas::runtime(other).device!=gas::runtime(emitter).device||gas::runtime(other).grid->IsSmoke())
        throw std::runtime_error("Device sharing or preset isolation failed");
    scene.destroyObject(emitter.id());
    frame(1.f/60.f);
    scene.destroyObject(other.id());
    remove(1,&sampler);
    if(g.active()||glGetError())throw std::runtime_error("Device cleanup failed");
}
}
int main(){
    if(!glfwInit())return 2;
    glfwWindowHint(GLFW_VISIBLE,0);
    auto* w=glfwCreateWindow(480,360,"Flow lifecycle",nullptr,nullptr);
    if(!w){glfwTerminate();return 3;}
    glfwMakeContextCurrent(w);
    int result=0;
    try{exercise();std::cout<<"PASS gas lifecycle"<<std::endl;}
    catch(const std::exception& e){std::cerr<<e.what()<<std::endl;result=1;}
    glfwDestroyWindow(w);
    glfwTerminate();
    return result;
}
