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
    void reverseOrder(){std::reverse(objects_.begin(),objects_.end());}
    void render(float,int,int)override{}
    PhysicsWorld* editorPhysicsWorld()noexcept override{return &world;}
};
// The SDK reports completed Vulkan submissions asynchronously. Keep only
// aggregate stage times in memory, and exclude the edges of each block.
struct Timing {
    struct Sample {int mode,block,step;NvFlowUint64 capture;double native,exchange,volume,copy;};
    std::vector<Sample> rows;
    int mode=0,block=0,step=0;
    static void NV_FLOW_ABI record(void* user,NvFlowUint64 id,NvFlowUint n,NvFlowProfilerEntry* entries){
        auto& self=*static_cast<Timing*>(user);
        if(self.step<12||self.step>=60)return;
        Sample s{self.mode,self.block,self.step,id};
        for(NvFlowUint i=0;i<n;i++){
            std::string_view label=entries[i].label?entries[i].label:"";
            double ms=entries[i].gpuDeltaTime*1000.;
            if(label.starts_with("Flow inter-layer"))s.exchange+=ms;
            else if(label=="Flow unified volume and voxels")s.volume+=ms;
            else if(label.find("Copy")!=label.npos||label.find("copy")!=label.npos)s.copy+=ms;
            else s.native+=ms;
        }
        self.rows.push_back(s);
    }
    void write(){
        std::ofstream out("flow-gpu.csv");
        out<<"mode,block,step,capture,other_ms,exchange_ms,volume_ms,copy_ms\n";
        for(auto& s:rows)out<<s.mode<<","<<s.block<<","<<s.step<<","<<s.capture<<","<<s.native<<","<<s.exchange<<","<<s.volume<<","<<s.copy<<"\n";
    }
};
void exercise(){
    Timing timer;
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
    std::vector<unsigned char> reference;
    auto capture=[&](std::string name){
        std::vector<unsigned char> buffer(480*360*3);
        glReadPixels(0,0,480,360,GL_RGB,GL_UNSIGNED_BYTE,buffer.data());
        if(name.ends_with("-reverse")){
            size_t changes=0;int peak=0;
            for(size_t i=0;i<buffer.size();++i){
                int diff=std::abs(int(buffer[i])-int(reference[i]));
                peak=std::max(peak,diff);changes+=diff!=0;
            }
            std::cout<<"order changed channels "<<changes<<" peak "<<peak<<std::endl;
            if(changes>480*360*3/100||peak>3)throw std::runtime_error("Order-dependent volume");
        }else reference=buffer;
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
    auto& flow=gas::runtime(*objects[0]).device->context;
    const bool profile=bool(std::ifstream("profile.flag"));
    if(profile){
        if(!flow.Loader().deviceInterface.enableProfiler||!flow.Loader().deviceInterface.disableProfiler)
            throw std::runtime_error("Flow timestamps unavailable");
        flow.Loader().deviceInterface.enableProfiler(flow.Context(),&timer,Timing::record);
    }
    for(int mode=0;mode<(profile?6:4);++mode){
        timer.mode=mode;
        for(int j=0;j<2;++j){
            auto& o=*objects[j];auto pose=o.transform();
            bool jet=j==(mode==1?1:0);
            if(mode==4||mode==5){
                pose.position=mode==5?glm::vec3(j?5.f:-5.f,.32f,0):
                    (j?glm::vec3(5.f,2.9076564f,0):glm::vec3(-1.7866886f,.32f,.6461334f));
                pose.rotationDegrees={0,0,mode==4&&j?90.f:0.f};
                o.setTransform(pose);
                o.specialData[gas::key(j==1)]=nlohmann::json::object();
                if(mode==4){
                    if(j)o.specialData[gas::key(true)]={{"fireBrightness",.8f},{"renderDensity",10.f},{"shadowStrength",1.f},{"upwardVelocity",12.95f}};
                    else o.specialData[gas::key(false)]={{"radius",.8f},{"upwardVelocity",2.f}};
                }
                gas::runtime(o).grid->Reset();continue;
            }
            if(mode==0){
                pose.position={j?5.f:-1.60145855f,.32f,0};
                pose.rotationDegrees={0,0,j?0.f:-90.f};
                o.setTransform(pose);
                o.specialData[gas::key(j==1)]={{"upwardVelocity",j?4.25f:21.45f}};
                gas::runtime(o).grid->Reset();continue;
            }
            pose.position=jet?glm::vec3(-2.5f,2.2f,0):glm::vec3(0,.85f,0);
            pose.rotationDegrees={0,0,jet?-90.f:0.f};o.setTransform(pose);
            o.specialData[gas::key(j==1)]={{"upwardVelocity",jet?13.f:3.f},{"radius",.75f},{"cellSize",mode==3&&j==1?.14f:.1f}};
            gas::runtime(o).grid->Reset();
        }
        double sumX=0;
        for(int block=0;block<4;++block){
            timer.block=block;
            double update=0,draw=0;
            glFinish();auto t=steady_clock::now();
            for(int i=0;i<60;++i){
                timer.step=i;
                clear();auto u=steady_clock::now();
                g.update(scene,world,1.f/60);auto v=steady_clock::now();
                g.draw(scene,camera,480,360);check();
                update+=duration<double,std::milli>(v-u).count();
                draw+=duration<double,std::milli>(steady_clock::now()-v).count();
            }
            timer.step=60;
            auto flush=steady_clock::now();glFinish();
            auto end=steady_clock::now();
            std::cout<<"cpu update "<<update/60<<" draw "<<draw/60<<" drain "<<duration<double,std::milli>(end-flush).count()/60<<std::endl;
            std::cout<<"mode "<<mode<<" step "<<(block+1)*60<<" ms "<<duration<double,std::milli>(end-t).count()/60<<std::endl;
            const auto stem=std::to_string(mode)+"-"+std::to_string(block);
            capture(stem);
            scene.reverseOrder();clear();g.draw(scene,camera,480,360);check();
            capture(stem+"-reverse");scene.reverseOrder();
            for(int j=0;j<2;++j){
                clear();auto& r=gas::runtime(*objects[j]);
                r.device->renderer->Draw(camera,480,360,r.grid.get());check();
                const auto& settings=r.grid->GetSettings();
                if(settings.cellSize!=(mode==3&&j==1?.14f:.1f)||settings.smokeDissipation!=(j?.55f:5.f)||
                   settings.fireBrightness!=gas::FlowSimulation::Defaults(j==1).fireBrightness)
                    throw std::runtime_error("Layer settings changed");
                double x=capture(stem+(j?"-smoke":"-fire"));
                if(block&&j==(mode==1||mode==4?0:1))sumX+=x;
            }
        }
        std::cout<<"mean plume x "<<sumX/3<<std::endl;
        if((mode&&mode<4&&sumX/3<248)||(!mode&&sumX/3<384))throw std::runtime_error("Missing cross-flow deflection");
    }
    if(profile){flow.Loader().deviceInterface.disableProfiler(flow.Context());timer.write();if(timer.rows.empty())throw std::runtime_error("Empty GPU capture");}
    // Exercise transitions between inline and dynamic material storage.
    auto& third=scene.createParticleGenerator(gas::typeId,{.6f,1.f,0.f});
    objects.push_back(&third);
    for(int i=0;i<40;++i){clear();g.update(scene,world,1.f/60);g.draw(scene,camera,480,360);check();}
    capture("three");
    scene.reverseOrder();clear();g.draw(scene,camera,480,360);check();
    capture("three-reverse");scene.reverseOrder();
    third.specialData["voxels"]=true;
    clear();g.update(scene,world,1.f/60);g.draw(scene,camera,480,360);check();capture("mixed");
    objects.pop_back();scene.destroyObject(third.id());
    clear();g.update(scene,world,1.f/60);g.draw(scene,camera,480,360);check();capture("two");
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
    try{exercise();std::cout<<"PASS unified gas volume"<<std::endl;}
    catch(const std::exception& e){std::cerr<<e.what()<<std::endl;result=1;}
    glfwDestroyWindow(w);
    glfwTerminate();
    return result;
}
