#pragma once
#include "CouplingKernelPtx.h"
#include "Diagnostics/CudaDiagnostics.h"
#include <PxPhysicsAPI.h>
#include <extensions/PxCudaHelpersExt.h>
#include <cudamanager/PxCudaContext.h>
#include <vector>
#include <cmath>
#include <algorithm>
#include <map>
#include <set>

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
        int base,query,queries,kind;
        float fluid,grain,dt,gx,gy,gz,coefficient;
    };
    static_assert(sizeof(Params)==104);
    static void check(physx::PxCUresult code,const char* op){
        CudaDiagnostics::check(code.value,op,0,"phase coupling");
    }
public:
    struct Batch {physx::PxParticleBuffer* buffer; CUdeviceptr start; float radius; bool solid; float gravityScale=1.f; float coefficient=.05f;};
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
        if(!std::isfinite(dt)||dt<=0||!gravity.isFinite())throw std::runtime_error("Invalid coupling step");
        struct Group {
            std::vector<const Batch*> members;
            int begin=0,count=0,head=0,buckets=256;
            bool solid=false;
            float radius=0,gravityScale=1,coefficient=0;
        };
        // Larger radii first. Equal-radius solids precede fluids. Members
        // within one key already interact in the same native PBD solver.
        std::map<std::pair<float,bool>,Group,std::greater<>> groups;
        std::set<physx::PxParticleBuffer*> seen;
        int n=0;
        for(const auto& b:batches){
            auto* p=b.buffer;
            if(!p||!seen.insert(p).second||!b.start||!p->getPositionInvMasses()||!p->getVelocities()||
               !p->getNbActiveParticles()||p->getNbActiveParticles()>p->getMaxParticles()||
               p->getNbActiveParticles()>1000000u-n||!std::isfinite(b.gravityScale)||!std::isfinite(b.coefficient)||
               !(b.radius>0&&std::isfinite(b.radius)))throw std::runtime_error("Invalid coupling batch");
            auto& g=groups[{b.radius,b.solid}];
            g.members.push_back(&b);
            g.solid=b.solid;g.radius=b.radius;
            g.gravityScale=b.gravityScale;g.coefficient=b.coefficient;
            g.count+=int(p->getNbActiveParticles());
            n+=int(p->getNbActiveParticles());
        }
        if(groups.size()<2)return;
        int buckets=0,offset=0;
        for(auto& [key,g]:groups){
            g.begin=offset;offset+=g.count;
            while(g.buckets<2*g.count)g.buckets*=2;
            g.head=buckets;buckets+=g.buckets;
        }
        physx::PxScopedCudaLock lock(cuda_);
        auto* ctx=cuda_.getCudaContext();
        check(ctx->streamSynchronize(nullptr),"after PhysX fetch");
        if(!module_)check(ctx->moduleLoadDataEx(&module_,couplingPtx,0,nullptr,nullptr),"load coupling");
        auto bind=[&](CUfunction& f,const char* name){
            if(!f)check(ctx->moduleGetFunction(&f,module_,name),name);
        };
        bind(gather_,"gatherPhase");bind(measure_,"measure");bind(index_,"indexCoarse");
        bind(exchange_,"exchangePairs");bind(scatter_,"scatterPhase");
        // CUDA Sample and Result both have 16-byte alignment and 48-byte stride.
        const size_t bytes=96ull*n+4ull*(buckets+n+2);
        if(bytes>capacity_){
            CUdeviceptr next=0;
            size_t reserve=bytes+bytes/8;
            check(ctx->memAlloc(&next,reserve),"allocate coupling grid");
            if(storage_)ctx->memFree(storage_);
            storage_=next;capacity_=reserve;
        }
        Params q{storage_,storage_+48ull*n,storage_+96ull*n,storage_+96ull*n+4ull*buckets,
            storage_+bytes-8,n};
        q.dt=dt;
        check(ctx->memsetD32Async(q.status,0,2,nullptr),"clear phase status");
        check(ctx->memsetD32Async(q.results,0,12*n,nullptr),"clear impulse buffers");
        check(ctx->memsetD32Async(q.heads,~0u,buckets,nullptr),"clear spatial hash");
        auto launch=[&](CUfunction f,int count,void** args,const char* op){
            check(ctx->launchKernel(f,(count+127)/128,1,1,128,1,1,0,nullptr,args,nullptr,__FILE__,__LINE__),op);
            if(CudaDiagnostics::trace().sync)check(ctx->streamSynchronize(nullptr),op);
        };
        auto transfer=[&](bool write){
            int first=0;
            for(auto& [key,g]:groups)for(auto* member:g.members){
                auto& batch=*member;
                auto& b=*batch.buffer;
                int count=int(b.getNbActiveParticles());
                auto p=b.getPositionInvMasses(),v=b.getVelocities();
                auto start=batch.start;
                void* args[]={&q,&first,&count,&p,&v,&start};
                launch(write?scatter_:gather_,count,args,write?"scatterPhase":"gatherPhase");
                first+=count;
            }
        };
        transfer(false);
        int pass=0;
        void* args[]={&q,&pass};
        launch(measure_,n,args,"measure");
        // Keep every grid resident for both passes. All incident pairs
        // contribute to the common load before any impulses are computed.
        const auto heads=q.heads;
        for(pass=0;pass<2;++pass){
            for(auto it=groups.begin();it!=groups.end();++it){
                const auto& coarse=it->second;
                auto next=std::next(it);
                if(next==groups.end())break;
                q.heads=heads+4ull*coarse.head;
                q.base=coarse.begin;q.coarse=coarse.count;q.buckets=coarse.buckets;
                q.solidCoarse=int(coarse.solid);
                q.fluid=q.grain=coarse.radius;
                if(!pass)launch(index_,coarse.count,args,"indexCoarse");
                for(;next!=groups.end();++next){
                    const auto& fine=next->second;
                    q.query=fine.begin;q.queries=fine.count;
                    q.kind=coarse.solid!=fine.solid?0:(fine.solid?2:1);
                    const auto& a=coarse.solid?fine:coarse;
                    const auto& b=coarse.solid?coarse:fine;
                    q.fluid=a.radius;q.grain=b.radius;
                    q.coefficient=.5f*(a.coefficient+b.coefficient);
                    auto field=gravity*a.gravityScale;
                    q.gx=field.x;q.gy=field.y;q.gz=field.z;
                    launch(exchange_,fine.count,args,pass?"pair impulses":"pair weights");
                }
            }
        }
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
