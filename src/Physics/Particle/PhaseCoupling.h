#pragma once
#include "CouplingKernelPtx.h"
#include "Diagnostics/CudaDiagnostics.h"
#include <PxPhysicsAPI.h>
#include <extensions/PxCudaHelpersExt.h>
#include <cudamanager/PxCudaContext.h>
#include <vector>
#include <cmath>
#include <algorithm>

namespace engine::particles {
// Cross-phase pass between fetchResultsParticleSystem and rigid CCD.
// Scratch storage never owns a PhysX pointer across calls.
class PhaseCoupling {
    physx::PxCudaContextManager& cuda_;
    CUmodule module_=nullptr;
    CUfunction gather_{},measure_{},index_{},exchange_{},scatter_{};
    CUdeviceptr storage_=0;
    size_t capacity_=0;
    struct Params {
        CUdeviceptr samples,results,heads,links,status;
        int count,coarse,buckets,solidCoarse;
        float fluid,grain,dt,gx,gy,gz;
    };
    static_assert(sizeof(Params)==80);
    static void check(physx::PxCUresult code,const char* op){
        CudaDiagnostics::check(code.value,op,0,"phase coupling");
    }
public:
    struct Batch {physx::PxParticleBuffer* buffer; CUdeviceptr start; float radius; bool solid; float gravityScale=1.f;};
    explicit PhaseCoupling(physx::PxCudaContextManager& cuda):cuda_(cuda){}
    PhaseCoupling(const PhaseCoupling&)=delete;
    ~PhaseCoupling(){
        physx::PxScopedCudaLock lock(cuda_);
        auto* ctx=cuda_.getCudaContext();
        ctx->streamSynchronize(nullptr);
        if(storage_)ctx->memFree(storage_);
        if(module_)ctx->moduleUnload(module_);
    }
    void solve(const std::vector<Batch>& batches,float dt,physx::PxVec3 gravity){
        int counts[2]={};float radii[2]={};
        if(!std::isfinite(dt)||dt<=0||!gravity.isFinite())throw std::runtime_error("Invalid coupling step");
        for(const auto& b:batches){
            auto* p=b.buffer;
            if(!p||!b.start||!p->getPositionInvMasses()||!p->getVelocities()||
               !p->getNbActiveParticles()||p->getNbActiveParticles()>p->getMaxParticles()||
               p->getNbActiveParticles()>1000000u-counts[0]-counts[1]||
               !(b.radius>0&&std::isfinite(b.radius)))throw std::runtime_error("Invalid coupling batch");
            if(!b.solid&&!counts[0])gravity*=b.gravityScale;
            auto& r=radii[b.solid];
            if(r&&std::abs(r-b.radius)>1.e-5f)throw std::runtime_error("Inconsistent phase spacing");
            r=b.radius;counts[b.solid]+=int(p->getNbActiveParticles());
        }
        if(!counts[0]||!counts[1])return;
        physx::PxScopedCudaLock lock(cuda_);
        auto* ctx=cuda_.getCudaContext();
        check(ctx->streamSynchronize(nullptr),"after PhysX fetch");
        if(!module_)check(ctx->moduleLoadDataEx(&module_,couplingPtx,0,nullptr,nullptr),"load coupling");
        auto bind=[&](CUfunction& f,const char* name){
            if(!f)check(ctx->moduleGetFunction(&f,module_,name),name);
        };
        bind(gather_,"gatherPhase");bind(measure_,"measure");bind(index_,"indexCoarse");
        bind(exchange_,"exchangePairs");bind(scatter_,"scatterPhase");
        const bool solidFirst=radii[1]>=radii[0];
        const int n=counts[0]+counts[1],m=counts[solidFirst];
        int buckets=256;while(buckets<2*m)buckets*=2;
        // CUDA Sample and Result both have 16-byte alignment and 48-byte stride.
        const size_t bytes=96ull*n+4ull*(buckets+m+2);
        if(bytes>capacity_){
            CUdeviceptr next=0;
            size_t reserve=bytes+bytes/8;
            check(ctx->memAlloc(&next,reserve),"allocate coupling grid");
            if(storage_)ctx->memFree(storage_);
            storage_=next;capacity_=reserve;
        }
        Params q{storage_,storage_+48ull*n,storage_+96ull*n,storage_+96ull*n+4ull*buckets,
            storage_+bytes-8,n,m,buckets,int(solidFirst),radii[0],radii[1],dt,gravity.x,gravity.y,gravity.z};
        check(ctx->memsetD32Async(q.status,0,2,nullptr),"clear phase status");
        check(ctx->memsetD32Async(q.results,0,12*n,nullptr),"clear impulse buffers");
        check(ctx->memsetD32Async(q.heads,~0u,buckets,nullptr),"clear spatial hash");
        auto launch=[&](CUfunction f,int count,void** args,const char* op){
            check(ctx->launchKernel(f,(count+127)/128,1,1,128,1,1,0,nullptr,args,nullptr,__FILE__,__LINE__),op);
            if(CudaDiagnostics::trace().sync)check(ctx->streamSynchronize(nullptr),op);
        };
        auto transfer=[&](bool write){
            int offset=0;
            for(bool solid:{solidFirst,!solidFirst})for(auto& batch:batches)if(batch.solid==solid){
                auto& b=*batch.buffer;
                int count=int(b.getNbActiveParticles());
                auto p=b.getPositionInvMasses(),v=b.getVelocities();
                auto start=batch.start;
                void* args[]={&q,&offset,&count,&p,&v,&start};
                launch(write?scatter_:gather_,count,args,write?"scatterPhase":"gatherPhase");
                offset+=count;
            }
        };
        transfer(false);
        int pass=0;
        void* args[]={&q,&pass};
        launch(measure_,n,args,"measure");
        launch(index_,m,args,"indexCoarse");
        launch(exchange_,n-m,args,"phase weights");
        pass=1;
        launch(exchange_,n-m,args,"phase impulses");
        transfer(true);
        check(ctx->streamSynchronize(nullptr),"finish phase coupling");
        unsigned invalid=0;
        check(ctx->memcpyDtoH(&invalid,q.status+4,4),"read phase status");
        if(invalid)throw std::runtime_error("Invalid PhysX particle before coupling");
        for(auto& b:batches){
            b.buffer->raiseFlags(physx::PxParticleBufferFlag::eUPDATE_POSITION);
            b.buffer->raiseFlags(physx::PxParticleBufferFlag::eUPDATE_VELOCITY);
        }
    }
};
}
