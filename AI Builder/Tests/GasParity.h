#include "Editor/SceneArchive.h"
#include "Physics/Flow/GasGenerator.h"
#define FlowVoxelCS_vulkan_hlsl ReferenceVoxel
#include "reference/FlowGLInterop.h"
#undef FlowVoxelCS_vulkan_hlsl
#include <thread>
#include <iostream>
#include <fstream>
struct TestScene final:engine::Scene{
    engine::PhysicsWorld world{false};
    engine::gas::Generators gas;
    TestScene(){engine::gas::install(*this);}
    ~TestScene(){objects_.clear();}
    engine::PhysicsWorld* editorPhysicsWorld()noexcept override{return &world;}
    void render(float,int,int)override{}
};
constexpr int W=640,H=360;
void clear(){
    glClearColor(.125f,.125f,.125f,1);
    glClearDepth(1);
    glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
}
using Pixels=std::vector<unsigned char>;
Pixels read(){
    Pixels p(W*H*3);
    glReadPixels(0,0,W,H,GL_RGB,GL_UNSIGNED_BYTE,p.data());
    if(glGetError())throw std::runtime_error("GL error");
    return p;
}
void save(std::string name,const Pixels& p){
    std::ofstream out(name+".ppm",std::ios::binary);
    out<<"P6\n"<<W<<" "<<H<<"\n255\n";
    for(int y=H-1;y>=0;--y)out.write(reinterpret_cast<const char*>(p.data()+y*W*3),W*3);
}
void exercise(const std::filesystem::path& file){
    using namespace physx;
    TestScene scene;
    std::ifstream input(file);
    engine::SceneArchive::restore(scene,nlohmann::json::parse(input),file.parent_path());
    engine::Object* e=nullptr;
    for(auto& o:scene.objects())if(o->particleGenerator==engine::gas::typeId)e=o.get();
    if(!e||!scene.camera())throw std::runtime_error("GasTest restore");
    auto& world=scene.world.GetScene();
    auto& physics=scene.world.GetPhysics();
    engine::physics_detail::Owner<PxMaterial> mat(physics.createMaterial(.6f,.5f,.15f));
    auto box=[&](PxVec3 pos,PxVec3 half){
        engine::physics_detail::Owner<PxRigidStatic> actor(physics.createRigidStatic(PxTransform(pos)));
        engine::physics_detail::Owner<PxShape> shape(physics.createShape(PxBoxGeometry(half),*mat,true));
        if(!actor||!shape||!actor->attachShape(*shape))throw std::runtime_error("Test collider creation failed");
        world.addActor(*actor);
        return actor;
    };
    PxRigidStatic* floor=nullptr;
    if(world.getNbActors(PxActorTypeFlag::eRIGID_STATIC)!=1)throw std::runtime_error("Expected one ground");
    PxActor* base=nullptr;
    world.getActors(PxActorTypeFlag::eRIGID_STATIC,&base,1);
    floor=base->is<PxRigidStatic>();
    PxShape* slab=nullptr;
    if(!floor||floor->getShapes(&slab,1)!=1||slab->getGeometry().getType()!=PxGeometryType::eBOX||
       static_cast<const PxBoxGeometry&>(slab->getGeometry()).halfExtents!=PxVec3(15,.5f,15)||
       (floor->getGlobalPose()*slab->getLocalPose()).p!=PxVec3(0,-.5f,0))throw std::runtime_error("Ground mismatch");
    auto& g=scene.gas;
    auto update=[&](float dt){
        g.update(scene,world,dt);
        auto& r=engine::gas::runtime(*e);
        if(!r.error.empty())throw std::runtime_error(r.error);
    };
    for(int i=0;i<30000&&!g.active();++i){update(0);std::this_thread::sleep_for(std::chrono::milliseconds(10));}
    if(!g.active())throw std::runtime_error("Flow init timeout");
    std::cout<<"GasTest loaded"<<std::endl;
    auto& port=*engine::gas::runtime(*e).grid;
    ::GL::Load();
    ::FlowContext device;
    ::FlowGLInterop renderer(device);
    ::FlowSimulation original(device);
    original.SetSceneActive(true);
    original.Update(0);
    ::Camera cam;
    cam.position={7,5,10};cam.pitch=-18;cam.yaw=-125;
    const engine::particles::Camera view{scene.camera()->view(),scene.camera()->projection(float(W)/H)};
    auto& a=original.GetSettings();
    auto& b=port.GetSettings();
    if(a.radius!=b.radius||a.fuel!=b.fuel||a.temperature!=b.temperature||a.cellSize!=b.cellSize||
       a.upwardVelocity!=b.upwardVelocity||a.burnRate!=b.burnRate||a.temperatureBuoyancy!=b.temperatureBuoyancy||
       a.smoke!=b.smoke||a.coolingRate!=b.coolingRate||a.fireBrightness!=b.fireBrightness||
       a.renderDensity!=b.renderDensity||
       !std::equal(a.position,a.position+3,b.position))throw std::runtime_error("Preset mismatch");
    std::ofstream csv("trace.csv");
    csv<<"step,colliders,blocksA,blocksB,topA,topB,gridMatch,pixelsA,pixelsB,diffPixels,meanAbs,maxAbs,alignedDiff,alignedMean,alignedMax\n";
    engine::physics_detail::Owner<PxRigidStatic> obstacle;
    for(int i=1;i<=480;++i){
        if(i==241){
            a.displayMode=0;original.SetSmoke(true);
            e->specialData["preset"]="smoke";e->specialData["voxels"]=false;
        }
        if(i==91)obstacle=box({0,2,0},{1.5f,.15f,1.5f});
        if(i==136)obstacle.reset();
        if(i==151){a.emitting=false;e->specialData["emitting"]=false;}
        if(i==196){a.emitting=true;e->specialData["emitting"]=true;}
        if(i==211){a.displayMode=1;e->specialData["voxels"]=true;}
        float dt=i>60&&i<=70?0:1.f/60;
        if(dt)original.SyncRigidBodies(world);
        original.Update(dt);
        auto x=original.trace();
        clear();renderer.Draw(cam,W,H,&original);auto p=read();
        update(dt);
        auto y=port.trace();
        if(x[0]!=y[0])throw std::runtime_error("Collider mismatch");
        clear();g.draw(scene,view,W,H);auto q=read();
        if(!engine::gas::runtime(*e).error.empty())throw std::runtime_error(engine::gas::runtime(*e).error);
        int countA=0,countB=0,n=0,maxAbs=0;
        double sum=0;
        for(size_t k=0;k<p.size();k+=3){
            bool ca=false,cb=false,changed=false;
            for(int j=0;j<3;++j){
                int d=std::abs(int(p[k+j])-int(q[k+j]));
                ca|=std::abs(int(p[k+j])-32)>3;cb|=std::abs(int(q[k+j])-32)>3;
                changed|=d!=0;sum+=d;maxAbs=std::max(maxAbs,d);
            }
            countA+=ca;countB+=cb;n+=changed;
        }
        const engine::particles::Camera aligned{cam.GetViewMatrix(),cam.GetProjectionMatrix(float(W)/H)};
        clear();renderer.Draw(cam,W,H,&original);auto ref=read();
        clear();g.draw(scene,aligned,W,H);auto same=read();
        int different=0,peak=0;double error=0;
        for(size_t k=0;k<ref.size();++k){
            int d=std::abs(int(ref[k])-int(same[k]));
            error+=d;peak=std::max(peak,d);
            if(k%3==0&&!std::equal(ref.begin()+k,ref.begin()+k+3,same.begin()+k))++different;
        }
        csv<<i<<','<<x[0]<<','<<x[1]<<','<<y[1]<<','<<x[6]<<','<<y[6]<<','<<(x==y)<<','<<countA<<','<<countB<<','<<n<<','<<sum/p.size()<<','<<maxAbs<<','<<different<<','<<error/ref.size()<<','<<peak<<std::endl;
        if(i==30||i==60||i==70||i==90||i==135||i==195||i==210||i==240||i==270||i==300||i==360||i==420||i==480){
            save("original"+std::to_string(i),p);save("port"+std::to_string(i),q);
            std::cout<<i<<" blocks "<<x[1]<<"/"<<y[1]<<" pixels "<<countA<<"/"<<countB<<" MAE "<<sum/p.size()<<std::endl;
        }
    }
}
int main(int argc,char** argv){
    if(argc!=2||!glfwInit())return 2;
    glfwWindowHint(GLFW_VISIBLE,0);
    auto* w=glfwCreateWindow(W,H,"Flow parity",nullptr,nullptr);
    if(!w)return 3;
    glfwMakeContextCurrent(w);
    int status=0;
    try{exercise(argv[1]);}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;status=1;}
    glfwDestroyWindow(w);glfwTerminate();return status;
}
