#include "Rendering/RayTracing/RayNrdDenoiser.h"
#include <NRD.h>
#include <glm/gtc/type_ptr.hpp>
#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <vector>

namespace engine {
namespace {
void check(VkResult result){if(result!=VK_SUCCESS)throw std::runtime_error("NRD Vulkan error "+std::to_string(result));}
void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
VkFormat format(nrd::Format f){
    static constexpr VkFormat formats[]={
        VK_FORMAT_R8_UNORM,VK_FORMAT_R8_SNORM,VK_FORMAT_R8_UINT,VK_FORMAT_R8_SINT,
        VK_FORMAT_R8G8_UNORM,VK_FORMAT_R8G8_SNORM,VK_FORMAT_R8G8_UINT,VK_FORMAT_R8G8_SINT,
        VK_FORMAT_R8G8B8A8_UNORM,VK_FORMAT_R8G8B8A8_SNORM,VK_FORMAT_R8G8B8A8_UINT,VK_FORMAT_R8G8B8A8_SINT,VK_FORMAT_R8G8B8A8_SRGB,
        VK_FORMAT_R16_UNORM,VK_FORMAT_R16_SNORM,VK_FORMAT_R16_UINT,VK_FORMAT_R16_SINT,VK_FORMAT_R16_SFLOAT,
        VK_FORMAT_R16G16_UNORM,VK_FORMAT_R16G16_SNORM,VK_FORMAT_R16G16_UINT,VK_FORMAT_R16G16_SINT,VK_FORMAT_R16G16_SFLOAT,
        VK_FORMAT_R16G16B16A16_UNORM,VK_FORMAT_R16G16B16A16_SNORM,VK_FORMAT_R16G16B16A16_UINT,VK_FORMAT_R16G16B16A16_SINT,VK_FORMAT_R16G16B16A16_SFLOAT,
        VK_FORMAT_R32_UINT,VK_FORMAT_R32_SINT,VK_FORMAT_R32_SFLOAT,
        VK_FORMAT_R32G32_UINT,VK_FORMAT_R32G32_SINT,VK_FORMAT_R32G32_SFLOAT,
        VK_FORMAT_R32G32B32_UINT,VK_FORMAT_R32G32B32_SINT,VK_FORMAT_R32G32B32_SFLOAT,
        VK_FORMAT_R32G32B32A32_UINT,VK_FORMAT_R32G32B32A32_SINT,VK_FORMAT_R32G32B32A32_SFLOAT,
        VK_FORMAT_A2B10G10R10_UNORM_PACK32,VK_FORMAT_A2B10G10R10_UINT_PACK32,VK_FORMAT_B10G11R11_UFLOAT_PACK32,VK_FORMAT_E5B9G9R9_UFLOAT_PACK32
    };
    static_assert(std::size(formats)==size_t(nrd::Format::MAX_NUM));
    return formats[size_t(f)];
}
struct Image {VkImage image{};VkDeviceMemory memory{};VkImageView view{};bool initialized=false;};
struct Buffer {VkBuffer buffer{};VkDeviceMemory memory{};void* mapped{};VkDeviceSize size{};};
struct Pipeline {VkDescriptorSetLayout descriptors{};VkPipelineLayout layout{};VkPipeline pipeline{};};
struct alignas(16) Prepare {glm::mat4 view,previousVP;glm::vec4 eye,previousEye;glm::ivec4 dimensions;glm::vec4 options;};
constexpr uint32_t maxDispatches=128;
}

struct RayNrdDenoiser::Impl {
    VkPhysicalDevice physical{};VkDevice device{};uint32_t width{},height{},frameIndex{};bool specular=false,transmission=false;
    nrd::Instance* instance{};VkDescriptorSetLayout commonLayout{};VkDescriptorPool pool{};
    std::array<VkSampler,2> samplers{};
    std::vector<Image> permanent,transient;
    Image signal,normal,depth,motion,confidence,output,dummy;
    std::vector<Pipeline> pipelines;Pipeline prepare,resolve;
    Buffer constants,records;VkDeviceSize stride{};
    glm::mat4 previousView{1},previousProjection{1};glm::vec2 previousJitter{0};bool reset=true;

