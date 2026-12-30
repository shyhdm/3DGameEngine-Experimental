#pragma once
#include <chrono>
#include "Physics/Particle/ParticleTypes.h"
#include <functional>
#include "Physics/PhysicsWorld/PhysicsDefaults.h"
#include "Physics/RigidBody/CollisionLibrary.h"
#include "Physics/SoftBody/SoftMeshLibrary.h"
#include <PxPhysicsAPI.h>
#include "Physics/Blast/BlastContacts.h"
#include <characterkinematic/PxControllerManager.h>
#include <extensions/PxDefaultCpuDispatcher.h>
#include <gpu/PxGpu.h>
#include <cudamanager/PxCudaContextManager.h>
#include <cudamanager/PxCudaContext.h>
#include "Diagnostics/CudaDiagnostics.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <malloc.h>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <string>
#include <vector>

namespace engine {
enum class PhysicsSolver { PGS, TGS };
inline constexpr PhysicsSolver defaultPhysicsSolver=PhysicsSolver::TGS;
inline constexpr auto resolveSolver(PhysicsSolver solver) noexcept {
    return solver==PhysicsSolver::TGS?physx::PxSolverType::eTGS:physx::PxSolverType::ePGS;
}
struct PhysicsSettings {
    PhysicsSolver solver=defaultPhysicsSolver;
    bool collisionGrid=false,useGpu=true,middleLaunch=false;
    // Global settings shared by every scene; resolution applies to new soft bodies.
    unsigned softIterations=8,softResolution=4;
    bool softSelfCollision=false;
    int particleLimit=particles::DefaultLimit;
    struct ParticleJet {
        float speed=20,rate=5000,radius=.5f;
        particles::Species species=particles::Species::Water;
        float particleRadius=particles::defaultMaterial(false).radius;
    };
    ParticleJet jets[2]={{},{20,5000,.5f,particles::Species::Sand,particles::defaultMaterial(true).radius}};
    int particleType=0;
    int projectileKind=0;
    int projectile=0,projectileType=0; // Object model and type: 0 rigid, 1 volume soft, 2 fracture.
    float launchSpeed=20.0f,launchSize=1.0f,launchMass=10.0f;
    std::string error;
};
namespace physics_detail {
template<class T> struct Release { void operator()(T* value) const noexcept { if(value) value->release(); } };
template<class T> using Owner=std::unique_ptr<T,Release<T>>;
template<class T> T* Require(T* value) {
    if(!value) throw std::runtime_error("PhysX resource creation failed.");
    return value;
}
class Allocator final : public physx::PxAllocatorCallback {
    void* allocate(size_t size,const char*,const char*,int) override { return _aligned_malloc(size,16); }
    void deallocate(void* ptr) override { _aligned_free(ptr); }
};
class Errors final : public physx::PxErrorCallback {
    void reportError(physx::PxErrorCode::Enum code,const char* message,const char* file,int line) override {
        // PhysX can report the original asynchronous failure before GL interop does.
        if(code!=physx::PxErrorCode::eDEBUG_INFO && message &&
           (std::strstr(message,"CUDA")||std::strstr(message,"cuda")||std::strstr(message,"GPU")||
            code==physx::PxErrorCode::eINTERNAL_ERROR||code==physx::PxErrorCode::eABORT)){
            try {
                CudaDiagnostics::report("PhysX ["+std::to_string(int(code))+"] "+message+
                    " ("+(file?file:"?")+":"+std::to_string(line)+")");
            }catch(...){ /* Never propagate through an SDK callback. */ }
        }
        std::fprintf(stderr,"PhysX [%d]: %s (%s:%d)\n",static_cast<int>(code),message,file,line);
    }
};
struct Context {
    Allocator allocator;
    Errors errors;
    Owner<physx::PxFoundation> foundation;
    Owner<physx::PxPhysics> physics;
    std::mutex cudaMutex;
    Owner<physx::PxCudaContextManager> cuda;
    // FEM kernels index the scene GPU table with PxPhysics material handles.
    // Releasing a world's materials can leave holes in that global table while
    // another world/history still owns higher handles; a newly created scene
    // then packs GPU slots differently and the first body reads the wrong FEM
    // coefficients. Keep handles dense for the shared PxPhysics lifetime and
    // recycle coefficients through one pool instead of releasing scene slots.
    // Recycle dense material slots. Never edit another live actor's coefficients.
    std::vector<Owner<physx::PxDeformableSurfaceMaterial>> surfaces;
    std::vector<physx::PxDeformableSurfaceMaterial*> freeSurfaces;
    physx::PxDeformableSurfaceMaterial* acquireSurface(float young){
        if(!freeSurfaces.empty()){
            auto* m=freeSurfaces.back();freeSurfaces.pop_back();
            m->setYoungsModulus(young);return m;
        }
        if(freeSurfaces.capacity()<=surfaces.size())freeSurfaces.reserve(2*surfaces.size()+8);
        Owner<physx::PxDeformableSurfaceMaterial> m(Require(physics->createDeformableSurfaceMaterial(young,.32f,.3f,.006f,.00002f)));
        auto* result=m.get();surfaces.push_back(std::move(m));return result;
    }
    std::vector<Owner<physx::PxDeformableVolumeMaterial>> softMaterials;
    std::vector<physx::PxDeformableVolumeMaterial*> freeSoftMaterials;
    physx::PxDeformableVolumeMaterial* acquireSoftMaterial(){
        if(!freeSoftMaterials.empty()){auto* value=freeSoftMaterials.back();freeSoftMaterials.pop_back();value->setYoungsModulus(20000.f);value->setPoissons(.35f);value->setDynamicFriction(.2f);value->setElasticityDamping(.05f);return value;}
        if(freeSoftMaterials.capacity()<softMaterials.size()+1)freeSoftMaterials.reserve(std::max<std::size_t>(8,freeSoftMaterials.capacity()*2));
        Owner<physx::PxDeformableVolumeMaterial> value(Require(physics->createDeformableVolumeMaterial(20000.f,.35f,.2f,.05f)));
        auto* result=value.get();softMaterials.push_back(std::move(value));return result;
    }
    void returnSoftMaterial(physx::PxDeformableVolumeMaterial* value)noexcept{if(value)freeSoftMaterials.push_back(value);}
    physx::PxCudaContextManager* gpuContext(){
        std::lock_guard lock(cudaMutex);
        if(!cuda){
            physx::PxCudaContextManagerDesc desc;
            Owner<physx::PxCudaContextManager> next(PxCreateCudaContextManager(*foundation,desc,PxGetProfilerCallback()));
            if(!next||!next->contextIsValid())throw std::runtime_error(engine::CudaDiagnostics::initializationFailure(bool(next)));
            cuda=std::move(next);
        }
        return cuda.get();
    }
    Context() {
        foundation.reset(Require(PxCreateFoundation(PX_PHYSICS_VERSION,allocator,errors)));
        physics.reset(Require(PxCreatePhysics(PX_PHYSICS_VERSION,*foundation,physx::PxTolerancesScale{},false,nullptr)));
    }
    static std::shared_ptr<Context> Shared() {
        // One foundation per process; all worlds share its lifetime.
        static auto context=std::make_shared<Context>();
        return context;
    }
};

inline physx::PxFilterFlags Filter(physx::PxFilterObjectAttributes a,physx::PxFilterData fa,
                                  physx::PxFilterObjectAttributes b,physx::PxFilterData fb,
                                  physx::PxPairFlags& flags,const void*,physx::PxU32) {
    // An exceptional recovery pair supplies its own local contact constraints.
    // The tag is unique to that pair; rigid/world contacts are unaffected.
    if((fa.word3&0x80000000u)&&fa.word3==fb.word3&&
       physx::PxGetFilterObjectType(a)==physx::PxFilterObjectType::eDEFORMABLE_VOLUME&&
       physx::PxGetFilterObjectType(b)==physx::PxFilterObjectType::eDEFORMABLE_VOLUME)
        return physx::PxFilterFlag::eSUPPRESS;
    // A family may exclude contacts against its static supports while retaining external contacts.
    if((fa.word0||fa.word1)&&fa.word0==fb.word0&&fa.word1==fb.word1&&(fa.word2||fb.word2))
        return physx::PxFilterFlag::eSUPPRESS;
    if(physx::PxFilterObjectIsTrigger(a) || physx::PxFilterObjectIsTrigger(b))
        flags=physx::PxPairFlag::eTRIGGER_DEFAULT;
    else {
        flags=physx::PxPairFlag::eCONTACT_DEFAULT;
        const bool deformable=physx::PxGetFilterObjectType(a)==physx::PxFilterObjectType::eDEFORMABLE_VOLUME||
                              physx::PxGetFilterObjectType(b)==physx::PxFilterObjectType::eDEFORMABLE_VOLUME||
                              physx::PxGetFilterObjectType(a)==physx::PxFilterObjectType::eDEFORMABLE_SURFACE||
                              physx::PxGetFilterObjectType(b)==physx::PxFilterObjectType::eDEFORMABLE_SURFACE;
        // Contact modification routes rigid terrain pairs to the CPU. GPU-only
        // FEM contacts must stay on the GPU or the terrain pair has no solver response.
        if(!deformable){
            if(fa.word3==HeightFieldCollision::filterTag||fb.word3==HeightFieldCollision::filterTag)flags|=physx::PxPairFlag::eMODIFY_CONTACTS;
            if(fracture::watched(fa.word3)||fracture::watched(fb.word3))
                flags|=physx::PxPairFlag::eNOTIFY_TOUCH_FOUND|physx::PxPairFlag::eNOTIFY_TOUCH_CCD|physx::PxPairFlag::eNOTIFY_CONTACT_POINTS;
            flags|=physx::PxPairFlag::eDETECT_CCD_CONTACT;
        }
    }
    return physx::PxFilterFlag::eDEFAULT;
}
class TerrainContacts final:public physx::PxContactModifyCallback {
    void onContactModify(physx::PxContactModifyPair*,physx::PxU32)override{}
};
struct WorldState {
    std::shared_ptr<Context> context=Context::Shared();
    std::unique_ptr<CollisionLibrary> collisions=std::make_unique<CollisionLibrary>(*context->physics);
    std::unique_ptr<SoftMeshLibrary> softMeshes=std::make_unique<SoftMeshLibrary>(*context->physics);
    std::uint64_t revision=0;
    physx::PxDeformableVolumeMaterial* acquireSoftMaterial(){return context->acquireSoftMaterial();}
    void returnSoftMaterial(physx::PxDeformableVolumeMaterial* value)noexcept{context->returnSoftMaterial(value);}
    Owner<physx::PxDefaultCpuDispatcher> dispatcher{Require(physx::PxDefaultCpuDispatcherCreate(2))};
    TerrainContacts terrainContacts;
    fracture::Contacts impacts;
    Owner<physx::PxScene> scene;
    Owner<physx::PxControllerManager> controllers;
    physx::PxControllerManager& playerControllers(){if(!controllers)controllers.reset(Require(PxCreateControllerManager(*scene)));return *controllers;}
    const unsigned clothPairUpdates;
    explicit WorldState(bool useGpu,unsigned updates=0,PhysicsSolver solver=defaultPhysicsSolver):clothPairUpdates(solver==PhysicsSolver::TGS?updates:0) {
        physx::PxSceneDesc desc(context->physics->getTolerancesScale());
        desc.gravity={0,PhysicsDefaults::gravity,0};
        desc.cpuDispatcher=dispatcher.get();
        desc.simulationEventCallback=&impacts;
        desc.filterShader=Filter;desc.contactModifyCallback=&terrainContacts;
        desc.flags|=physx::PxSceneFlag::eENABLE_CCD;
        desc.solverType=resolveSolver(solver);
        if(useGpu) {
            // Keep CUDA modules/context alive across scene replacements. Each
            // world owns its PxScene; the shared foundation owns the GPU context.
            // A particle can produce multiple rigid contacts in one
            // speculative CCD step. The SDK default overflows at 1M.
            desc.gpuDynamicsConfig.maxParticleContacts=4u*1024u*1024u;
            desc.cudaContextManager=context->gpuContext();
            desc.flags|=physx::PxSceneFlag::eENABLE_GPU_DYNAMICS|physx::PxSceneFlag::eENABLE_PCM;
            desc.broadPhaseType=physx::PxBroadPhaseType::eGPU;
        }
        scene.reset(Require(context->physics->createScene(desc)));
        if(scene->getSolverType()!=desc.solverType)throw std::runtime_error("PhysX solver mismatch");
        if(useGpu && (!scene->getFlags().isSet(physx::PxSceneFlag::eENABLE_GPU_DYNAMICS) ||
                      scene->getBroadPhaseType()!=physx::PxBroadPhaseType::eGPU))
            throw std::runtime_error("PhysX did not enable the requested GPU simulation.");
    }
};
} // namespace physics_detail

class RigidBody;
class SoftBody;
// Call from the scene thread. Update waits for simulation before returning.
class PhysicsWorld final {
public:
    explicit PhysicsWorld(bool useGpu=true,unsigned clothUpdates=0,PhysicsSolver solver=defaultPhysicsSolver):state_(std::make_shared<physics_detail::WorldState>(useGpu,clothUpdates,solver)) {}
    PhysicsWorld(const PhysicsWorld&)=delete;
    PhysicsWorld& operator=(const PhysicsWorld&)=delete;
    [[nodiscard]] bool UsesGpu() const noexcept {
        return state_->scene->getFlags().isSet(physx::PxSceneFlag::eENABLE_GPU_DYNAMICS);
    }
    auto& impactEvents(){return state_->impacts.hits;}
    [[nodiscard]] physx::PxScene& GetScene() noexcept { return *state_->scene; }
    [[nodiscard]] physx::PxPhysics& GetPhysics() noexcept { return *state_->context->physics; }
    std::uint64_t SimulationRevision()const noexcept{return state_->revision;}
    void ClearAccumulator() noexcept { accumulator_=0; }
    float RenderInterpolationAlpha()const noexcept{return static_cast<float>(std::clamp(accumulator_/step_,0.0,1.0));}
    // Read after Update has completed; includes each shape's local pose.
    template<class Visitor> void ForEachCollisionShape(Visitor&& visitor) const {
        ForEachRigidShape([&](const physx::PxRigidActor& actor,const physx::PxShape& shape){
            visitor(shape.getGeometry(),actor.getGlobalPose()*shape.getLocalPose(),actor.is<physx::PxRigidStatic>()!=nullptr);
        });
    }
    template<class Visitor> void ForEachRigidShape(Visitor&& visitor) const {
        const auto types=physx::PxActorTypeFlag::eRIGID_STATIC|physx::PxActorTypeFlag::eRIGID_DYNAMIC;
        std::vector<physx::PxActor*> actors(state_->scene->getNbActors(types));
        const auto count=state_->scene->getActors(types,actors.data(),static_cast<physx::PxU32>(actors.size()));
        std::vector<physx::PxShape*> shapes;
        for(physx::PxU32 i=0;i<count;++i) {
            const auto* actor=static_cast<const physx::PxRigidActor*>(actors[i]);
            shapes.resize(actor->getNbShapes());
            const auto shapeCount=actor->getShapes(shapes.data(),static_cast<physx::PxU32>(shapes.size()));
            for(physx::PxU32 j=0;j<shapeCount;++j) {
                const auto* shape=shapes[j];
                if(shape->getFlags().isSet(physx::PxShapeFlag::eSIMULATION_SHAPE))
                    visitor(*actor,*shape);
            }
        }
    }
    template<class Visitor> void ForEachSoftTetrahedron(Visitor&& visitor) const {
        std::vector<physx::PxDeformableVolume*> actors(state_->scene->getNbDeformableVolumes());
        state_->scene->getDeformableVolumes(actors.data(),static_cast<physx::PxU32>(actors.size()));
        auto* cuda=UsesGpu()?state_->context->gpuContext():nullptr;
        for(auto* actor:actors){const auto* mesh=actor->getCollisionMesh();std::vector<physx::PxVec4> vertices(mesh->getNbVertices());
            {physx::PxScopedCudaLock lock(*cuda);if(cuda->getCudaContext()->memcpyDtoH(vertices.data(),reinterpret_cast<CUdeviceptr>(actor->getPositionInvMassBufferD()),vertices.size()*sizeof(physx::PxVec4)))throw std::runtime_error("Cannot read soft collision mesh.");}
            const auto* raw=mesh->getTetrahedrons();const bool index16=mesh->getTetrahedronMeshFlags().isSet(physx::PxTetrahedronMeshFlag::e16_BIT_INDICES);
            for(physx::PxU32 t=0;t<mesh->getNbTetrahedrons();++t){std::array<physx::PxVec3,4> p;
                for(int i=0;i<4;++i){const auto index=index16?static_cast<const physx::PxU16*>(raw)[t*4+i]:static_cast<const physx::PxU32*>(raw)[t*4+i];p[i]=vertices[index].getXYZ();}visitor(p);}
        }
    }
    // Render-thread total across all worlds and substeps in the current frame.
    struct FrameTiming {
        double milliseconds=0,submit=0,fetch=0,particleFetch=0;
        unsigned steps=0,rigid=0;
        unsigned worlds=0,gpuWorlds=0;
    };
    static void ResetFrameTiming() noexcept { timing()={}; }
    [[nodiscard]] static double FrameMilliseconds() noexcept { return timing().milliseconds; }
    [[nodiscard]] static FrameTiming CurrentFrameTiming() noexcept { return timing(); }
    void Update(float deltaTime,const std::function<void(float)>& beforeStep={},const std::function<bool()>& ready={},
                unsigned substeps=1,const std::function<void()>& betweenSteps={}) {
        if(!substeps||substeps>8||(substeps>1&&!betweenSteps))
            throw std::invalid_argument("Invalid physics substep schedule");
        ++timing().worlds;
        timing().gpuWorlds+=UsesGpu()?1u:0u;
        timing().rigid+=state_->scene->getNbActors(physx::PxActorTypeFlag::eRIGID_STATIC|physx::PxActorTypeFlag::eRIGID_DYNAMIC);
        if(!std::isfinite(deltaTime) || deltaTime<=0) return;
        // Match the source project's clock: admit at most one 60 Hz tick per
        // draw frame, without additional soft-body substeps or catch-up bursts.
        accumulator_+=std::min(static_cast<double>(deltaTime),step_);
        if(accumulator_<step_) return;
        // A pending surface kernel owns the velocity buffers. Keep the tick
        // due for the next frame without blocking rendering or bursting.
        if(ready&&!ready()){accumulator_=step_;return;}
        if(ready&&accumulator_>=2*step_)accumulator_=step_;
        const auto begin=std::chrono::steady_clock::now();
        while(accumulator_>=step_) {
            // The scene clock, revisions and cleanup cadence remain at 60 Hz.
            // Each internal step owns a fresh snapshot and a complete fetch.
            const float dt=static_cast<float>(step_/substeps);
            for(unsigned sub=0;sub<substeps;++sub){
                if(beforeStep)beforeStep(dt);
                const auto submitBegin=std::chrono::steady_clock::now();
                state_->scene->simulate(dt);
                const auto fetchBegin=std::chrono::steady_clock::now();
                physx::PxU32 errorState=0;
                if(!state_->scene->fetchResults(true,&errorState) || errorState!=0)
                    throw std::runtime_error("PhysX simulation failed while fetching results.");
                const auto fetchEnd=std::chrono::steady_clock::now();
                if(state_->scene->getNbPBDParticleSystems()){
                    state_->scene->fetchResultsParticleSystem();
                    timing().particleFetch+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-fetchEnd).count();
                }
                timing().submit+=std::chrono::duration<double,std::milli>(fetchBegin-submitBegin).count();
                timing().fetch+=std::chrono::duration<double,std::milli>(fetchEnd-fetchBegin).count();
                if(sub+1<substeps)betweenSteps();
            }
            ++state_->revision;++timing().steps;accumulator_-=step_;
        }
        timing().milliseconds+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count();
    }
private:
    friend class PlayerController;
    friend class RigidBody;
    friend class SoftBody;
    friend class SurfaceBody;
class SoftBody;
    static FrameTiming& timing() noexcept { static thread_local FrameTiming value; return value; }
    std::shared_ptr<physics_detail::WorldState> state_;
    static constexpr double step_=PhysicsDefaults::timeStep;
    double accumulator_=0;
public:
    // Declared after state_ so all particle resources detach before PhysX teardown.
    std::shared_ptr<particles::ParticleManager> particleManager;
    unsigned particleLimit=particles::DefaultLimit;
};
} // namespace engine
