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
    auto capture=[&](std::string name){
        std::vector<unsigned char> buffer(480*360*3);
        glReadPixels(0,0,480,360,GL_RGB,GL_UNSIGNED_BYTE,buffer.data());
        std::ofstream image(name+".ppm",std::ios::binary);
        image<<"P6\n480 360\n255\n";
        for(int y=359;y>=0;--y)image.write((char*)buffer.data()+y*1440,1440);
        double mass=0,x=0;
        for(int i=0;i<480*360;++i){
            int w=0;
            for(int c=0;c<3;++c)w+=std::abs(int(buffer[3*i+c])-int(buffer[c]));
            if(w>18){mass+=w;x+=w*(i%480);}
        }
        if(!mass)throw std::runtime_error("Empty Flow image");
        return x/mass;
    };
    for(int mode=0;mode<3;++mode){
        for(int j=0;j<2;++j){
            auto& o=*objects[j];auto pose=o.transform();
            bool jet=j==(mode==1?0:1);
            pose.position=jet?glm::vec3(-2.5f,2.2f,0):glm::vec3(0,.85f,0);
            pose.rotationDegrees={0,0,jet?-90.f:0.f};o.setTransform(pose);
            o.specialData[gas::key(j==1)]={{"upwardVelocity",jet?13.f:3.f},{"radius",.75f},{"cellSize",mode==2&&j==1?.14f:.1f}};
            gas::runtime(o).grid->Reset();
        }
        double sumX=0;
        for(int block=0;block<4;++block){
            glFinish();auto t=steady_clock::now();
            for(int i=0;i<60;++i){
                clear();g.update(scene,world,1.f/60);g.draw(scene,camera,480,360);check();
            }
            glFinish();
            std::cout<<"mode "<<mode<<" step "<<(block+1)*60<<" ms "<<duration<double,std::milli>(steady_clock::now()-t).count()/60<<std::endl;
            const auto stem=std::to_string(mode)+"-"+std::to_string(block);
            capture(stem);
            for(int j=0;j<2;++j){
                clear();auto& r=gas::runtime(*objects[j]);
                r.device->renderer->Draw(camera,480,360,r.grid.get());check();
                const auto& settings=r.grid->GetSettings();
                if(settings.cellSize!=(mode==2&&j==1?.14f:.1f)||settings.smokeDissipation!=(j?.55f:5.f)||
                   settings.fireBrightness!=gas::FlowSimulation::Defaults(j==1).fireBrightness)
                    throw std::runtime_error("Layer settings changed");
                double x=capture(stem+(j?"-smoke":"-fire"));
                if(block&&j==(mode==1?1:0))sumX+=x;
            }
        }
        std::cout<<"mean plume x "<<sumX/3<<std::endl;
        if(sumX/3<248)throw std::runtime_error("Missing cross-flow deflection");
    }
    scene.destroyObject(objects[0]->id());objects.erase(objects.begin());
    for(int i=0;i<10;i++){clear();g.update(scene,world,1.f/60);g.draw(scene,camera,480,360);check();}
    capture("survivor");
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
    try{exercise();std::cout<<"PASS gas interaction"<<std::endl;}
    catch(const std::exception& e){std::cerr<<e.what()<<std::endl;result=1;}
    glfwDestroyWindow(w);
    glfwTerminate();
    return result;
}
