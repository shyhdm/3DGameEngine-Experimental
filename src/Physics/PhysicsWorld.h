#pragma once
#include <chrono>
#include "Physics/PhysicsDefaults.h"
#include "Physics/CollisionLibrary.h"
#include <PxPhysicsAPI.h>
#include <gpu/PxGpu.h>
#include <cudamanager/PxCudaContextManager.h>
#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <malloc.h>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <string>
#include <vector>

namespace engine {
struct PhysicsSettings {
    bool collisionGrid=false,useGpu=true,middleLaunch=false;
    // Reserved for future soft-body support; rigid bodies do not use these values.
    unsigned softIterations=8,softResolution=4;
    bool softSelfCollision=false;
    int projectile=0;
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
    physx::PxCudaContextManager* gpuContext(){
        std::lock_guard lock(cudaMutex);
        if(!cuda){
            physx::PxCudaContextManagerDesc desc;
            Owner<physx::PxCudaContextManager> next(PxCreateCudaContextManager(*foundation,desc,PxGetProfilerCallback()));
            if(!next||!next->contextIsValid())throw std::runtime_error("PhysX GPU initialization failed. Check the NVIDIA driver and PhysXGpu_64.dll beside the executable.");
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

// Core DLLs only: no dependency on a Release-only PhysXExtensions static library.
class Dispatcher final : public physx::PxCpuDispatcher {
public:
    Dispatcher() {
        try { for(unsigned i=0;i<2;++i) workers_.emplace_back([this] { Run(); }); }
        catch(...) { Stop(); throw; }
    }
    ~Dispatcher() override { Stop(); }
    void submitTask(physx::PxBaseTask& task) override {
        { std::lock_guard lock(mutex_); tasks_.push_back(&task); }
        ready_.notify_one();
    }
    uint32_t getWorkerCount() const override { return static_cast<uint32_t>(workers_.size()); }
private:
    std::mutex mutex_;
    std::condition_variable ready_;
    std::deque<physx::PxBaseTask*> tasks_;
    std::vector<std::thread> workers_;
    bool stopping_=false;
    void Stop() noexcept {
        { std::lock_guard lock(mutex_); stopping_=true; }
        ready_.notify_all();
        for(auto& worker:workers_) if(worker.joinable()) worker.join();
    }
    void Run() {
        for(;;) {
            physx::PxBaseTask* task;
            {
                std::unique_lock lock(mutex_);
                ready_.wait(lock,[this] { return stopping_ || !tasks_.empty(); });
                if(tasks_.empty()) return;
                task=tasks_.front(); tasks_.pop_front();
            }
            task->run(); task->release();
        }
    }
};
inline physx::PxFilterFlags Filter(physx::PxFilterObjectAttributes a,physx::PxFilterData fa,
                                  physx::PxFilterObjectAttributes b,physx::PxFilterData fb,
                                  physx::PxPairFlags& flags,const void*,physx::PxU32) {
    // A family may exclude contacts against its static supports while retaining external contacts.
    if((fa.word0||fa.word1)&&fa.word0==fb.word0&&fa.word1==fb.word1&&(fa.word2||fb.word2))
        return physx::PxFilterFlag::eSUPPRESS;
    if(physx::PxFilterObjectIsTrigger(a) || physx::PxFilterObjectIsTrigger(b))
        flags=physx::PxPairFlag::eTRIGGER_DEFAULT;
    else flags=physx::PxPairFlag::eCONTACT_DEFAULT | physx::PxPairFlag::eDETECT_CCD_CONTACT;
    return physx::PxFilterFlag::eDEFAULT;
}
struct WorldState {
    std::shared_ptr<Context> context=Context::Shared();
    std::unique_ptr<CollisionLibrary> collisions=std::make_unique<CollisionLibrary>(*context->physics);
    Dispatcher dispatcher;
    Owner<physx::PxScene> scene;
    explicit WorldState(bool useGpu) {
        physx::PxSceneDesc desc(context->physics->getTolerancesScale());
        desc.gravity={0,PhysicsDefaults::gravity,0};
        desc.cpuDispatcher=&dispatcher;
        desc.filterShader=Filter;
        desc.flags|=physx::PxSceneFlag::eENABLE_CCD;
        desc.solverType=physx::PxSolverType::eTGS;
        if(useGpu) {
            // Keep CUDA modules/context alive across scene replacements. Each
            // world owns its PxScene; the shared foundation owns the GPU context.
            desc.cudaContextManager=context->gpuContext();
            desc.flags|=physx::PxSceneFlag::eENABLE_GPU_DYNAMICS|physx::PxSceneFlag::eENABLE_PCM;
            desc.broadPhaseType=physx::PxBroadPhaseType::eGPU;
        }
        scene.reset(Require(context->physics->createScene(desc)));
        if(useGpu && (!scene->getFlags().isSet(physx::PxSceneFlag::eENABLE_GPU_DYNAMICS) ||
                      scene->getBroadPhaseType()!=physx::PxBroadPhaseType::eGPU))
            throw std::runtime_error("PhysX did not enable the requested GPU simulation.");
    }
};
} // namespace physics_detail

class RigidBody;
// Call from the scene thread. Update waits for simulation before returning.
class PhysicsWorld final {
public:
    explicit PhysicsWorld(bool useGpu=true):state_(std::make_shared<physics_detail::WorldState>(useGpu)) {}
    PhysicsWorld(const PhysicsWorld&)=delete;
    PhysicsWorld& operator=(const PhysicsWorld&)=delete;
    [[nodiscard]] bool UsesGpu() const noexcept {
        return state_->scene->getFlags().isSet(physx::PxSceneFlag::eENABLE_GPU_DYNAMICS);
    }
    [[nodiscard]] physx::PxScene& GetScene() noexcept { return *state_->scene; }
    [[nodiscard]] physx::PxPhysics& GetPhysics() noexcept { return *state_->context->physics; }
    // Read after Update has completed; includes each shape's local pose.
    template<class Visitor> void ForEachCollisionShape(Visitor&& visitor) const {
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
                    visitor(shape->getGeometry(),actor->getGlobalPose()*shape->getLocalPose(),actor->is<physx::PxRigidStatic>()!=nullptr);
            }
        }
    }
    // Render-thread total across all worlds and substeps in the current frame.
    struct FrameTiming {
        double milliseconds=0,submit=0,fetch=0;
        unsigned steps=0,rigid=0;
        unsigned worlds=0,gpuWorlds=0;
    };
    static void ResetFrameTiming() noexcept { timing()={}; }
    [[nodiscard]] static double FrameMilliseconds() noexcept { return timing().milliseconds; }
    [[nodiscard]] static FrameTiming CurrentFrameTiming() noexcept { return timing(); }
    void Update(float deltaTime) {
        ++timing().worlds;
        timing().gpuWorlds+=UsesGpu()?1u:0u;
        timing().rigid+=state_->scene->getNbActors(physx::PxActorTypeFlag::eRIGID_STATIC|physx::PxActorTypeFlag::eRIGID_DYNAMIC);
        if(!std::isfinite(deltaTime) || deltaTime<=0) return;
        accumulator_+=std::min(static_cast<double>(deltaTime),0.25);
        unsigned steps=0;
        if(accumulator_<step_) return;
        const auto begin=std::chrono::steady_clock::now();
        while(accumulator_>=step_ && steps<8) {
            const auto submitBegin=std::chrono::steady_clock::now();
            state_->scene->simulate(static_cast<float>(step_));
            const auto fetchBegin=std::chrono::steady_clock::now();
            physx::PxU32 errorState=0;
            if(!state_->scene->fetchResults(true,&errorState) || errorState!=0)
                throw std::runtime_error("PhysX simulation failed while fetching results.");
            const auto fetchEnd=std::chrono::steady_clock::now();
            timing().submit+=std::chrono::duration<double,std::milli>(fetchBegin-submitBegin).count();
            timing().fetch+=std::chrono::duration<double,std::milli>(fetchEnd-fetchBegin).count();
            ++timing().steps;
            accumulator_-=step_; ++steps;
        }
        timing().milliseconds+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count();
        // Bound catch-up work after a breakpoint or a long frame.
        if(accumulator_>=step_) accumulator_=std::fmod(accumulator_,step_);
    }
private:
    friend class RigidBody;
    static FrameTiming& timing() noexcept { static thread_local FrameTiming value; return value; }
    std::shared_ptr<physics_detail::WorldState> state_;
    static constexpr double step_=PhysicsDefaults::timeStep;
    double accumulator_=0;
};
} // namespace engine
