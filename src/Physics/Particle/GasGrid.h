#pragma once
#include "GasCellsImage.h"
#include "Diagnostics/CudaDiagnostics.h"
#include <extensions/PxCudaHelpersExt.h>
#include <cudamanager/PxCudaContext.h>
#include <vector>

namespace engine::particles {
// Buffers belong to the particle world. Only occupied cells cross APIs.
class GasGrid {
public:
    struct Cell {physx::PxVec4 point,value;};
    struct Batch {physx::PxParticleBuffer* buffer;float radius;};
private:
    struct Grid {
        CUdeviceptr bins,samples,zones,size;
        unsigned mask,nzones;
        float h,dt;
    };
    static_assert(sizeof(Cell)==32&&sizeof(Grid)==48);
    physx::PxCudaContextManager& cuda_;
    CUmodule module_{};
    CUfunction bin_{},link_{},drag_{};
    CUdeviceptr storage_=0;
    size_t capacity_=0;
    static void check(physx::PxCUresult result,const char* name){
        CudaDiagnostics::check(result.value,name,0,"gas particles");
    }
public:
    explicit GasGrid(physx::PxCudaContextManager& c):cuda_(c){}
    GasGrid(const GasGrid&)=delete;
    ~GasGrid(){
        physx::PxScopedCudaLock lock(cuda_);
        auto* ctx=cuda_.getCudaContext();
        if(storage_)ctx->memFree(storage_);
        if(module_)ctx->moduleUnload(module_);
    }
    void solve(const std::vector<Batch>& batches,const std::vector<Cell>& regions,
               const std::vector<Cell>& wind,float h,float dt,std::vector<Cell>& out){
        out.clear();
        size_t total=0;
        for(auto b:batches)total+=b.buffer->getNbActiveParticles();
        if(!total||regions.empty()||!(dt>0))return;
        if(total>0x20000000u)throw std::runtime_error("Gas grid capacity exceeded");
        physx::PxScopedCudaLock lock(cuda_);
        auto* ctx=cuda_.getCudaContext();
        if(!module_)check(ctx->moduleLoadDataEx(&module_,gasCellsImage,0,nullptr,nullptr),"load gas cells");
        if(!bin_)check(ctx->moduleGetFunction(&bin_,module_,"binGas"),"bind gas cells");
        if(!link_)check(ctx->moduleGetFunction(&link_,module_,"linkGas"),"bind gas wind");
        if(!drag_)check(ctx->moduleGetFunction(&drag_,module_,"dragGas"),"bind gas impulse");
        unsigned slots=256;
        while(slots<2*total)slots*=2;
        size_t bytes=16+32ull*slots+sizeof(Cell)*(total+regions.size()+wind.size());
        if(bytes>capacity_){
            CUdeviceptr next{};
            size_t reserve=bytes+bytes/4;
            check(ctx->memAlloc(&next,reserve),"allocate gas cells");
            if(storage_)ctx->memFree(storage_);
            storage_=next;capacity_=reserve;
        }
        Grid q{storage_+16,storage_+16+32ull*slots,0,storage_,slots-1,unsigned(regions.size()),h,dt};
        q.zones=q.samples+total*sizeof(Cell);
        auto input=q.zones+regions.size()*sizeof(Cell);
        check(ctx->memsetD32Async(storage_,0,4ull+8ull*slots,nullptr),"clear gas grid");
        check(ctx->memcpyHtoD(q.zones,regions.data(),regions.size()*sizeof(Cell)),"upload gas regions");
        auto run=[&](CUfunction f,unsigned n,void** args){
            check(ctx->launchKernel(f,(n+127)/128,1,1,128,1,1,0,nullptr,args,nullptr,__FILE__,__LINE__),"gas grid pass");
        };
        for(auto b:batches){
            unsigned n=b.buffer->getNbActiveParticles();
            auto* p=b.buffer->getPositionInvMasses();
            void* args[]={&q,&n,&p,&b.radius};
            run(bin_,n,args);
        }
        if(!wind.empty()){
            unsigned n=unsigned(wind.size());
            check(ctx->memcpyHtoD(input,wind.data(),wind.size()*sizeof(Cell)),"upload gas wind");
            void* args[]={&q,&n,&input};
            run(link_,n,args);
            for(auto b:batches){
                unsigned count=b.buffer->getNbActiveParticles();
                auto* p=b.buffer->getPositionInvMasses();
                auto* v=b.buffer->getVelocities();
                void* dragArgs[]={&q,&count,&p,&v,&b.radius};
                run(drag_,count,dragArgs);
                b.buffer->raiseFlags(physx::PxParticleBufferFlag::eUPDATE_VELOCITY);
            }
        }
        unsigned used=0;
        check(ctx->memcpyDtoH(&used,storage_,4),"read gas grid count");
        if(used>total)throw std::runtime_error("Invalid gas cell count");
        out.resize(used);
        if(used)check(ctx->memcpyDtoH(out.data(),q.samples,used*sizeof(Cell)),"read gas reactions");
    }
};
}
