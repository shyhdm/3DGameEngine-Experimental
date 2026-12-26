#include "Core/Window.h"
#include "Editor/SceneArchive.h"
#include "Physics/Particle/ParticleGenerators.h"
#include "Editor/ObjectDuplicator.h"
#include "Editor/SceneInteraction.h"
#include <atomic>
#include "Scripting/SceneBindings.h"
#include "Imgui/PhysicsConfig.h"
#include <fstream>
#include <iostream>
namespace engine::particles {
// Inspect the GL allocation itself rather than estimating driver residency.
struct ParticleTrace {
    static int bytes(LiquidGpu& g){
        using Query=void(APIENTRY*)(unsigned,unsigned,int*);
        int n=0; GL::BindBuffer(GL::ArrayBuffer,g.vbo_);
        reinterpret_cast<Query>(glfwGetProcAddress("glGetBufferParameteriv"))(GL::ArrayBuffer,0x8764,&n);
        GL::BindBuffer(GL::ArrayBuffer,0);return n;
    }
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
};

#include <dxgi1_4.h>
#pragma comment(lib,"dxgi.lib")
static double memory(){
    glFinish();
    IDXGIFactory1* factory=nullptr;
    if(FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))return -1;
    double result=0;
    for(unsigned i=0;;i++){
        IDXGIAdapter1* a=nullptr;
        if(FAILED(factory->EnumAdapters1(i,&a)))break;
        IDXGIAdapter3* b=nullptr;
        if(SUCCEEDED(a->QueryInterface(IID_PPV_ARGS(&b)))){
            DXGI_QUERY_VIDEO_MEMORY_INFO info{};
            if(SUCCEEDED(b->QueryVideoMemoryInfo(0,DXGI_MEMORY_SEGMENT_GROUP_LOCAL,&info)))result+=double(info.CurrentUsage)/1048576;
            b->Release();
        }
        a->Release();
    }
    factory->Release();return result;
}
int main(int argc,char** argv)try{
    check(argc>=2,"Missing WaterSandTest archive");
    WindowConfig config;config.visible=false;Window window(config);
    TankScene scene(true);
    particles::Generators manager;
    std::filesystem::path path(argv[1]);
    manager.settings(nlohmann::json::parse(std::ifstream(path.parent_path().parent_path()/"physics.json")));
    manager.install(scene);
    SceneArchive::restore(scene,nlohmann::json::parse(std::ifstream(path)),path.parent_path());
    Object* a[2]={};
    for(auto& o:scene.objects())if(particles::isEmitter(*o))a[particles::sand(*o)]=o.get();
    check(a[0]&&a[1],"emitters");
    const particles::Camera camera{glm::lookAt(glm::vec3(5,5,8),glm::vec3(0,1,0),glm::vec3(0,1,0)),
        glm::perspective(glm::radians(48.f),1.f,.1f,100.f),0,{5,5,8}};
    auto tick=[&]{
        scene.syncFixedJoints();
        scene.world.Update(1.f/60,[&](float dt){manager.step(scene,dt);},[]{return true;},manager.substeps(scene),[&]{manager.afterStep(scene);});
        scene.followFixedJoints();manager.afterStep(scene);
    };
    auto draw=[&]{manager.draw(scene,camera,480,360,{0,1,0});};
    std::cout<<"empty "<<memory()<<std::endl;
    for(int repeat=0;repeat<3;repeat++){
        for(auto* o:a){
            auto n=scene.particleGeneratorAction(*o,"generate").get<unsigned>();
            auto& gpu=*particles::runtime(*o).gpu;
            check(particles::ParticleTrace::bytes(gpu)==gpu.Capacity()*(particles::sand(*o)?36:32),"Unexpected VBO capacity");
            std::cout<<"buffer "<<n<<" capacity "<<gpu.Capacity()<<" bytes "<<particles::ParticleTrace::bytes(gpu)<<std::endl;
            gpu.SetDisplayMode(1);
        }
        std::cout<<"filled "<<memory()<<std::endl;
        for(int j=0;j<30;j++){tick();draw();}
        using namespace std::chrono;
        glFinish();auto begin=steady_clock::now();
        for(int j=0;j<120;j++){tick();draw();}
        glFinish();auto ms=duration<double,std::milli>(steady_clock::now()-begin).count()/120;
        std::cout<<"step "<<ms<<" resident "<<memory()<<" count "<<manager.stats.water<<" "<<manager.stats.sand<<std::endl;
        check(glGetError()==GL_NO_ERROR,"GL failure");
    }
    using namespace particles;
    auto& pool=ParticleManager::get(scene.world);
    const unsigned initial=pool.count();
    check(initial==45552&&pool.remaining()==1000000-initial,"default quota");
    auto* water=runtime(*a[0]).gpu.get();
    auto* sandGpu=runtime(*a[1]).gpu.get();
    auto view=scene.renderSettings();
    view.particleVoxels=true;
    scene.setRenderSettings(view);
    check(water->DisplayMode()==1&&sandGpu->DisplayMode()==1&&
        a[0]->specialData.value("points",false)&&a[1]->specialData.value("points",false),"global particle view");
    auto& added=scene.createParticleGenerator("particles.fluid",{0,3,0});
    check(added.specialData.value("points",false),"new generator display");
    a[0]->specialData["points"]=false;configure(*a[0],water);
    scene.setRenderSettings(view);
    check(water->DisplayMode()==0&&sandGpu->DisplayMode()==1,"local display overwritten");
    view.particleVoxels=false;
    scene.setRenderSettings(view);
    check(!added.specialData.value("points",false)&&!a[1]->specialData.value("points",false)&&
        water->DisplayMode()==0&&sandGpu->DisplayMode()==0&&pool.count()==initial,"global render reset");
    scene.destroyObject(added.id());
    if(!scene.camera())scene.createCamera();
    auto objects=scene.objectCount();
    scene.selectObject(a[0]);
    PhysicsSettings options;
    options.projectileKind=1;options.middleLaunch=true;
    scene.world.particleLimit=initial+100;
    for(int k=0;k<2;k++){
        options.particleType=k;
        manager.aim(scene,options,true);
        manager.step(scene,1.f/60,true);
        manager.aim(scene,options,false);
        check(pool.count()==initial+(k?100:83),"jet clipping");
        auto& jet=*pool.batches.back()->gpu;
        Object fresh("preset");
        fresh.particleGenerator=k?"particles.solid":"particles.fluid";
        fresh.specialData=nlohmann::json::object();
        LiquidGpu reference(*pool.world,false,k!=0);
        reference.SetParticleRadius(radius(fresh));
        configure(fresh,&reference);
        check(jet.ActiveParticleRadius()==reference.ActiveParticleRadius()&&jet.GetDensity()==reference.GetDensity()
            &&jet.DisplayMode()==reference.DisplayMode(),"launcher defaults");
        if(k)check(jet.GetSandSimulationParameters().friction==reference.GetSandSimulationParameters().friction
            &&jet.SandRenderScale()==reference.SandRenderScale()
            &&jet.GetSandRenderParameters().color==reference.GetSandRenderParameters().color,"sand preset");
        else check(jet.GetParameters().adhesion==reference.GetParameters().adhesion
            &&jet.GetRenderParameters().foamLifetime==reference.GetRenderParameters().foamLifetime
            &&jet.GetRenderParameters().colorRange==reference.GetRenderParameters().colorRange,"water preset");
    }
    check(scene.objectCount()==objects&&water->Count()==33852&&sandGpu->Count()==11700,"jet touched generator");
    const Seed single{{0,2,0},{1,0,0}};
    check(pool.append(Species::Water,.045f,single)==0,"quota bypass");
    scene.world.particleLimit=1;
    check(pool.remaining()==0&&pool.count()==initial+100,"limit shrink");
    bool rejected=false;
    try{scene.particleGeneratorAction(*a[0],"generate");}catch(...){rejected=true;}
    check(rejected&&water->Count()==33852,"destructive over-budget refill");
    pool.clear(Source::Launcher);
    check(pool.count()==initial,"clear jet");
    scene.world.particleLimit=initial+3;
    check(pool.append(Species::Water,.045f,single,77)==1,"single");
    auto* state=luaL_newstate();luaL_openlibs(state);SceneBindings bindings(scene);bindings.registerAll(state);
    if(luaL_dostring(state,R"(
        assert(scene.spawn_particles("sand",.05,{{1,2,0},{1.2,2,0},{1.4,2,0}},88)==2)
        assert(scene.spawn_particles("water",.045,{0,2,1})==0)
        assert(scene.clear_particles==nil)
    )"))throw std::runtime_error(lua_tostring(state,-1));
    pool.clear(Source::Code,88);
    if(luaL_dostring(state,R"(
        assert(scene.spawn_particles("water",.045,{0,2.5,0,1,0,0},77)==1)
    )"))throw std::runtime_error(lua_tostring(state,-1));
    lua_close(state);
    check(pool.count()==initial+2,"Lua quota");
    scene.world.particleLimit=DefaultLimit;
    auto waterId=a[0]->id();
    check(pool.append(Species::Water,.045f,single,waterId)==1,"code owner collision setup");
    options.particleType=0;
    manager.aim(scene,options,true);manager.step(scene,1.f/60,true);manager.aim(scene,options,false);
    auto& peer=scene.createParticleGenerator("particles.fluid",{0,5,0});
    const auto peerId=peer.id();
    const auto peerCount=scene.particleGeneratorAction(peer,"generate").get<unsigned>();
    const auto freeBefore=pool.remaining();
    check(pool.count()==initial+3+83+peerCount,"shared budget before deletion");
    std::weak_ptr<ObjectRuntime> deleted=a[0]->specialRuntime;
    check(scene.destroyObject(waterId)&&deleted.expired(),"generator GPU population retained");
    check(pool.remaining()==freeBefore+33852&&sandGpu->Count()==11700,"incorrect quota refund");
    tick();draw();
    check(manager.stats.water==peerCount+86&&manager.stats.sand==11700,"shared grid invalidated");
    check(scene.destroyObject(a[1]->id())&&pool.count()==peerCount+86,"sand deletion");
    check(scene.destroyObject(peerId)&&pool.count()==86,"source isolation");
    tick();draw();
    check(manager.stats.water==86&&!manager.stats.sand,"launcher or code particles lost");
    pool.clear(Source::Code);
    check(pool.count()==83,"launcher changed after generator deletion");
    pool.clear(Source::Launcher);
    check(!pool.count()&&pool.remaining()==DefaultLimit,"budget not returned");
    std::cout<<"PASS generator deletion, same-radius peer, launcher, code and quota refund"<<std::endl;
    objects=scene.objectCount();
    options.particleType=1;options.jets[1].particleRadius=.02f;options.jets[1].rate=60000;
    manager.aim(scene,options,true);
    for(int i=0;i<6;i++){
        manager.step(scene,1.f/60,true);
        pool.batches.front()->gpu->SetDisplayMode(1);draw();
    }
    manager.aim(scene,options,false);
    check(pool.count()==6000&&scene.objectCount()==objects,"empty scene jet");
    auto& grown=*pool.batches.front()->gpu;
    check(grown.ActiveParticleRadius()==.02f&&grown.GetDensity()==LiquidGpu::SandDensity,"independent radius");
    check(grown.Capacity()==8192&&ParticleTrace::bytes(grown)==8192*36,"sand capacity or VBO");
    grown.SetDisplayMode(0);draw();glFinish();check(!glGetError(),"grown ID render");
    pool.clear(Source::Launcher);
    std::cout<<"PASS joint budget, C++, Lua, independent launcher, deletion and GL growth"<<std::endl;
    for(bool solid:{false,true}){
        options=PhysicsSettings{};
        options.projectileKind=1;options.middleLaunch=true;options.particleType=int(solid);
        auto shoot=[&]{
            manager.aim(scene,options,true);manager.step(scene,1.f/60,true);manager.aim(scene,options,false);
        };
        shoot();
        auto& jet=*pool.batches.front()->gpu;
        const auto& type=defaultMaterial(solid);
        Object edited("edited");
        edited.particleGenerator=solid?"particles.solid":"particles.fluid";
        edited.specialData={{"density",42.f},{"friction",1.5f},{"points",true},{"color",{.25f,.5f,.75f}}};
        auto emitter=pool.acquire(Source::Generator,991,type.species,type.radius);
        auto& block=*emitter->gpu;
        block.position={0,2,0};block.size=glm::vec3(1.f);
        configure(edited,&block);block.Reset();
        check(block.GetDensity()==42.f&&block.DisplayMode()==1&&block.Count()>0,"generator overrides");
        shoot();
        check(pool.batches.size()==2&&jet.Count()==166&&jet.ActiveParticleRadius()==block.ActiveParticleRadius()
              &&jet.GetDensity()==(solid?LiquidGpu::SandDensity:LiquidGpu::WaterDensity)&&jet.DisplayMode()==0,"launcher isolation");
        if(solid)check(jet.GetSandSimulationParameters().friction==LiquidGpu::SandSimulationParameters{}.friction
            &&jet.GetSandRenderParameters().color==SandRenderer::Parameters{}.color,"sand overrides leaked");
        else check(jet.GetParameters().friction==LiquidGpu::Parameters{}.friction
            &&jet.GetRenderParameters().color==LiquidSurface::RenderParameters{}.color,"water overrides leaked");
        pool.clear(Source::Generator);pool.clear(Source::Launcher);
    }
    std::cout<<"PASS same-radius generator overrides isolated from existing and subsequent jets"<<std::endl;
    // Put a single interacting grain beyond the old 20-bit index boundary.
    const unsigned high=1u<<20;
    scene.world.particleLimit=high+2;
    std::vector<Seed> seeds(high+1);
    for(unsigned i=0;i<high;i++)seeds[i].position={10.f+.1f*(i%1024),1.f,10.f+.1f*(i/1024)};
    seeds.back()={{.03f,1.f,0},{0,0,1}};
    check(pool.append(Species::Sand,.02f,seeds)==high+1,"large batch");
    check(pool.append(Species::Water,.01f,Seed{{0,1,0},{}})==1&&pool.remaining()==0,"high budget");
    auto& cuda=*pool.world->GetCuda();
    std::vector<PhaseCoupling::Batch> jobs;
    for(auto& b:pool.batches){
        auto* buf=b->gpu->buffer();
        b->sweep=std::make_unique<WallSweep>(cuda);
        b->sweep->begin(*buf);
        jobs.push_back({buf,b->sweep->start(*buf),b->gpu->ActiveParticleRadius(),b->solid});
    }
    pool.world->couple(jobs,1.f/60);
    {
        physx::PxScopedCudaLock lock(cuda);
        auto vz=[&](int batch,unsigned index){
            physx::PxVec4 v;
            check(!cuda.getCudaContext()->memcpyDtoH(&v,reinterpret_cast<CUdeviceptr>(jobs[batch].buffer->getVelocities()+index),sizeof(v)),"read velocity");
            return v.z;
        };
        std::cout<<"index "<<high<<" velocities "<<vz(0,0)<<" "<<vz(0,high)<<" "<<vz(1,0)<<std::endl;
        check(vz(0,0)==0&&vz(0,high)<1&&vz(1,0)>0,"packed index alias");
    }
    pool.clear(Source::Code);

    std::cout<<"PASS"<<std::endl;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<std::endl;return 1;}
