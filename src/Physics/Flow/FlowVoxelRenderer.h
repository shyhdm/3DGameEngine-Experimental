#pragma once
#include "FlowContext.h"
#include <Flow/NvFlowMath.h>
#include "Gpu/FlowVoxelCS_vulkan.hlsl.h"
#include <vector>
#include <array>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace engine::gas {
class FlowVoxelRenderer
{
public:
    struct Volume {
        NvFlowFloat4 sunTime;
        NvFlowFloat4 ramp[6];
        float knots[2][4];
        NvFlowFloat4 sunColor,source;
    };
    explicit FlowVoxelRenderer(FlowContext& flow) : flow_(flow) {}
    ~FlowVoxelRenderer()
    {
        ReleaseResources();
    }
    void ReleaseResources() noexcept
    {
        if (constants_.empty() && !pipeline_ && !sampler_) return;
        auto* context = flow_.Context();
        flow_.Loader().deviceInterface.waitIdle(flow_.DeviceQueue());
        for(auto& slot:constants_){
            flow_.Interface().destroyBuffer(context,slot.buffer);
            if(slot.layers)flow_.Interface().destroyBuffer(context,slot.layers);
        }
        if (pipeline_) flow_.Interface().destroyComputePipeline(context, pipeline_);
        if(sampler_)flow_.Interface().destroySampler(context,sampler_);
        sampler_=nullptr;
        constants_.clear();
        pipeline_ = nullptr;
    }
    FlowVoxelRenderer(const FlowVoxelRenderer&) = delete;
    FlowVoxelRenderer& operator=(const FlowVoxelRenderer&) = delete;