    ~Impl(){
        for(auto& p:pipelines)destroy(p);destroy(prepare);destroy(resolve);
        if(pool)vkDestroyDescriptorPool(device,pool,nullptr);
        if(commonLayout)vkDestroyDescriptorSetLayout(device,commonLayout,nullptr);
        destroy(constants);destroy(records);
        for(auto& image:permanent)destroy(image);for(auto& image:transient)destroy(image);
        for(auto* image:{&signal,&normal,&depth,&motion,&confidence,&output,&dummy})destroy(*image);
        for(auto sampler:samplers)if(sampler)vkDestroySampler(device,sampler,nullptr);
        if(instance)nrd::DestroyInstance(*instance);
    }
    uint32_t memoryType(uint32_t bits,VkMemoryPropertyFlags flags){
        VkPhysicalDeviceMemoryProperties props{};vkGetPhysicalDeviceMemoryProperties(physical,&props);
        for(uint32_t i=0;i<props.memoryTypeCount;++i)if((bits&(1u<<i))&&(props.memoryTypes[i].propertyFlags&flags)==flags)return i;
        throw std::runtime_error("NRD memory type unavailable");
    }
    void destroy(Image& image){if(image.view)vkDestroyImageView(device,image.view,nullptr);if(image.image)vkDestroyImage(device,image.image,nullptr);if(image.memory)vkFreeMemory(device,image.memory,nullptr);image={};}
    void destroy(Buffer& buffer){if(buffer.mapped)vkUnmapMemory(device,buffer.memory);if(buffer.buffer)vkDestroyBuffer(device,buffer.buffer,nullptr);if(buffer.memory)vkFreeMemory(device,buffer.memory,nullptr);buffer={};}
    void destroy(Pipeline& pipeline){if(pipeline.pipeline)vkDestroyPipeline(device,pipeline.pipeline,nullptr);if(pipeline.layout)vkDestroyPipelineLayout(device,pipeline.layout,nullptr);if(pipeline.descriptors)vkDestroyDescriptorSetLayout(device,pipeline.descriptors,nullptr);pipeline={};}
    void create(Image& image,VkFormat f,uint32_t divisor=1){
        VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};info.imageType=VK_IMAGE_TYPE_2D;info.format=f;
        info.extent={(width+divisor-1)/divisor,(height+divisor-1)/divisor,1};info.mipLevels=info.arrayLayers=1;info.samples=VK_SAMPLE_COUNT_1_BIT;
        info.usage=VK_IMAGE_USAGE_STORAGE_BIT|VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        check(vkCreateImage(device,&info,nullptr,&image.image));VkMemoryRequirements requirements;vkGetImageMemoryRequirements(device,image.image,&requirements);
        VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};allocation.allocationSize=requirements.size;allocation.memoryTypeIndex=memoryType(requirements.memoryTypeBits,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        check(vkAllocateMemory(device,&allocation,nullptr,&image.memory));check(vkBindImageMemory(device,image.image,image.memory,0));
        VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};view.image=image.image;view.viewType=VK_IMAGE_VIEW_TYPE_2D;view.format=f;view.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};check(vkCreateImageView(device,&view,nullptr,&image.view));
    }
    void create(Buffer& buffer,VkDeviceSize bytes,VkBufferUsageFlags usage){
        VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};info.size=bytes;info.usage=usage;check(vkCreateBuffer(device,&info,nullptr,&buffer.buffer));
        VkMemoryRequirements requirements;vkGetBufferMemoryRequirements(device,buffer.buffer,&requirements);
        VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};allocation.allocationSize=requirements.size;allocation.memoryTypeIndex=memoryType(requirements.memoryTypeBits,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        check(vkAllocateMemory(device,&allocation,nullptr,&buffer.memory));check(vkBindBufferMemory(device,buffer.buffer,buffer.memory,0));check(vkMapMemory(device,buffer.memory,0,bytes,0,&buffer.mapped));buffer.size=bytes;
    }
    void create(Pipeline& pipeline,std::span<const VkDescriptorSetLayoutBinding> bindings,const void* code,size_t bytes,const char* entry,bool common){
        VkDescriptorSetLayoutCreateInfo descriptors{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};descriptors.bindingCount=uint32_t(bindings.size());descriptors.pBindings=bindings.data();check(vkCreateDescriptorSetLayout(device,&descriptors,nullptr,&pipeline.descriptors));
        VkDescriptorSetLayout layouts[]={pipeline.descriptors,commonLayout};VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};layout.setLayoutCount=common?2u:1u;layout.pSetLayouts=layouts;check(vkCreatePipelineLayout(device,&layout,nullptr,&pipeline.layout));
        VkShaderModuleCreateInfo shader{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};shader.codeSize=bytes;shader.pCode=static_cast<const uint32_t*>(code);VkShaderModule module{};check(vkCreateShaderModule(device,&shader,nullptr,&module));
        VkComputePipelineCreateInfo info{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};info.layout=pipeline.layout;info.stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};info.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;info.stage.module=module;info.stage.pName=entry;
        auto result=vkCreateComputePipelines(device,VK_NULL_HANDLE,1,&info,nullptr,&pipeline.pipeline);vkDestroyShaderModule(device,module,nullptr);check(result);
    }
    void adapter(Pipeline& pipeline,const std::filesystem::path& path,std::span<const VkDescriptorType> types){
        std::ifstream file(path,std::ios::binary|std::ios::ate);require(bool(file),"NRD adapter shader missing");auto bytes=size_t(file.tellg());require(bytes>0&&bytes%4==0,"Invalid NRD adapter shader");std::vector<uint32_t> code(bytes/4);file.seekg(0);file.read(reinterpret_cast<char*>(code.data()),bytes);require(bool(file),"Cannot read NRD adapter shader");
        std::vector<VkDescriptorSetLayoutBinding> bindings;for(uint32_t i=0;i<types.size();++i)bindings.push_back({i,types[i],1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr});create(pipeline,bindings,code.data(),bytes,"main",false);
    }
    void initialize(const std::filesystem::path& shaderRoot){
        require(width>0&&height>0&&width<=65535&&height<=65535,"NRD viewport outside supported range");
        const auto& library=*nrd::GetLibraryDesc();require(library.normalEncoding==nrd::NormalEncoding::RGBA16_SNORM&&library.roughnessEncoding==nrd::RoughnessEncoding::LINEAR,"NRD shader encoding mismatch");
        nrd::DenoiserDesc denoiser{0,specular?nrd::Denoiser::REBLUR_SPECULAR:nrd::Denoiser::REBLUR_DIFFUSE};nrd::InstanceCreationDesc creation{};creation.denoisers=&denoiser;creation.denoisersNum=1;
        require(nrd::CreateInstance(creation,instance)==nrd::Result::SUCCESS,"Cannot create NRD REBLUR_DIFFUSE");const auto& desc=*nrd::GetInstanceDesc(*instance);const auto& offsets=library.spirvBindingOffsets;
        require(desc.resourcesSpaceIndex==0&&desc.constantBufferAndSamplersSpaceIndex==1&&desc.samplersNum==2,"Unexpected NRD resource layout");
        std::vector<VkDescriptorSetLayoutBinding> common;
        common.push_back({offsets.constantBufferOffset+desc.constantBufferRegisterIndex,VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr});
        for(uint32_t i=0;i<2;++i){VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};sampler.magFilter=sampler.minFilter=i==0?VK_FILTER_NEAREST:VK_FILTER_LINEAR;sampler.mipmapMode=VK_SAMPLER_MIPMAP_MODE_NEAREST;sampler.addressModeU=sampler.addressModeV=sampler.addressModeW=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;check(vkCreateSampler(device,&sampler,nullptr,&samplers[i]));common.push_back({offsets.samplerOffset+desc.samplersBaseRegisterIndex+i,VK_DESCRIPTOR_TYPE_SAMPLER,1,VK_SHADER_STAGE_COMPUTE_BIT,&samplers[i]});}
        VkDescriptorSetLayoutCreateInfo layout{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};layout.bindingCount=uint32_t(common.size());layout.pBindings=common.data();check(vkCreateDescriptorSetLayout(device,&layout,nullptr,&commonLayout));
        pipelines.resize(desc.pipelinesNum);
        for(uint32_t i=0;i<desc.pipelinesNum;++i){const auto& source=desc.pipelines[i];std::vector<VkDescriptorSetLayoutBinding> bindings;for(uint32_t j=0;j<source.resourceRangesNum;++j){const auto& range=source.resourceRanges[j];bool storage=range.descriptorType==nrd::DescriptorType::STORAGE_TEXTURE;uint32_t start=desc.resourcesBaseRegisterIndex+(storage?offsets.storageTextureAndBufferOffset:offsets.textureOffset);for(uint32_t k=0;k<range.descriptorsNum;++k)bindings.push_back({start+k,storage?VK_DESCRIPTOR_TYPE_STORAGE_IMAGE:VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr});}require(source.computeShaderSPIRV.bytecode!=nullptr,"NRD Vulkan shaders missing");create(pipelines[i],bindings,source.computeShaderSPIRV.bytecode,size_t(source.computeShaderSPIRV.size),desc.shaderEntryPoint,true);}
        permanent.resize(desc.permanentPoolSize);transient.resize(desc.transientPoolSize);
        for(uint32_t i=0;i<permanent.size();++i)create(permanent[i],format(desc.permanentPool[i].format),desc.permanentPool[i].downsampleFactor);
        for(uint32_t i=0;i<transient.size();++i)create(transient[i],format(desc.transientPool[i].format),desc.transientPool[i].downsampleFactor);
        for(auto* image:{&signal,&normal,&motion,&output,&dummy})create(*image,VK_FORMAT_R16G16B16A16_SFLOAT);
        create(depth,VK_FORMAT_R32_SFLOAT);create(confidence,VK_FORMAT_R16_SFLOAT);
        constexpr auto storage=VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
        const VkDescriptorType prepTypes[]={storage,storage,storage,storage,storage,storage,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER};
        const VkDescriptorType resolveTypes[]={VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,storage,VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER};
        adapter(prepare,shaderRoot/"RayTracing/Compiled/Denoise/RayNrdPrepare.spv",prepTypes);adapter(resolve,shaderRoot/"RayTracing/Compiled/Denoise/RayNrdResolve.spv",resolveTypes);
        VkPhysicalDeviceProperties properties;vkGetPhysicalDeviceProperties(physical,&properties);auto alignment=std::max<VkDeviceSize>(16,properties.limits.minUniformBufferOffsetAlignment);stride=(std::max<VkDeviceSize>(sizeof(Prepare),desc.constantBufferMaxDataSize)+alignment-1)/alignment*alignment;
        create(constants,stride*(maxDispatches+1),VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);create(records,16,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
        VkDescriptorPoolSize sizes[]={{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,4096},{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,2048},{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,256},{VK_DESCRIPTOR_TYPE_SAMPLER,256},{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,4},{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,4}};
        VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};poolInfo.maxSets=maxDispatches*2+4;poolInfo.poolSizeCount=uint32_t(std::size(sizes));poolInfo.pPoolSizes=sizes;check(vkCreateDescriptorPool(device,&poolInfo,nullptr,&pool));
        configure(false);
    }
    void configure(bool moving){
        nrd::ReblurSettings settings{};settings.enableAntiFirefly=true;
        // Retain a few compatible frames while light footprints move, but avoid
        // the long static stabilization history following the old illumination.
        settings.maxAccumulatedFrameNum=moving?3:(specular?24:30);
        settings.maxFastAccumulatedFrameNum=moving?1:(specular?4:6);
        settings.maxStabilizedFrameNum=moving?1:(specular?24:30);
        settings.historyFixFrameNum=moving?0:3;
        settings.antilagSettings.luminanceSigmaScale=moving?1.f:2.f;
        settings.antilagSettings.luminanceSensitivity=moving?1.f:3.f;
        settings.fastHistoryClampingSigmaScale=moving?1.5f:2.f;
        settings.historyFixBasePixelStride=8;settings.historyFixAlternatePixelStride=8;
        settings.diffusePrepassBlurRadius=24.f;settings.specularPrepassBlurRadius=40.f;
        settings.maxBlurRadius=specular?30.f:24.f;
        if(transmission){
            // Refraction has a separate radiance history. Keep a compact spatial
            // footprint so transmitted object edges and text stay sharp.
            settings.maxAccumulatedFrameNum=moving?3:16;settings.maxFastAccumulatedFrameNum=moving?1:4;
            settings.maxStabilizedFrameNum=moving?1:8;settings.historyFixFrameNum=0;
            settings.specularPrepassBlurRadius=2.f;settings.maxBlurRadius=2.f;
        }
        settings.responsiveAccumulationSettings.roughnessThreshold=specular?.15f:0.f;require(nrd::SetDenoiserSettings(*instance,0,&settings)==nrd::Result::SUCCESS,"NRD settings rejected");
    }
    VkDescriptorSet allocate(VkDescriptorSetLayout layout){VkDescriptorSetAllocateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};info.descriptorPool=pool;info.descriptorSetCount=1;info.pSetLayouts=&layout;VkDescriptorSet set{};check(vkAllocateDescriptorSets(device,&info,&set));return set;}
    void image(VkDescriptorSet set,uint32_t binding,VkDescriptorType type,VkImageView view){VkDescriptorImageInfo info{type==VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER?samplers[0]:VK_NULL_HANDLE,view,VK_IMAGE_LAYOUT_GENERAL};VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};write.dstSet=set;write.dstBinding=binding;write.descriptorType=type;write.descriptorCount=1;write.pImageInfo=&info;vkUpdateDescriptorSets(device,1,&write,0,nullptr);}
    void buffer(VkDescriptorSet set,uint32_t binding,VkDescriptorType type,const Buffer& source,VkDeviceSize offset=0,VkDeviceSize bytes=VK_WHOLE_SIZE){VkDescriptorBufferInfo info{source.buffer,offset,bytes};VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};write.dstSet=set;write.dstBinding=binding;write.descriptorType=type;write.descriptorCount=1;write.pBufferInfo=&info;vkUpdateDescriptorSets(device,1,&write,0,nullptr);}
    void constant(VkDescriptorSet set,uint32_t binding,uint32_t index,const void* data,size_t bytes){require(bytes<=stride,"NRD constant overflow");std::memcpy(static_cast<char*>(constants.mapped)+index*stride,data,bytes);buffer(set,binding,VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,constants,index*stride,stride);}
    Image& resource(const nrd::ResourceDesc& r){switch(r.type){case nrd::ResourceType::PERMANENT_POOL:return permanent.at(r.indexInPool);case nrd::ResourceType::TRANSIENT_POOL:return transient.at(r.indexInPool);case nrd::ResourceType::IN_SPEC_RADIANCE_HITDIST:case nrd::ResourceType::IN_DIFF_RADIANCE_HITDIST:return signal;case nrd::ResourceType::IN_NORMAL_ROUGHNESS:return normal;case nrd::ResourceType::IN_VIEWZ:return depth;case nrd::ResourceType::IN_MV:return motion;case nrd::ResourceType::IN_SPEC_CONFIDENCE:case nrd::ResourceType::IN_DIFF_CONFIDENCE:return confidence;case nrd::ResourceType::OUT_SPEC_RADIANCE_HITDIST:case nrd::ResourceType::OUT_DIFF_RADIANCE_HITDIST:return output;default:return dummy;}}
    void barrier(VkCommandBuffer command){VkMemoryBarrier memory{VK_STRUCTURE_TYPE_MEMORY_BARRIER};memory.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT|VK_ACCESS_TRANSFER_WRITE_BIT;memory.dstAccessMask=VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT|VK_ACCESS_TRANSFER_WRITE_BIT;vkCmdPipelineBarrier(command,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_TRANSFER_BIT,0,1,&memory,0,nullptr,0,nullptr);}
    void initializeImage(VkCommandBuffer command,Image& image){if(image.initialized)return;VkImageMemoryBarrier transition{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};transition.oldLayout=VK_IMAGE_LAYOUT_UNDEFINED;transition.newLayout=VK_IMAGE_LAYOUT_GENERAL;transition.dstAccessMask=VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT|VK_ACCESS_TRANSFER_WRITE_BIT;transition.srcQueueFamilyIndex=transition.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;transition.image=image.image;transition.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};vkCmdPipelineBarrier(command,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,nullptr,0,nullptr,1,&transition);image.initialized=true;}
    void record(VkCommandBuffer command,VkImageView shared,const Frame& frame,std::span<const glm::vec4> motions){
        configure(frame.lightingMoving||(transmission&&frame.geometryMoving));
        require(frame.width==width&&frame.height==height,"NRD viewport mismatch");check(vkResetDescriptorPool(device,pool,0));
        VkDeviceSize bytes=std::max<VkDeviceSize>(16,motions.size_bytes());if(records.size<bytes){destroy(records);create(records,bytes,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);}if(motions.empty())std::memset(records.mapped,0,16);else std::memcpy(records.mapped,motions.data(),motions.size_bytes());
        // Convert OpenGL's -1..1 clip depth to NRD's D3D-style 0..1 depth.
        glm::mat4 projection=frame.projection;for(int column=0;column<4;++column)projection[column][2]=.5f*(frame.projection[column][2]+frame.projection[column][3]);
        nrd::CommonSettings common{};std::memcpy(common.viewToClipMatrix,glm::value_ptr(projection),64);std::memcpy(common.worldToViewMatrix,glm::value_ptr(frame.view),64);
        bool cut=false;
        if(!reset){auto current=glm::inverse(frame.view),previous=glm::inverse(previousView);cut=glm::distance(glm::vec3(current[3]),glm::vec3(previous[3]))>5.f||glm::dot(glm::vec3(current[2]),glm::vec3(previous[2]))<.5f||std::abs(projection[1][1]-previousProjection[1][1])>.01f;}
        bool restart=reset||frame.reset||cut;std::memcpy(common.viewToClipMatrixPrev,glm::value_ptr(restart?projection:previousProjection),64);std::memcpy(common.worldToViewMatrixPrev,glm::value_ptr(restart?frame.view:previousView),64);
        for(int i=0;i<2;++i){common.resourceSize[i]=common.resourceSizePrev[i]=common.rectSize[i]=common.rectSizePrev[i]=uint16_t(i?height:width);}
        common.cameraJitter[0]=frame.jitterPixels.x;common.cameraJitter[1]=-frame.jitterPixels.y;
        common.cameraJitterPrev[0]=restart?common.cameraJitter[0]:previousJitter.x;common.cameraJitterPrev[1]=restart?common.cameraJitter[1]:previousJitter.y;
        common.disocclusionThreshold=.015f;common.denoisingRange=100000.f;
        common.isMotionVectorInWorldSpace=true;common.motionVectorScale[2]=1;common.isHistoryConfidenceAvailable=true;common.frameIndex=frameIndex;common.accumulationMode=restart?nrd::AccumulationMode::CLEAR_AND_RESTART:nrd::AccumulationMode::CONTINUE;
        require(nrd::SetCommonSettings(*instance,common)==nrd::Result::SUCCESS,"NRD common settings rejected");const nrd::Identifier id=0;const nrd::DispatchDesc* dispatches=nullptr;uint32_t count=0;
        require(nrd::GetComputeDispatches(*instance,&id,1,dispatches,count)==nrd::Result::SUCCESS&&count<maxDispatches,"NRD dispatch generation failed");
        for(auto& texture:permanent)initializeImage(command,texture);for(auto& texture:transient)initializeImage(command,texture);for(auto* texture:{&signal,&normal,&depth,&motion,&confidence,&output,&dummy})initializeImage(command,*texture);
        VkClearColorValue zero{};VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};vkCmdClearColorImage(command,output.image,VK_IMAGE_LAYOUT_GENERAL,&zero,1,&range);vkCmdClearColorImage(command,dummy.image,VK_IMAGE_LAYOUT_GENERAL,&zero,1,&range);barrier(command);
        Prepare parameters{frame.view,(restart?projection:previousProjection)*(restart?frame.view:previousView),glm::inverse(frame.view)[3],glm::inverse(restart?frame.view:previousView)[3],glm::ivec4(width,height,frame.bank,frame.motionCount?frame.motionCount:motions.size()/5),glm::vec4(transmission?2.f:specular?1.f:0.f,float(frame.motionLayer),restart?0.f:1.f,float(!specular&&frame.diffuseFallbackOnly))};
        auto set=allocate(prepare.descriptors);image(set,0,VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,shared);const Image* inputs[]={&signal,&normal,&depth,&motion,&confidence};for(uint32_t i=0;i<5;++i)image(set,i+1,VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,inputs[i]->view);buffer(set,6,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,records);constant(set,7,0,&parameters,sizeof(parameters));
        vkCmdBindPipeline(command,VK_PIPELINE_BIND_POINT_COMPUTE,prepare.pipeline);vkCmdBindDescriptorSets(command,VK_PIPELINE_BIND_POINT_COMPUTE,prepare.layout,0,1,&set,0,nullptr);vkCmdDispatch(command,(width+7)/8,(height+7)/8,1);barrier(command);
        const auto& desc=*nrd::GetInstanceDesc(*instance);const auto& offsets=nrd::GetLibraryDesc()->spirvBindingOffsets;
        for(uint32_t i=0;i<count;++i){const auto& dispatch=dispatches[i];auto& pipeline=pipelines.at(dispatch.pipelineIndex);VkDescriptorSet sets[]={allocate(pipeline.descriptors),allocate(commonLayout)};uint32_t textureIndex=0,storageIndex=0;
            for(uint32_t j=0;j<dispatch.resourcesNum;++j){const auto& r=dispatch.resources[j];bool storage=r.descriptorType==nrd::DescriptorType::STORAGE_TEXTURE;uint32_t binding=desc.resourcesBaseRegisterIndex+(storage?offsets.storageTextureAndBufferOffset+storageIndex++:offsets.textureOffset+textureIndex++);image(sets[0],binding,storage?VK_DESCRIPTOR_TYPE_STORAGE_IMAGE:VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,resource(r).view);}
            if(dispatch.constantBufferDataSize)constant(sets[1],offsets.constantBufferOffset+desc.constantBufferRegisterIndex,i+1,dispatch.constantBufferData,dispatch.constantBufferDataSize);
            vkCmdBindPipeline(command,VK_PIPELINE_BIND_POINT_COMPUTE,pipeline.pipeline);vkCmdBindDescriptorSets(command,VK_PIPELINE_BIND_POINT_COMPUTE,pipeline.layout,0,2,sets,0,nullptr);vkCmdDispatch(command,dispatch.gridWidth,dispatch.gridHeight,1);barrier(command);
        }
        set=allocate(resolve.descriptors);image(set,0,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,output.view);image(set,1,VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,shared);constant(set,2,0,&parameters,sizeof(parameters));vkCmdBindPipeline(command,VK_PIPELINE_BIND_POINT_COMPUTE,resolve.pipeline);vkCmdBindDescriptorSets(command,VK_PIPELINE_BIND_POINT_COMPUTE,resolve.layout,0,1,&set,0,nullptr);vkCmdDispatch(command,(width+7)/8,(height+7)/8,1);barrier(command);
        previousView=frame.view;previousProjection=projection;previousJitter={common.cameraJitter[0],common.cameraJitter[1]};++frameIndex;reset=false;
    }
};
RayNrdDenoiser::RayNrdDenoiser(VkPhysicalDevice physical,VkDevice device,const std::filesystem::path& shaderRoot,uint32_t width,uint32_t height,Signal signal):impl_(std::make_unique<Impl>()){
    impl_->physical=physical;impl_->device=device;impl_->width=width;impl_->height=height;impl_->transmission=signal==Signal::Transmission;impl_->specular=signal!=Signal::Diffuse;impl_->initialize(shaderRoot);
}
RayNrdDenoiser::~RayNrdDenoiser()=default;
void RayNrdDenoiser::record(VkCommandBuffer command,VkImageView surfaces,const Frame& frame,std::span<const glm::vec4> motion){impl_->record(command,surfaces,frame,motion);}
void RayNrdDenoiser::resetHistory(){impl_->reset=true;}
}
