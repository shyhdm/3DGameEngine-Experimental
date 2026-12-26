#pragma once
#include "FlowContext.h"
#include "FlowRigidFeedback.h"
#include "FlowMeshFeedback.h"
#include "Gpu/FlowExchange.hlsl.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace engine::gas {
// One pair of GPU passes per grid, independent of the number of emitting objects.
class FlowExchange final {
    struct Params {
        NvFlowSparseLevelParams velocity,density;
        NvFlowUint layers;
        float blend;
        NvFlowUint pad[2];
    };
    struct Upload {
        NvFlowBuffer* constants=nullptr;
        NvFlowBuffer* layers=nullptr;
        NvFlowUint capacity=0;
        NvFlowUint64 frame=0;
    };
    FlowContext& flow_;
    NvFlowComputePipeline* gather_=nullptr;
    NvFlowComputePipeline* apply_=nullptr;
    NvFlowSampler* sampler_=nullptr;
    std::vector<Upload> uploads_;

    template<size_t N,size_t Bytes>
    void dispatch(NvFlowComputePipeline*& pipeline,const unsigned char (&code)[Bytes],
                  const NvFlowDescriptorType (&types)[N],NvFlowResource (&resources)[N],
                  NvFlowUint3 groups,const char* name){
        auto& api=flow_.Interface();
        auto* ctx=flow_.Context();
        if(!pipeline){
            NvFlowBindingDesc bindings[N]{};
            for(unsigned i=0;i<N;++i){bindings[i].type=types[i];bindings[i].bindingDesc.vulkan={i,1,0};}
            NvFlowComputePipelineDesc desc{};
            desc.bindingDescs=bindings;desc.numBindingDescs=N;desc.bytecode={code,Bytes};
            pipeline=api.createComputePipeline(ctx,&desc);
            if(!pipeline)throw std::runtime_error("Flow exchange pipeline creation failed");
        }
        NvFlowDescriptorWrite writes[N]{};
        for(unsigned i=0;i<N;++i){writes[i].type=types[i];writes[i].write.vulkan={i,0,0};}
        NvFlowPassComputeParams pass{};
        pass.pipeline=pipeline;pass.gridDim=groups;
        pass.descriptorWrites=writes;pass.numDescriptorWrites=N;pass.resources=resources;pass.debugLabel=name;
        api.addPassCompute(ctx,&pass);
    }
public:
    FlowRigidFeedback rigid;
    FlowMeshFeedback mesh;
    explicit FlowExchange(FlowContext& flow):flow_(flow),rigid(flow),mesh(flow){}
    ~FlowExchange(){
        auto& api=flow_.Interface();auto* ctx=flow_.Context();
        for(auto& slot:uploads_){
            if(slot.constants)api.destroyBuffer(ctx,slot.constants);
            if(slot.layers)api.destroyBuffer(ctx,slot.layers);
        }
        if(gather_)api.destroyComputePipeline(ctx,gather_);
        if(apply_)api.destroyComputePipeline(ctx,apply_);
        if(sampler_)api.destroySampler(ctx,sampler_);
    }
    // Reject only domains separated by more than a full sparse brick. The
    // padded bounds include interpolation and the adjacent-face stencil.
    static bool mayInteract(const NvFlowSparseParams& grid){
        if(grid.layerCount<2)return false;
        if(grid.layerCount>32)return true; // Avoid quadratic work on large scenes.
        const auto separated=[](int lo,float step,int hi,float other){
            return (double(lo)-1.)*step>(double(hi)+2.)*other;
        };
        const auto outside=[&](const auto& a,const auto& b){
            return separated(a.locationMin.x,a.blockSizeWorld.x,b.locationMax.x,b.blockSizeWorld.x)||
                   separated(a.locationMin.y,a.blockSizeWorld.y,b.locationMax.y,b.blockSizeWorld.y)||
                   separated(a.locationMin.z,a.blockSizeWorld.z,b.locationMax.z,b.blockSizeWorld.z);
        };
        for(NvFlowUint i=0;i<grid.layerCount;++i){
            const auto& a=grid.layers[i];if(!a.numLocations)continue;
            for(NvFlowUint j=0;j<i;++j){
                const auto& b=grid.layers[j];
                if(b.numLocations&&!outside(a,b)&&!outside(b,a))return true;
            }
        }
        return false;
    }
    void run(const NvFlowGridRenderData& data){
        const auto& s=data.sparseParams;
        mesh.observe(s);
        if(!s.layerCount||(s.layerCount<2&&!rigid.active()&&!mesh.active())||s.levelCount<2||!s.levels[1].numLocations||
           !data.velocityTexture||!data.densityTexture||!data.sparseBuffer)return;
        // All layers use the same Flow clock. Render frames may contain zero steps.
        const float dt=s.layers[0].deltaTime;
        if(!(dt>0))return;
        const bool exchange=mayInteract(s);
        if(!exchange&&!rigid.active()&&!mesh.active())return;
        // Flow stores density on the fine level and velocity on the coarse level.
        auto& api=flow_.Interface();auto* ctx=flow_.Context();
        const auto& vel=s.levels[1];
        const Params p{vel,s.levels[0],s.layerCount,1.f-std::exp(-36.f*dt),{mesh.boundaryBegin(),mesh.boundaryEnd()}};
        const auto completed=api.getLastFrameCompleted(ctx);
        auto it=std::find_if(uploads_.begin(),uploads_.end(),[&](const auto& u){return u.frame<=completed;});
        auto& slot=it==uploads_.end()?uploads_.emplace_back():*it;
        NvFlowBufferDesc desc{};
        if(!slot.constants){
            desc.usageFlags=eNvFlowBufferUsage_constantBuffer;desc.sizeInBytes=sizeof(p);
            slot.constants=api.createBuffer(ctx,eNvFlowMemoryType_upload,&desc);
        }
        if(!slot.layers||slot.capacity<s.layerCount){
            if(slot.layers)api.destroyBuffer(ctx,slot.layers);
            slot.capacity=std::max(4u,s.layerCount);
            desc.usageFlags=eNvFlowBufferUsage_structuredBuffer;desc.structureStride=sizeof(*s.layers);
            desc.sizeInBytes=sizeof(*s.layers)*slot.capacity;
            slot.layers=api.createBuffer(ctx,eNvFlowMemoryType_upload,&desc);
        }
        auto upload=[&](NvFlowBuffer* buffer,const void* src,size_t bytes){
            void* dst=buffer?api.mapBuffer(ctx,buffer):nullptr;
            if(!dst)throw std::runtime_error("Flow exchange upload failed");
            std::memcpy(dst,src,bytes);api.unmapBuffer(ctx,buffer);
            return api.registerBufferAsTransient(ctx,buffer);
        };
        auto* constants=upload(slot.constants,&p,sizeof(p));
        auto* layers=upload(slot.layers,s.layers,s.layerCount*sizeof(*s.layers));
        slot.frame=api.getCurrentFrame(ctx);
        if(!sampler_){
            NvFlowSamplerDesc d{eNvFlowSamplerAddressMode_clamp,eNvFlowSamplerAddressMode_clamp,
                eNvFlowSamplerAddressMode_clamp,eNvFlowSamplerFilterMode_linear};
            sampler_=api.createSampler(ctx,&d);
            if(!sampler_)throw std::runtime_error("Flow exchange sampler creation failed");
        }
        NvFlowResource common[8]{};
        common[0].bufferTransient=constants;common[1].bufferTransient=data.sparseBuffer;
        common[2].textureTransient=data.velocityTexture;common[3].textureTransient=data.densityTexture;
        common[4].bufferTransient=layers;common[6].sampler=sampler_;
        if(exchange){
            const NvFlowUint3 groups{(vel.threadsPerBlock+127)/128,vel.numLocations,1};
            desc.usageFlags=eNvFlowBufferUsage_structuredBuffer|eNvFlowBufferUsage_rwStructuredBuffer;
            desc.structureStride=sizeof(NvFlowFloat4);
            desc.sizeInBytes=sizeof(NvFlowFloat4)*vel.threadsPerBlock*vel.numLocations;
            auto* scratch=api.getBufferTransient(ctx,&desc);
            if(!scratch)throw std::runtime_error("Flow exchange scratch allocation failed");
            const NvFlowDescriptorType inputs[]={eNvFlowDescriptorType_constantBuffer,eNvFlowDescriptorType_structuredBuffer,
                eNvFlowDescriptorType_texture,eNvFlowDescriptorType_texture,eNvFlowDescriptorType_structuredBuffer,
                eNvFlowDescriptorType_rwStructuredBuffer,eNvFlowDescriptorType_sampler};
            NvFlowResource read[7]{};
            std::copy_n(common,7,read);read[5].bufferTransient=scratch;
            dispatch(gather_,FlowExchangeGather,inputs,read,groups,"Flow inter-layer velocity gather");
            const NvFlowDescriptorType outputs[]={eNvFlowDescriptorType_constantBuffer,eNvFlowDescriptorType_structuredBuffer,
                eNvFlowDescriptorType_structuredBuffer,eNvFlowDescriptorType_rwTexture};
            NvFlowResource write[4]{};
            write[0]=read[0];write[1]=read[1];write[2]=read[5];write[3]=read[2];
            dispatch(apply_,FlowExchangeApply,outputs,write,groups,"Flow inter-layer velocity commit");
        }
        mesh.submit(vel,common,[&](auto& pipe,const auto& code,const auto& types,auto& bindings,NvFlowUint3 dim){
            dispatch(pipe,code,types,bindings,dim,"Flow deformable pressure and lift");
        });
        rigid.submit(s,common,[&](auto& pipe,const auto& code,const auto& types,auto& bindings,NvFlowUint3 dim){
            dispatch(pipe,code,types,bindings,dim,"Flow rigid surface pressure");
        });
    }
};
}
