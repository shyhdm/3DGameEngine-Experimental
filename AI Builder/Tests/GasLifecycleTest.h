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
    // Turn a running plume at preset speed, without clearing the grid.
    for(auto preset:{"fire","smoke"}){
        auto pose=emitter.transform();
        pose.position={0,2,0};pose.rotationDegrees={0,0,0};
        emitter.setTransform(pose);
        emitter.specialData["preset"]=preset;
        emitter.specialData["voxels"]=false;

        for(int i=0;i<90;++i)frame(1.f/60.f);
        for(int sign:{1,-1}){
            pose.rotationDegrees={0,0,-90.f*sign};
            emitter.setTransform(pose);
            double avg=0;
            for(int i=1;i<=120;++i){
                frame(1.f/60.f);
                if(i<61)continue;
                glReadPixels(0,0,480,360,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
                double moment=0,weight=0;
                for(int y=135;y<325;y++)for(int x=0;x<480;x++){
                    auto k=4*(480*y+x);
                    int delta=std::abs(int(pixels[k])-51)+std::abs(int(pixels[k+1])-76)+std::abs(int(pixels[k+2])-102);
                    if(delta>12){moment+=(x-239.5)*delta;weight+=delta;}
                }
                avg+=moment/std::max(1.,weight);
            }
            std::cout<<preset<<" sign "<<sign<<" mean "<<avg/60<<std::endl;
            if(!std::isfinite(avg)||avg*sign/60<8.)throw std::runtime_error("Weak steering at default speed");
        }
    }
    // The same control must reach Flow for every orientation, even at rest.
    for(auto preset:{"fire","smoke"}){
        emitter.specialData["preset"]=preset;
        for(float angle:{0.f,-90.f,180.f}){
            auto pose=emitter.transform();pose.rotationDegrees.z=angle;
            emitter.setTransform(pose);
            for(float speed:{0.f,10.f,30.f}){
                emitter.specialData[preset]["upwardVelocity"]=speed;
                emitter.specialData[preset]["coupleRateVelocity"]=15.f;
                frame(1.f/60.f);
                const auto& s=gas::runtime(emitter).grid->GetSettings();
                if(s.coupleRateVelocity!=15.f||s.upwardVelocity!=speed)
                    throw std::runtime_error("Velocity controls changed with orientation");
            }
        }
        emitter.specialData[preset].erase("coupleRateVelocity");
    }
    // Also cover high-speed startup.
    for(auto preset:{"fire","smoke"}){
        for(int sign:{-1,1}){
            auto pose=emitter.transform();
            pose.position={0,2,0};pose.rotationDegrees={0,0,-90.f*sign};
            emitter.setTransform(pose);
            emitter.specialData["preset"]=preset;
            emitter.specialData["voxels"]=false;
            emitter.specialData[preset]["upwardVelocity"]=18.f;
            emitter.specialData[preset]["radius"]=.8f;
            gas::runtime(emitter).grid->Reset();
            for(int i=0;i<30;++i)frame(1.f/60.f);
            const auto axis=gas::runtime(emitter).grid->GetSettings().emissionDirection;
            if(std::abs(axis.x-sign)>1e-5f)throw std::runtime_error("Wrong Flow velocity axis");
            glReadPixels(0,0,480,360,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
            double moment=0,weight=0;
            for(size_t i=0;i<pixels.size();i+=4){
                int delta=std::abs(int(pixels[i])-51)+std::abs(int(pixels[i+1])-76)+std::abs(int(pixels[i+2])-102);
                if(delta>12){moment+=(double(i/4%480)-239.5)*delta;weight+=delta;}
            }
            std::cout<<preset<<" sign="<<sign<<" horizontal centroid offset="<<moment/std::max(weight,1.)<<std::endl;
            if(weight==0||sign*moment<weight*2.)throw std::runtime_error("Plume did not follow rotation");
        }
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