    void Begin(){layers_.clear();}
    void Append(const NvFlowGridRenderData& data,
        bool smokeMode, bool smooth, const std::array<std::array<float, 3>, 3>& smokeColors,
        float densityMax, float opacity, float volumeDensity, float brightness, int raySteps,const Volume& volume,int layerId)
    {
        if (!data.densityTexture || !data.sparseBuffer || !data.sparseParams.layerCount || !data.sparseParams.levelCount)
            return;
        const auto layerIndex=NvFlowSparseParams_layerToLayerParamIdx(&data.sparseParams,layerId,0);
        if(layerIndex>=data.sparseParams.layerCount)return;
        const auto& layer = data.sparseParams.layers[layerIndex];
        const auto& level = data.sparseParams.levels[0];
        if (!layer.numLocations || !level.numLocations) return;
        Layer params{};
        params.volume=volume;
        params.minimum = { (layer.locationMin.x - .5f) * layer.blockSizeWorld.x,
            (layer.locationMin.y - .5f) * layer.blockSizeWorld.y,(layer.locationMin.z - .5f) * layer.blockSizeWorld.z,0 };
        params.maximum = { (layer.locationMax.x + .5f) * layer.blockSizeWorld.x,
            (layer.locationMax.y + .5f) * layer.blockSizeWorld.y,(layer.locationMax.z + .5f) * layer.blockSizeWorld.z,0 };
        params.cellSize = { layer.blockSizeWorld.x / float(level.blockDimLessOne.x + 1),
            layer.blockSizeWorld.y / float(level.blockDimLessOne.y + 1),layer.blockSizeWorld.z / float(level.blockDimLessOne.z + 1),0 };
        params.viewport = { 0,0,static_cast<NvFlowUint>(layer.layerAndLevel),0 };
        params.viewport.w = (smokeMode?1u:0u)+(smooth?2u:0u);
        auto safe = [](float v, float fallback, float low, float high) {return std::clamp(std::isfinite(v) ? v : fallback, low, high); };
        for (size_t i = 0; i < 3; ++i) params.smokeColors[i] = { safe(smokeColors[i][0],.5f,0,1),safe(smokeColors[i][1],.5f,0,1),safe(smokeColors[i][2],.5f,0,1),0 };
        params.smokeControls = { safe(densityMax,2,.01f,10),safe(opacity,1,0,5) * safe(volumeDensity,6,.1f,10) * .2f,
            safe(brightness,.8f,0,20),float(std::clamp(raySteps,32,256)) };
        layers_.push_back(params);
    }
    NvFlowTextureTransient* Draw(const NvFlowGridRenderData& data,
        const NvFlowFloat4x4& view, const NvFlowFloat4x4& projection,
        NvFlowUint width, NvFlowUint height, NvFlowTextureTransient* depth, NvFlowTextureTransient* color,
        bool smooth){
        if(layers_.empty())return color;
        auto& api = flow_.Interface();
        auto* context = flow_.Context();
        const NvFlowDescriptorType types[] = { eNvFlowDescriptorType_constantBuffer,
            eNvFlowDescriptorType_structuredBuffer, eNvFlowDescriptorType_texture,
            eNvFlowDescriptorType_texture, eNvFlowDescriptorType_texture, eNvFlowDescriptorType_rwTexture, eNvFlowDescriptorType_sampler, eNvFlowDescriptorType_structuredBuffer };
        if (!pipeline_)
        {
            NvFlowBindingDesc bindings[8]{};
            for (unsigned i = 0; i < 8; ++i) { bindings[i].type = types[i]; bindings[i].bindingDesc.vulkan = { i,1,0 }; }
            NvFlowComputePipelineDesc desc{};
            desc.numBindingDescs = 8; desc.bindingDescs = bindings;
            desc.bytecode = { FlowVoxelCS_vulkan_hlsl,sizeof(FlowVoxelCS_vulkan_hlsl) };
            pipeline_ = api.createComputePipeline(context, &desc);
            if (!pipeline_) throw std::runtime_error("Flow GPU voxel pipeline creation failed");
        }
        if(!sampler_){
            NvFlowSamplerDesc d{eNvFlowSamplerAddressMode_clamp,eNvFlowSamplerAddressMode_clamp,
                eNvFlowSamplerAddressMode_clamp,eNvFlowSamplerFilterMode_linear};
            sampler_=api.createSampler(context,&d);
            if(!sampler_)throw std::runtime_error("Flow volume sampler creation failed");
        }
        Params params{};
        static_assert(sizeof(params.blueNoise)==sizeof(FlowBlueNoise));
        if(smooth) std::memcpy(params.blueNoise, FlowBlueNoise, sizeof(FlowBlueNoise));
        // Inline the common case in uniform storage. For larger batches
        // keep the full dynamically sized table at binding 7.
        const bool inlineMedia=layers_.size()<=2;
        if(inlineMedia)std::copy(layers_.begin(),layers_.end(),params.hot);
        params.viewport={width,height,NvFlowUint(layers_.size()),smooth?1u:0u};
        params.level=data.sparseParams.levels[0];
        params.viewInverse = NvFlowMath::matrixTranspose(NvFlowMath::matrixInverse(view));
        params.projectionInverse = NvFlowMath::matrixTranspose(NvFlowMath::matrixInverse(projection));
        const auto completed = api.getLastFrameCompleted(context);
        size_t index = 0;
        while (index<constants_.size() && constants_[index].frame>completed) ++index;
        if (index == constants_.size())
        {
            NvFlowBufferDesc desc{}; desc.usageFlags = eNvFlowBufferUsage_constantBuffer;
            desc.sizeInBytes = sizeof(Params); desc.structureStride = 0;
            auto* buffer = api.createBuffer(context, eNvFlowMemoryType_upload, &desc);
            if (!buffer) throw std::runtime_error("Flow voxel constants allocation failed");
            constants_.push_back({ buffer,0 });
        }
        auto& slot = constants_[index];
        void* mapped = api.mapBuffer(context, slot.buffer);
        if (!mapped) throw std::runtime_error("Flow voxel constants upload failed");
        std::memcpy(mapped, &params, sizeof(params)); api.unmapBuffer(context, slot.buffer);
        const size_t required=inlineMedia?1:layers_.size();
        if(slot.capacity<required){
            NvFlowBufferDesc upload{};
            upload.usageFlags=eNvFlowBufferUsage_structuredBuffer;
            upload.structureStride=sizeof(Layer);upload.sizeInBytes=sizeof(Layer)*required;
            auto* next=api.createBuffer(context,eNvFlowMemoryType_upload,&upload);
            if(!next)throw std::runtime_error("Flow layer allocation failed");
            if(slot.layers)api.destroyBuffer(context,slot.layers);
            slot.layers=next;slot.capacity=required;
        }
        if(!inlineMedia){
            mapped=api.mapBuffer(context,slot.layers);
            if(!mapped)throw std::runtime_error("Flow layer upload failed");
            std::memcpy(mapped,layers_.data(),sizeof(Layer)*layers_.size());
            api.unmapBuffer(context,slot.layers);
        }
        slot.frame = api.getCurrentFrame(context);
        NvFlowTextureDesc desc{}; desc.textureType = eNvFlowTextureType_2d;
        desc.usageFlags = eNvFlowTextureUsage_texture | eNvFlowTextureUsage_rwTexture | eNvFlowTextureUsage_textureCopySrc;
        desc.format = eNvFlowFormat_r32g32b32a32_float; desc.width = width; desc.height = height; desc.depth = 1; desc.mipLevels = 1;
        auto* output = api.getTextureTransient(context, &desc);
        NvFlowDescriptorWrite writes[8]{};
        for (unsigned i = 0; i < 8; ++i) { writes[i].type = types[i]; writes[i].write.vulkan = { i,0,0 }; }
        NvFlowResource resources[8]{};
        resources[0].bufferTransient = api.registerBufferAsTransient(context, slot.buffer);
        resources[1].bufferTransient = data.sparseBuffer;
        resources[2].textureTransient = data.densityTexture;
        resources[3].textureTransient = depth;
        resources[4].textureTransient = color;
        resources[5].textureTransient = output;
        resources[6].sampler=sampler_;
        resources[7].bufferTransient=api.registerBufferAsTransient(context,slot.layers);
        NvFlowPassComputeParams pass{}; pass.pipeline = pipeline_; pass.gridDim = { (width + 7) / 8,(height + 7) / 8,1 };
        pass.numDescriptorWrites = 8; pass.descriptorWrites = writes; pass.resources = resources; pass.debugLabel = "Flow unified volume and voxels";
        api.addPassCompute(context, &pass);
        return output;
    }
private:
    struct Layer {
        NvFlowFloat4 minimum,maximum,cellSize;
        NvFlowUint4 viewport;
        NvFlowFloat4 smokeColors[3],smokeControls;
        Volume volume;
    };
    struct Params
    {
        NvFlowFloat4x4 viewInverse, projectionInverse;
        NvFlowUint4 viewport;
        NvFlowSparseLevelParams level;
        NvFlowUint4 blueNoise[64];
        Layer hot[2];
    };
    static_assert(sizeof(Layer)==304 && offsetof(Params,hot)%16==0);
    std::vector<Layer> layers_;
    struct Constants { NvFlowBuffer* buffer; NvFlowUint64 frame; NvFlowBuffer* layers=nullptr;size_t capacity=0; };
    FlowContext& flow_;
    NvFlowSampler* sampler_=nullptr;
    NvFlowComputePipeline* pipeline_ = nullptr;
    std::vector<Constants> constants_;
};
} // namespace engine::gas
