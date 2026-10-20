#pragma once
#include "Rendering/ShaderAssets.h"
#ifndef VK_USE_PLATFORM_WIN32_KHR
#define VK_USE_PLATFORM_WIN32_KHR
#endif
#include "Rendering/OpenGL.h"
#include "Rendering/Graphics/RenderCommon.h"
#include "Diagnostics/RayTracingDiagnostics.h"
#include "RayPipelineCache.h"
#include "RayShaderCompileHints.h"
#include "RayTextureImage.h"
#if defined(ENGINE_NRD)
#include "RayNrdDenoiser.h"
#endif
#include <set>

#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES
#endif
#include <vulkan/vulkan.h>
#include <glm/glm.hpp>
#include <vector>
#include <array>
#include <map>
#include <fstream>
#include <filesystem>
#include <iostream>
#include <memory>
#include <cstring>
#include <stdexcept>
#include <future>
#include <chrono>
#include <sstream>
#include <thread>
#include <atomic>
#include <span>
#include "Rendering/Mesh.h"

namespace engine {
class HardwareRayTracing {
    struct Buffer {
        VkBuffer handle = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkDeviceSize size = 0, allocation = 0;
        void* mapped = nullptr;
    };
    struct Structure {
        VkAccelerationStructureKHR handle = VK_NULL_HANDLE;
        Buffer storage;
        VkDeviceAddress address = 0;
    };
    struct Mesh { Buffer vertices,skinBind,skinStaging,skinBones;GLuint softBuffer=0,softMemory=0;HANDLE softHandle=nullptr;VkDeviceSize bindBytes=0,bindCopyBytes=0;bool bindPending=false,skinned=false;Structure structure; uint32_t first=0,skinTriangles=0;uint64_t skinRevision=0,skinPose=UINT64_MAX,terrainIdentity=0;bool terrainRefresh=false,terrainBuildPending=false;VkDescriptorSet skinSet=VK_NULL_HANDLE; };
public:
    struct DeviceLostError : std::runtime_error {using std::runtime_error::runtime_error;};
    struct SkinEntry {int root;uint64_t revision,pose;std::span<const Vertex> vertices;std::span<const uint32_t> indices,order;std::span<const glm::mat4> palette;};
    struct SoftEntry {int root;uint64_t topology,pose;GLuint positions;uint32_t vertexCount;GLuint frames;std::span<const uint32_t> indices,order;};
    struct Parameters {
        glm::mat4 inverseVP, viewProjection, previousVP, previousInverseVP;
        glm::vec4 eye, sun, previousEye;
        glm::ivec4 dimensions;
        glm::vec4 material;
        glm::ivec4 timing;
        std::array<glm::ivec4,2> cascadePools{};
        glm::vec4 ddgiOrigin{};glm::ivec4 ddgiCounts{};glm::vec4 ddgiOptions{};
    };
    static std::unique_ptr<HardwareRayTracing> Create(const std::filesystem::path& path) {
        auto result = std::unique_ptr<HardwareRayTracing>(new HardwareRayTracing);
        result->shaderPath_=path;
        try { result->Initialize(); return result; }
        catch (const std::exception& e) { std::cerr << "Hardware ray tracing unavailable: " << e.what() << '\n'; return {}; }
    }
    ~HardwareRayTracing() {
        if(pipelineBuild_.valid())try{pipelineBuild_.get();}catch(const std::exception& e){std::cerr<<"Ray shader preparation failed: "<<e.what()<<'\n';}
        if (device_) {
            if(!deviceLost_)glFinish(); vkDeviceWaitIdle(device_);
#if defined(ENGINE_NRD)
            nrd_.reset();nrdSpecular_.reset();nrdTransmission_.reset();
#endif
            ReleaseOutput();ReleaseSampledTextures();ReleaseSampledImage(whiteImage_);for(auto sampler:raySamplers_)if(sampler)Load<PFN_vkDestroySampler>("vkDestroySampler")(device_,sampler,nullptr);
            for (auto& [key, mesh] : meshes_){ReleaseMesh(mesh);}
            for(auto& mesh:terrainMeshPool_)ReleaseMesh(mesh);
            ReleaseTerrains();Release(top_); Release(scratch_); Release(instances_); Release(instanceData_); Release(triangles_);Release(triangleStaging_); Release(parameters_); Release(textureData_);Release(textureStaging_);Release(ddgiProbes_);Release(probeQueue_);Release(cascadeRadiance_);Release(statsReadback_);
            for (auto& b : history_)Release(b);
            for (auto p : pipelines_)if (p)vkDestroyPipeline(device_, p, nullptr);
            for(auto cache:pipelineCaches_)if(cache)vkDestroyPipelineCache(device_,cache,nullptr);
            if(emitterPipeline_)vkDestroyPipeline(device_,emitterPipeline_,nullptr);Release(emitterScratch_);
            if(skinPipeline_)vkDestroyPipeline(device_,skinPipeline_,nullptr);
            if(skinLayout_)vkDestroyPipelineLayout(device_,skinLayout_,nullptr);
            if(skinPool_)vkDestroyDescriptorPool(device_,skinPool_,nullptr);
            if(skinDescriptors_)vkDestroyDescriptorSetLayout(device_,skinDescriptors_,nullptr);
            if (pipelineLayout_)vkDestroyPipelineLayout(device_, pipelineLayout_, nullptr);
            if (descriptorPool_)vkDestroyDescriptorPool(device_, descriptorPool_, nullptr);
            if (descriptorLayout_)vkDestroyDescriptorSetLayout(device_, descriptorLayout_, nullptr);
            if(queryPool_)destroyQueryPool_(device_,queryPool_,nullptr);
            if (fence_)vkDestroyFence(device_, fence_, nullptr);
            if (commandPool_)vkDestroyCommandPool(device_, commandPool_, nullptr);
            vkDestroyDevice(device_, nullptr);
        }
        if (instance_)vkDestroyInstance(instance_, nullptr);
        if(loader_)FreeLibrary(loader_);
    }
    HardwareRayTracing(const HardwareRayTracing&) = delete;
    HardwareRayTracing& operator=(const HardwareRayTracing&) = delete;
    void ResetScene() {
        glFinish();Wait();ReleaseSampledTextures();UpdateSampledTextures({});
        ddgiValid_=false;Release(ddgiProbes_);ddgiProbes_=Allocate(16,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT);
        Release(cascadeRadiance_);cascadePools_={4096,1024,256,64,16,8,8};cascadePoolDemand_.fill(0);
        Release(top_);
        for(auto& [key,mesh]:meshes_){ReleaseMesh(mesh);}
        for(auto& mesh:terrainMeshPool_)ReleaseMesh(mesh);terrainMeshPool_.clear();
        ReleaseTerrains();meshes_.clear();geometryCache_.clear();previousSource_.clear();previousInstances_.clear();
        Release(scratch_);Release(instances_);Release(instanceData_);Release(triangles_);Release(triangleStaging_);Release(textureData_);Release(textureStaging_);
        textureCopies_.clear();geometryCopies_.clear();skinUpdates_.clear();emitterOffset_=emitterCount_=0;instanceCount_=0;topGeometryChanged_=true;cascadeCacheValid_=false;
        ResetTimings();
    }
    void SetGeometry(const std::vector<glm::vec4>& triangles, const std::map<int, std::pair<uint32_t, uint32_t>>& ranges,const std::vector<int>& changed,const std::map<int,uint64_t>& terrainIdentities={}) {
        Wait();
        if(triangles.size()*sizeof(glm::vec4)>storageLimit_)throw std::runtime_error("Ray geometry exceeds Vulkan storage limits");
        const VkDeviceSize triangleBytes=triangles.size()*sizeof(glm::vec4);
        // Active patches enter and leave continuously. Keep spare capacity rather
        // than reallocating both large buffers whenever their exact count changes.
        const bool full=triangles_.size<triangleBytes;
        if(full){const auto capacity=std::min(storageLimit_,std::max(triangleBytes,triangleBytes+triangleBytes/2));Release(triangles_);Release(triangleStaging_);triangles_=Allocate(capacity,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT|VK_BUFFER_USAGE_TRANSFER_SRC_BIT);}
        if(triangleStaging_.size<triangles_.size){Release(triangleStaging_);triangleStaging_=Allocate(triangles_.size,VK_BUFFER_USAGE_TRANSFER_SRC_BIT,true,true);}
        // Unsubmitted uploads refer to the final staging contents. A full
        // replacement supersedes them; otherwise carry them into this update.
        std::vector<VkBufferCopy> copies;
        if(!full)copies.swap(geometryCopies_);else geometryCopies_.clear();
        if(full){std::memcpy(triangleStaging_.mapped,triangles.data(),static_cast<size_t>(triangleBytes));copies.push_back({0,0,triangleBytes});}
        // Compact BVH offsets are not geometry identities. Keep terrain GPU
        // buffers and BLAS when an unchanged patch moves to another root slot.
        std::map<uint64_t,Mesh> retainedTerrain;
        for(auto it=meshes_.begin();it!=meshes_.end();)if(it->second.terrainIdentity){
            retainedTerrain.emplace(it->second.terrainIdentity,std::move(it->second));geometryCache_.erase(it->first);it=meshes_.erase(it);
        }else ++it;
        for(const auto& [root,identity]:terrainIdentities)if(auto old=retainedTerrain.find(identity);old!=retainedTerrain.end()){
            if(auto occupied=meshes_.find(root);occupied!=meshes_.end()){ReleaseMesh(occupied->second);meshes_.erase(occupied);geometryCache_.erase(root);}
            meshes_.emplace(root,std::move(old->second));retainedTerrain.erase(old);
        }
        // Retired patches are safe to reuse after Wait(). Keep a bounded pool so
        // camera movement does not repeatedly allocate buffers and descriptor sets.
        for(auto& [identity,mesh]:retainedTerrain){
            if(terrainMeshPool_.size()<32&&mesh.structure.handle&&mesh.skinSet)terrainMeshPool_.push_back(std::move(mesh));
            else ReleaseMesh(mesh);
        }
        for(const auto& [root,identity]:terrainIdentities)if(!meshes_.contains(root)){
            const auto count=ranges.at(root).second;
            auto pooled=std::find_if(terrainMeshPool_.begin(),terrainMeshPool_.end(),[&](const Mesh& mesh){return mesh.skinTriangles==count;});
            if(pooled==terrainMeshPool_.end())continue;
            auto mesh=std::move(*pooled);terrainMeshPool_.erase(pooled);
            mesh.terrainIdentity=identity;mesh.skinRevision=0;mesh.skinPose=UINT64_MAX;mesh.terrainRefresh=true;
            meshes_.emplace(root,std::move(mesh));
        }
        for(auto it=meshes_.begin();it!=meshes_.end();)if(!ranges.contains(it->first)){ReleaseMesh(it->second);geometryCache_.erase(it->first);it=meshes_.erase(it);}else ++it;
        struct PendingBuild {Mesh* mesh;VkAccelerationStructureGeometryKHR geometry;uint32_t count;bool refit;VkDeviceSize scratchOffset;};
        std::vector<PendingBuild> builds;VkDeviceSize requiredScratch=0;
        for(const auto& [key,range]:ranges){
            if(!full&&std::find(changed.begin(),changed.end(),key)==changed.end())continue;
            if(!full){const auto offset=VkDeviceSize(range.first)*16*sizeof(glm::vec4),bytes=VkDeviceSize(range.second)*16*sizeof(glm::vec4);std::memcpy(static_cast<char*>(triangleStaging_.mapped)+offset,triangles.data()+range.first*16,bytes);copies.push_back({offset,offset,bytes});}
            auto& mesh=meshes_[key];mesh.first=range.first;
            if(auto terrain=terrainIdentities.find(key);terrain!=terrainIdentities.end()){
                if(mesh.terrainIdentity!=terrain->second||mesh.skinTriangles!=range.second||!mesh.structure.handle){
                    ReleaseMesh(mesh);mesh={};mesh.first=range.first;
                    mesh.terrainIdentity=terrain->second;mesh.skinTriangles=range.second;
                    mesh.vertices=Allocate(VkDeviceSize(range.second)*3*sizeof(glm::vec4),
                        VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR|
                        VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT|VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
                    // Reserve a stable address for TLAS instances now. Build only
                    // after GPU deformation, in the same submission as traversal.
                    auto geometry=SkinGeometry(mesh);
                    ReserveStructure(mesh.structure,geometry,range.second,false);
                    mesh.terrainBuildPending=true;
                }
                geometryCache_.erase(key);mesh.terrainRefresh=true;topGeometryChanged_=true;continue;
            }
            auto& cached=geometryCache_[key];mesh.skinPose=UINT64_MAX;
            const auto vertexCount=std::size_t(range.second)*3;
            bool positionsChanged=cached.size()!=vertexCount||!mesh.structure.handle||(!mesh.vertices.mapped&&mesh.skinSet);
            if(!positionsChanged)for(std::size_t i=0;i<range.second&&!positionsChanged;++i)for(int c=0;c<3;++c)
                if(glm::vec3(cached[i*3+c])!=glm::vec3(triangles[(range.first+i)*16+c])){positionsChanged=true;break;}
            if(!positionsChanged)continue;
            const bool refit=mesh.structure.handle&&cached.size()==vertexCount;cached.resize(vertexCount);
            for(std::size_t i=0;i<range.second;++i)for(int c=0;c<3;++c)cached[i*3+c]=triangles[(range.first+i)*16+c];
            const auto bytes=vertexCount*sizeof(glm::vec4);
            if(mesh.vertices.size<bytes||!mesh.vertices.mapped){Release(mesh.vertices);mesh.vertices=Allocate(bytes,VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR|VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT|VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,true);}
            std::memcpy(mesh.vertices.mapped,cached.data(),bytes);
            VkAccelerationStructureGeometryKHR geometry{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};geometry.geometryType=VK_GEOMETRY_TYPE_TRIANGLES_KHR;geometry.flags=VK_GEOMETRY_OPAQUE_BIT_KHR;
            auto& t=geometry.geometry.triangles;t.sType=VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;t.vertexFormat=VK_FORMAT_R32G32B32_SFLOAT;t.vertexData.deviceAddress=Address(mesh.vertices);t.vertexStride=sizeof(glm::vec4);t.maxVertex=uint32_t(vertexCount-1);t.indexType=VK_INDEX_TYPE_NONE_KHR;
            VkAccelerationStructureBuildGeometryInfoKHR info{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};info.type=VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;info.flags=VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR|VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_UPDATE_BIT_KHR;info.geometryCount=1;info.pGeometries=&geometry;
            VkAccelerationStructureBuildSizesInfoKHR sizes{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};getSizes_(device_,VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR,&info,&range.second,&sizes);
            const auto offset=requiredScratch;
            requiredScratch+=(std::max(sizes.buildScratchSize,sizes.updateScratchSize)+scratchAlignment_-1)&~(VkDeviceSize(scratchAlignment_)-1);
            builds.push_back({&mesh,geometry,range.second,refit,offset});
        }
        // Reserve scratch before recording so no recorded build references freed memory.
        if(!builds.empty()){
            if(scratch_.size<requiredScratch+scratchAlignment_){Release(scratch_);scratch_=Allocate(requiredScratch+scratchAlignment_,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT);}
            Begin();if(!copies.empty()){const auto copy=Load<PFN_vkCmdCopyBuffer>("vkCmdCopyBuffer");for(const auto& range:copies){copy(command_,triangleStaging_.handle,triangles_.handle,1,&range);Barrier(VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT);}Barrier(VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT);}
            // Independent BLAS updates have disjoint scratch; synchronize the batch, not every tile.
            Barrier(VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR|VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR|VK_ACCESS_SHADER_READ_BIT,VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR|VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR);
            for(const auto& item:builds)Build(item.mesh->structure,item.geometry,item.count,false,item.refit,true,item.scratchOffset,false);
            Barrier(VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR);
            Finish();topGeometryChanged_|=!builds.empty();
        }else geometryCopies_=std::move(copies); // Upload with Draw, without an extra submit/fence wait.
    }
    #include "RayTerrainGeometry.inl"
    void SetSkinning(const std::vector<SkinEntry>& entries){
        Wait();skinUpdates_.clear();for(auto& [root,mesh]:meshes_)mesh.skinned=false;if(entries.empty())return;EnsureSkinPipeline();
        for(const auto& entry:entries){auto& mesh=meshes_.at(entry.root);mesh.skinned=true;const uint32_t count=uint32_t(entry.order.size());
            if(mesh.softBuffer){ReleaseSoftPositions(mesh);Release(mesh.skinBones);mesh.skinRevision=0;}
            const bool bindChanged=mesh.skinRevision!=entry.revision||mesh.skinTriangles!=count;
            const auto bytes=std::size_t(count)*3*4*sizeof(glm::vec4);mesh.bindBytes=bytes;
            if(mesh.skinBind.size<bytes){Release(mesh.skinBind);mesh.skinBind=Allocate(bytes,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT);}
            if(bindChanged){if(mesh.skinStaging.size<bytes){Release(mesh.skinStaging);mesh.skinStaging=Allocate(bytes,VK_BUFFER_USAGE_TRANSFER_SRC_BIT,true,true);}mesh.bindPending=true;auto* data=static_cast<glm::vec4*>(mesh.skinStaging.mapped);for(std::size_t t=0;t<count;++t)for(int c=0;c<3;++c){const auto i=entry.order[t]*3+c;const auto& v=entry.vertices[entry.indices.empty()?i:entry.indices[i]];const auto dst=(t*3+c)*4;data[dst]=glm::vec4(v.position,1);data[dst+1]=glm::vec4(v.normal,0);data[dst+2]=v.joints;data[dst+3]=v.weights;}mesh.skinRevision=entry.revision;mesh.skinTriangles=count;}
            if(mesh.vertices.mapped){Release(mesh.vertices);mesh.vertices=Allocate(std::size_t(count)*3*sizeof(glm::vec4),VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR|VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT|VK_BUFFER_USAGE_TRANSFER_SRC_BIT);mesh.skinPose=UINT64_MAX;}
            const auto paletteBytes=entry.palette.size_bytes();
            if(mesh.skinBones.size<paletteBytes){Release(mesh.skinBones);mesh.skinBones=Allocate(paletteBytes,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,true);}
            if(!mesh.skinSet){VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};allocate.descriptorPool=skinPool_;allocate.descriptorSetCount=1;allocate.pSetLayouts=&skinDescriptors_;Check(vkAllocateDescriptorSets(device_,&allocate,&mesh.skinSet),"allocate skin descriptor");}
            if(bindChanged||mesh.skinPose!=entry.pose){std::memcpy(mesh.skinBones.mapped,entry.palette.data(),paletteBytes);mesh.skinPose=entry.pose;skinUpdates_.push_back({entry.root,uint32_t(entry.palette.size())});}
            std::array<VkDescriptorBufferInfo,4> buffers{{{mesh.skinBind.handle,0,bytes},{mesh.skinBones.handle,0,paletteBytes},{mesh.vertices.handle,0,mesh.vertices.size},{triangles_.handle,0,triangles_.size}}};std::array<VkWriteDescriptorSet,4> writes{};
            for(uint32_t i=0;i<4;++i){auto& write=writes[i];write.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;write.dstSet=mesh.skinSet;write.dstBinding=i;write.descriptorCount=1;write.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;write.pBufferInfo=&buffers[i];}vkUpdateDescriptorSets(device_,4,writes.data(),0,nullptr);
            VkAccelerationStructureGeometryKHR geometry=SkinGeometry(mesh);ReserveScratch(geometry,count,false);
        }
        if(!skinUpdates_.empty())topGeometryChanged_=true;
    }
    // Copy PhysX/OpenGL positions into exported Vulkan memory on the GPU.
    // Static triangle order and adjacency are uploaded once, not on deformation.
    void SetSoftBodies(const std::vector<SoftEntry>& entries){
        Wait();RecordGlErrors("before soft-body position updates");
        for(auto& [root,mesh]:meshes_)if(mesh.softBuffer&&std::none_of(entries.begin(),entries.end(),[root](const auto& entry){return entry.root==root;})){ReleaseSoftPositions(mesh);Release(mesh.skinBones);mesh.skinRevision=0;}
        if(entries.empty())return;EnsureSkinPipeline();
        const auto copy=LoadGL<void(APIENTRY*)(GLenum,GLenum,std::ptrdiff_t,std::ptrdiff_t,std::ptrdiff_t)>("glCopyBufferSubData");
        GLint read=0,write=0;glGetIntegerv(0x8F36,&read);glGetIntegerv(0x8F37,&write);
        struct RestoreBindings {GLint read,write;~RestoreBindings(){gl::BindBuffer(0x8F36,read);gl::BindBuffer(0x8F37,write);}} restore{read,write};
        for(const auto& entry:entries){auto& mesh=meshes_.at(entry.root);mesh.skinned=true;
            const uint32_t count=uint32_t(entry.order.size());
            const bool bindChanged=!mesh.softBuffer||mesh.skinRevision!=entry.topology||mesh.skinTriangles!=count;
            if(bindChanged){
                std::vector<std::vector<glm::uvec3>> adjacency(entry.vertexCount);
                for(std::size_t i=0;i<entry.indices.size();i+=3){glm::uvec3 face(entry.indices[i],entry.indices[i+1],entry.indices[i+2]);for(int c=0;c<3;++c)adjacency[face[c]].push_back(face);}
                std::vector<glm::vec4> data(std::size_t(count)*12);std::vector<glm::uvec2> ranges(entry.vertexCount);
                for(uint32_t v=0;v<entry.vertexCount;++v){ranges[v]={uint32_t(data.size()),uint32_t(adjacency[v].size())};for(const auto& face:adjacency[v])data.emplace_back(glm::vec3(face),0);}
                for(uint32_t t=0;t<count;++t)for(uint32_t c=0;c<3;++c){const auto v=entry.indices[entry.order[t]*3+c];data[(t*3+c)*4]=glm::vec4(float(v),glm::vec2(ranges[v]),entry.frames?float(entry.vertexCount):0.f);}
                mesh.bindBytes=data.size()*sizeof(glm::vec4);
                if(mesh.bindBytes>storageLimit_)throw std::runtime_error("Soft ray topology exceeds Vulkan storage limits");
                Release(mesh.skinBind);Release(mesh.skinStaging);
                mesh.skinBind=Allocate(mesh.bindBytes,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT);
                mesh.skinStaging=Allocate(mesh.bindBytes,VK_BUFFER_USAGE_TRANSFER_SRC_BIT,true,true);
                std::memcpy(mesh.skinStaging.mapped,data.data(),std::size_t(mesh.bindBytes));mesh.bindPending=true;
                ReleaseSoftPositions(mesh);Release(mesh.skinBones);CreateSoftPositions(mesh,VkDeviceSize(entry.vertexCount)*sizeof(glm::vec4)*(entry.frames?3:1));
                if(mesh.vertices.mapped){Release(mesh.vertices);mesh.vertices=Allocate(std::size_t(count)*3*sizeof(glm::vec4),VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR|VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT|VK_BUFFER_USAGE_TRANSFER_SRC_BIT);}
                mesh.skinTriangles=count;mesh.skinRevision=entry.topology;mesh.skinPose=UINT64_MAX;
            }
            if(bindChanged||mesh.skinPose!=entry.pose){
                gl::BindBuffer(0x8F36,entry.positions);gl::BindBuffer(0x8F37,mesh.softBuffer);const auto positionBytes=std::ptrdiff_t(entry.vertexCount)*sizeof(glm::vec4);copy(0x8F36,0x8F37,0,0,positionBytes);
                if(entry.frames){gl::BindBuffer(0x8F36,entry.frames);copy(0x8F36,0x8F37,0,positionBytes,positionBytes*2);}
                CheckGlInterop("soft-body GPU position copy");mesh.skinPose=entry.pose;skinUpdates_.push_back({entry.root,0});topGeometryChanged_=true;
            }
            if(!mesh.skinSet){VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};allocate.descriptorPool=skinPool_;allocate.descriptorSetCount=1;allocate.pSetLayouts=&skinDescriptors_;Check(vkAllocateDescriptorSets(device_,&allocate,&mesh.skinSet),"allocate soft descriptor");}
            std::array<VkDescriptorBufferInfo,4> buffers{{{mesh.skinBind.handle,0,mesh.bindBytes},{mesh.skinBones.handle,0,mesh.skinBones.size},{mesh.vertices.handle,0,mesh.vertices.size},{triangles_.handle,0,triangles_.size}}};std::array<VkWriteDescriptorSet,4> writes{};
            for(uint32_t i=0;i<4;++i){auto& value=writes[i];value.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;value.dstSet=mesh.skinSet;value.dstBinding=i;value.descriptorCount=1;value.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;value.pBufferInfo=&buffers[i];}vkUpdateDescriptorSets(device_,4,writes.data(),0,nullptr);
            ReserveScratch(SkinGeometry(mesh),count,false);
        }
    }
    void SetEmitterSampling(bool enabled,uint32_t offset,uint32_t count){
        emitterOffset_=enabled?offset:0;emitterCount_=enabled?count:0;if(!emitterCount_)return;EnsureSkinPipeline();
        if(!emitterPipeline_){
            std::ifstream stream(ResolveShaderFile("RayEmitterSampling.spv"),std::ios::binary|std::ios::ate);if(!stream)throw std::runtime_error("Missing GPU emitter sampling shader");const auto bytes=stream.tellg();if(bytes<=0||bytes%4)throw std::runtime_error("Invalid GPU emitter sampling shader");std::vector<uint32_t> code(std::size_t(bytes)/4);stream.seekg(0);stream.read(reinterpret_cast<char*>(code.data()),bytes);
            VkShaderModuleCreateInfo moduleInfo{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};moduleInfo.codeSize=code.size()*4;moduleInfo.pCode=code.data();VkShaderModule module=VK_NULL_HANDLE;Check(vkCreateShaderModule(device_,&moduleInfo,nullptr,&module),"create emitter shader");VkComputePipelineCreateInfo pipeline{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};pipeline.layout=skinLayout_;pipeline.stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};pipeline.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;pipeline.stage.module=module;pipeline.stage.pName="main";const auto result=vkCreateComputePipelines(device_,VK_NULL_HANDLE,1,&pipeline,nullptr,&emitterPipeline_);vkDestroyShaderModule(device_,module,nullptr);Check(result,"create emitter pipeline");
        }
        const auto bytes=VkDeviceSize((count+255)/256+1)*sizeof(glm::vec4);if(emitterScratch_.size<bytes){Release(emitterScratch_);emitterScratch_=Allocate(bytes,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);}
        if(!emitterSet_){VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};allocate.descriptorPool=skinPool_;allocate.descriptorSetCount=1;allocate.pSetLayouts=&skinDescriptors_;Check(vkAllocateDescriptorSets(device_,&allocate,&emitterSet_),"allocate emitter descriptor");}
        // Instance storage may grow in Draw; descriptors are refreshed after allocation.
    }
    bool SampledTexturesSupported()const{return sampledTexturesSupported_;}
    void SetSampledTextures(const std::vector<RayTextureImage>& images){UpdateSampledTextures(images);}
    std::size_t TextureTexelLimit()const{return static_cast<std::size_t>(storageLimit_/sizeof(glm::uvec4));}
    void SetTextures(const std::vector<glm::uvec4>& texels){
        Wait();const auto bytes=texels.size()*sizeof(glm::uvec4);if(bytes>storageLimit_)throw std::runtime_error("Ray textures exceed Vulkan storage limits");
        if(textureData_.size<bytes){Release(textureData_);textureData_=Allocate(bytes,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT);}
        if(textureStaging_.size<textureData_.size){Release(textureStaging_);textureStaging_=Allocate(textureData_.size,VK_BUFFER_USAGE_TRANSFER_SRC_BIT,true,true);}
        std::memcpy(textureStaging_.mapped,texels.data(),bytes);textureCopies_.clear();textureCopies_.push_back({0,0,bytes});
    }
    void SetTextureRange(std::size_t offset,const glm::uvec4* data,std::size_t count){
        Wait();if(!textureStaging_.mapped||offset>textureData_.size/sizeof(glm::uvec4)||count>textureData_.size/sizeof(glm::uvec4)-offset)throw std::runtime_error("Ray texture update exceeds allocated range");
        const auto byteOffset=offset*sizeof(glm::uvec4),bytes=count*sizeof(glm::uvec4);std::memcpy(static_cast<char*>(textureStaging_.mapped)+byteOffset,data,bytes);if(bytes)textureCopies_.push_back({byteOffset,byteOffset,bytes});
    }
    void SetTextureHeader(const glm::uvec4* data,std::size_t count){if(textureStaging_.mapped&&count*sizeof(glm::uvec4)<=textureData_.size)SetTextureRange(0,data,count);}
    // Vulkan pipeline compilation does not need the OpenGL context. Keep the
    // editor responsive while the driver prepares a newly used material path.
    bool Prepare(bool basic,bool transmission,bool classic,bool soft,bool worldProbes=false,bool cascades=false,bool twoBounce=false,bool spatialLod=false){
        if(pipelineBuild_.valid()){
            if(pipelineBuild_.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return false;
            pipelineBuild_.get();
        }
        auto requested=RequiredPipelines(basic,transmission,classic,soft,worldProbes,cascades,twoBounce,spatialLod);
        if(std::all_of(requested.begin(),requested.end(),[this](int i){return pipelines_[i]!=VK_NULL_HANDLE;}))return true;
        pipelineBuild_=std::async(std::launch::async,[this,requested=std::move(requested)]{EnsurePipelines(requested);});return false;
    }
    void SetTimingEnabled(bool enabled) {
        if(timingEnabled_==enabled)return;
        Wait();timingEnabled_=enabled;ResetTimings();
    }
    void ResetTimings(){for(auto& window:timingWindows_)window.clear();timingPending_=false;queueStatsValid_=queueStatsPending_=false;queueStats_.fill(0);cascadeStatsPending_=cascadeStatsValid_=false;cascadeStats_.fill(0);cascadeHashStats_.fill(0);cascadeWorkStats_.fill(0);cascadeResolveStats_.fill(0);cascadeRateWindow_.clear();}
    std::string TimingText()const {
        if(!timingEnabled_)return {};
        if(!queryPool_)return "Vulkan phase timing N/A (device timestamps unavailable)\n";
        static constexpr const char* names[]={"Vulkan GPU total","TLAS update","Image acquire","Reflection","GI gather/trace","GI resolve/fallback","World probe update","Transmission","SoftShadow","Image release","GI classify","GI queue arguments","GI queued fallback"};
        std::string text="Vulkan GPU phases: AVG / P95 / MAX (completed frames)\n";
        for(int i=0;i<TimingCount;++i)text+=timingWindows_[i].format(i==Indirect&&cascadeTwoBounceTiming_?"GI gather/trace (includes intermediate RC resolve)":names[i])+"\n";
        if(queueStatsValid_)text+="GI queue last completed frame: visible "+std::to_string(queueStats_[2])+", resolved "+std::to_string(queueStats_[3])+", queued "+std::to_string(queueStats_[0])+", cold "+std::to_string(queueStats_[4])+", incompatible "+std::to_string(queueStats_[5])+", low support "+std::to_string(queueStats_[6])+", overflow "+std::to_string(queueStats_[11])+"\n";
        if(cascadeStatsValid_){
            uint64_t visible=0,fallback=0;for(const auto& frame:cascadeRateWindow_){visible+=frame[0];fallback+=frame[1];}
            char line[240];if(cascadeStats_[0])std::snprintf(line,sizeof(line),"RC GI fallback: %.2f%% (%u / %u visible pixels), recent average %.2f%% (%zu completed frames)\n",100.0*cascadeStats_[1]/cascadeStats_[0],cascadeStats_[1],cascadeStats_[0],visible?100.0*fallback/visible:0.0,cascadeRateWindow_.size());
            else std::snprintf(line,sizeof(line),"RC GI fallback: N/A (no visible surface pixels), recent average %s\n",visible?std::to_string(100.0*fallback/visible).c_str():"N/A");text+=line;
            if(cascadeStats_[0]){char workload[256];std::snprintf(workload,sizeof(workload),"RC resolve evaluations: %u / %u pixels (%.2f%%), fallback evaluations %u, shared pixels 2x2 %u / 4x4 %u\n",cascadeResolveStats_[0],cascadeStats_[0],100.0*cascadeResolveStats_[0]/cascadeStats_[0],cascadeResolveStats_[1],cascadeResolveStats_[2],cascadeResolveStats_[3]);text+=workload;}
            for(int level=0;level<cascadeActiveLevels_;++level)text+="RC updates L"+std::to_string(level)+": "+std::to_string(cascadeWorkStats_[level])+" probes, "+std::to_string(uint64_t(cascadeWorkStats_[level])*(8u<<level)*(8u<<level))+" interval directions (before second bounce)\n";
            for(int level=0;level<cascadeActiveLevels_;++level)text+="RC sparse L"+std::to_string(level)+": "+std::to_string(cascadeHashStats_[7+level])+" / "+std::to_string(CascadeSlots(level))+" tiles, dropped request attempts "+std::to_string(cascadeHashStats_[level])+"\n";
        }
        if(cascadeStatsValid_)text+="RC physical radiance pool: "+std::to_string(cascadeRadiance_.size/1048576)+" MiB / "+std::to_string(std::min<VkDeviceSize>(storageLimit_,256ull*1024*1024)/1048576)+" MiB budget\n";
        return text+"GI resolve/fallback includes queue subphases when enabled; do not add twice.\nVulkan total includes phase barriers; excludes CPU waits and external semaphore wait.\n";
    }
    bool preparing()const noexcept{return pipelineBuild_.valid();}
#if defined(ENGINE_NRD)
    void SetNrdFrame(bool enabled,const RayNrdDenoiser::Frame& frame,std::span<const glm::vec4> motion){nrdEnabled_=enabled;nrdFrame_=frame;nrdMotion_=motion;}
    bool NrdActive()const noexcept{return nrdActive_;}
    bool NrdSpecularActive()const noexcept{return nrdSpecularActive_;}
    bool NrdTransmissionActive()const noexcept{return nrdTransmissionActive_;}
    const std::string& NrdError()const noexcept{return nrdError_;}
#endif
    GLuint Draw(const std::vector<glm::vec4>& source, const Parameters& parameters,bool spatialLod=false) {
        Wait();cascadeTwoBounceTiming_=false;if(parameters.material.x!=2)cascadeCacheValid_=false;
        if(!Prepare(parameters.dimensions.w!=0,parameters.dimensions.z!=0,parameters.timing.w!=0,parameters.eye.w>0,parameters.material.x==3,parameters.material.x==2,parameters.material.x==2&&parameters.material.y>0,spatialLod))throw std::logic_error("Ray pipelines are not ready.");
        Resize(parameters.dimensions.x, parameters.dimensions.y,parameters.eye.w>0,parameters.material.x==2,std::clamp(int(parameters.sun.w),1,7),parameters.material.y>0,parameters.dimensions.z!=0);
#if defined(ENGINE_NRD)
        nrdActive_=nrdSpecularActive_=nrdTransmissionActive_=false;
        if(!nrdEnabled_){nrd_.reset();nrdSpecular_.reset();nrdTransmission_.reset();nrdAttempted_=false;nrdError_.clear();}
        else if(nrdSpecular_||!nrdAttempted_){
            nrdAttempted_=true;
            try{
                if(!nrdSupported_)throw std::runtime_error("required Vulkan storage-image features are unavailable");
                if(!nrdSpecular_)nrdSpecular_=std::make_unique<RayNrdDenoiser>(physical_,device_,shaderPath_,uint32_t(width_),uint32_t(height_),RayNrdDenoiser::Signal::Specular);
                if(nrdFrame_.diffuseEnabled){if(!nrd_)nrd_=std::make_unique<RayNrdDenoiser>(physical_,device_,shaderPath_,uint32_t(width_),uint32_t(height_));}else nrd_.reset();
                if(parameters.dimensions.z){if(!nrdTransmission_)nrdTransmission_=std::make_unique<RayNrdDenoiser>(physical_,device_,shaderPath_,uint32_t(width_),uint32_t(height_),RayNrdDenoiser::Signal::Transmission);}else nrdTransmission_.reset();
            }catch(const std::exception& error){nrd_.reset();nrdSpecular_.reset();nrdTransmission_.reset();nrdError_=error.what();std::cerr<<"NRD initialization failed: "<<nrdError_<<'\n';}
        }
#endif
        const uint32_t count = static_cast<uint32_t>(source.size() / 10);
        const bool update = count == instanceCount_ && top_.handle;
        if (count != instanceCount_) {
            Release(instances_); Release(instanceData_);
            instances_ = Allocate(count * sizeof(VkAccelerationStructureInstanceKHR), VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT, true);
            instanceData_ = Allocate(source.size() * sizeof(glm::vec4), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, true);
            instanceCount_ = count;
        }
        auto* descriptions = static_cast<VkAccelerationStructureInstanceKHR*>(instances_.mapped);
        const bool instanceDataChanged=topGeometryChanged_||previousSource_.size()!=source.size()||
            std::memcmp(previousSource_.data(),source.data(),source.size()*sizeof(glm::vec4))!=0;
        if(instanceDataChanged){
        auto data=source;
        for (uint32_t i = 0; i < count; ++i) {
            auto& mesh = meshes_.at(static_cast<int>(data[i * 10 + 4].w));
            glm::mat4 inverse(data[i * 10], data[i * 10 + 1], data[i * 10 + 2], data[i * 10 + 3]);
            glm::mat4 model = glm::inverse(inverse);
            VkAccelerationStructureInstanceKHR d{};
            for (int r = 0; r < 3; ++r)for (int c = 0; c < 4; ++c)d.transform.matrix[r][c] = model[c][r];
            d.instanceCustomIndex = i; d.mask = 255; d.flags = VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR;
            d.accelerationStructureReference = mesh.structure.address; descriptions[i] = d;
            data[i * 10 + 9].z = static_cast<float>(mesh.first);
        }
        std::memcpy(instanceData_.mapped, data.data(), static_cast<size_t>(instanceData_.size));
        previousSource_=source;
        }
        const bool rebuildTop=!top_.handle||topGeometryChanged_||previousInstances_.size()!=count||
            std::memcmp(previousInstances_.data(),descriptions,count*sizeof(VkAccelerationStructureInstanceKHR))!=0;
        const bool worldProbes=parameters.material.x==3;
        const auto probeCount=uint32_t(parameters.ddgiCounts.x*parameters.ddgiCounts.y*parameters.ddgiCounts.z);
        const VkDeviceSize ddgiBytes=worldProbes?VkDeviceSize(probeCount)*74*2*std::clamp(int(parameters.material.y),1,4)*sizeof(glm::vec4):16;
        if(ddgiBytes>storageLimit_)throw std::runtime_error("DDGI volume exceeds the device buffer limit");
        if(ddgiProbes_.size!=ddgiBytes){Release(ddgiProbes_);ddgiProbes_=Allocate(ddgiBytes,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT);ddgiValid_=false;}
        auto uploaded=parameters;if(worldProbes&&!ddgiValid_)uploaded.material.z=1.f;for(int i=0;i<7;++i)uploaded.cascadePools[i/4][i%4]=int(cascadePools_[i]);
        std::memcpy(parameters_.mapped, &uploaded, sizeof(uploaded));
        VkAccelerationStructureGeometryKHR geometry{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR };
        geometry.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
        geometry.geometry.instances.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
        geometry.geometry.instances.data.deviceAddress = Address(instances_);
        const glm::ivec4 timingConfig(parameters.dimensions.x,parameters.dimensions.y,
            parameters.dimensions.z+int(parameters.eye.w>0)*2+int(parameters.material.x)*4+int(parameters.material.y>0)*8,
            parameters.dimensions.w+parameters.timing.w*2);
        if(timingConfig!=timingConfig_){ResetTimings();timingConfig_=timingConfig;}
        if(!skinUpdates_.empty())ReserveScratch(geometry,count,true);
        const auto skinOffsets=ReserveSkinBatch();
        Begin();
        timingUsed_.fill(false);
        if(timingEnabled_&&queryPool_)resetQueries_(command_,queryPool_,0,TimingCount*2);
        Barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_WRITE_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT);
        Stamp(Total,false);
        SoftOwnership(true);
        if(!geometryCopies_.empty()){
            const auto copy=Load<PFN_vkCmdCopyBuffer>("vkCmdCopyBuffer");
            // Multiple updates before Draw may overlap. Serialize those copies
            // and expose their writes before terrain deformation and tracing.
            for(const auto& range:geometryCopies_){copy(command_,triangleStaging_.handle,triangles_.handle,1,&range);Barrier(VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT);}
            Barrier(VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT);
            geometryCopies_.clear();
        }
        if(!textureCopies_.empty()){
            // Ranges can overlap (header, environment and material edits). Copy
            // them in order with transfer dependencies, using the final staging values.
            const auto copy=Load<PFN_vkCmdCopyBuffer>("vkCmdCopyBuffer");for(const auto& range:textureCopies_){copy(command_,textureStaging_.handle,textureData_.handle,1,&range);Barrier(VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT);}
            Barrier(VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_READ_BIT);textureCopies_.clear();
        }
        if(!skinUpdates_.empty()){
            for(const auto& [root,joints]:skinUpdates_){auto& mesh=meshes_.at(root);if(mesh.bindPending){VkBufferCopy copy{0,0,mesh.bindCopyBytes?mesh.bindCopyBytes:mesh.bindBytes};mesh.bindCopyBytes=0;Load<PFN_vkCmdCopyBuffer>("vkCmdCopyBuffer")(command_,mesh.skinStaging.handle,mesh.skinBind.handle,1,&copy);mesh.bindPending=false;}}
            Barrier(VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_READ_BIT);
            vkCmdBindPipeline(command_,VK_PIPELINE_BIND_POINT_COMPUTE,skinPipeline_);
            for(const auto& [root,joints]:skinUpdates_){auto& mesh=meshes_.at(root);vkCmdBindDescriptorSets(command_,VK_PIPELINE_BIND_POINT_COMPUTE,skinLayout_,0,1,&mesh.skinSet,0,nullptr);std::array<uint32_t,4> config{mesh.first,mesh.skinTriangles*3,joints,0};pushConstants_(command_,skinLayout_,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(config),config.data());vkCmdDispatch(command_,(config[1]+63)/64,1,1);}
            Barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_WRITE_BIT,VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR|VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR|VK_ACCESS_SHADER_READ_BIT);
            Barrier(VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR|VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR,VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR|VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR);
            std::size_t batchIndex=0;
            for(const auto& [root,joints]:skinUpdates_){auto& mesh=meshes_.at(root);auto geometry=SkinGeometry(mesh);Build(mesh.structure,geometry,mesh.skinTriangles,false,!mesh.terrainBuildPending,true,skinOffsets[batchIndex++],false,mesh.terrainBuildPending);mesh.terrainBuildPending=false;}skinUpdates_.clear();
            Barrier(VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR,VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR|VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR|VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR|VK_ACCESS_SHADER_READ_BIT);
        }
        if(emitterCount_){
            Barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_SHADER_WRITE_BIT|VK_ACCESS_TRANSFER_WRITE_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT);
            std::array<VkDescriptorBufferInfo,4> buffers{{{triangles_.handle,0,triangles_.size},{instanceData_.handle,0,instanceData_.size},{textureData_.handle,0,textureData_.size},{emitterScratch_.handle,0,emitterScratch_.size}}};std::array<VkWriteDescriptorSet,4> writes{};
            for(uint32_t i=0;i<4;++i){auto& value=writes[i];value.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;value.dstSet=emitterSet_;value.dstBinding=i;value.descriptorCount=1;value.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;value.pBufferInfo=&buffers[i];}vkUpdateDescriptorSets(device_,4,writes.data(),0,nullptr);
            vkCmdBindPipeline(command_,VK_PIPELINE_BIND_POINT_COMPUTE,emitterPipeline_);vkCmdBindDescriptorSets(command_,VK_PIPELINE_BIND_POINT_COMPUTE,skinLayout_,0,1,&emitterSet_,0,nullptr);
            for(uint32_t phase=0;phase<3;++phase){std::array<uint32_t,4> config{emitterOffset_,emitterCount_,phase,0};pushConstants_(command_,skinLayout_,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(config),config.data());vkCmdDispatch(command_,phase==1?1:(emitterCount_+255)/256,1,1);Barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_WRITE_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT);}
        }
        Stamp(Top,false);
        if(rebuildTop){Build(top_, geometry, count, true, update, true);
            previousInstances_.assign(descriptions,descriptions+count);topGeometryChanged_=false;}
        Stamp(Top,true);
        Stamp(Acquire,false);
        VkImageMemoryBarrier acquire{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
        acquire.srcQueueFamilyIndex = handedOff_ ? VK_QUEUE_FAMILY_EXTERNAL : VK_QUEUE_FAMILY_IGNORED;
        acquire.dstQueueFamilyIndex = handedOff_ ? family_ : VK_QUEUE_FAMILY_IGNORED;
        acquire.dstAccessMask = VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT;
        acquire.oldLayout = handedOff_ ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_UNDEFINED; acquire.newLayout = VK_IMAGE_LAYOUT_GENERAL;
        acquire.image = outputImage_; acquire.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,outputLayers_ };
        vkCmdPipelineBarrier(command_, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &acquire);
        Stamp(Acquire,true);
        UpdateDescriptors();
        vkCmdBindDescriptorSets(command_, VK_PIPELINE_BIND_POINT_COMPUTE, pipelineLayout_, 0, 1, &descriptorSet_, 0, nullptr);
        const int passCount=parameters.dimensions.z!=0?3:2;
        for(int pass=0;pass<passCount+(parameters.eye.w>0?1:0);++pass){
            if(pass){VkMemoryBarrier order{VK_STRUCTURE_TYPE_MEMORY_BARRIER};order.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;order.dstAccessMask=VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT;
                vkCmdPipelineBarrier(command_,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,1,&order,0,nullptr,0,nullptr);}
            const int phase=pass==passCount?Shadows:pass==0?Reflection:pass==1?Indirect:Transmission;
            Stamp(phase,false);
            if(pass==1&&worldProbes){
                const bool reset=uploaded.material.z>.5f;
                Barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT|VK_ACCESS_TRANSFER_READ_BIT);
                const VkDeviceSize bankBytes=ddgiBytes/2;
                if(reset)fillBuffer_(command_,ddgiProbes_.handle,0,ddgiBytes,0);
                else{VkBufferCopy copy{VkDeviceSize(1-parameters.timing.z)*bankBytes,VkDeviceSize(parameters.timing.z)*bankBytes,bankBytes};Load<PFN_vkCmdCopyBuffer>("vkCmdCopyBuffer")(command_,ddgiProbes_.handle,ddgiProbes_.handle,1,&copy);}
                Barrier(VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT);
                const int budget=reset||parameters.ddgiOptions.z<.5f?int(probeCount):std::min(int(probeCount),parameters.ddgiCounts.w);
                for(int bounce=0;bounce<std::clamp(int(parameters.material.y),1,4);++bounce){
                    if(bounce)Barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_WRITE_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT);
                    pushConstants_(command_,pipelineLayout_,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(bounce),&bounce);
                    vkCmdBindPipeline(command_,VK_PIPELINE_BIND_POINT_COMPUTE,pipelines_[parameters.dimensions.w!=0?28:26]);
                    vkCmdDispatch(command_,budget,1,1);
                }
                ddgiValid_=true;Stamp(phase,true);Stamp(Resolve,false);
                Barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_WRITE_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT);
                vkCmdBindPipeline(command_,VK_PIPELINE_BIND_POINT_COMPUTE,pipelines_[parameters.dimensions.w!=0?29:27]);
                vkCmdDispatch(command_,(width_+7)/8,(height_+7)/8,1);Stamp(Resolve,true);continue;
            }
            if(pass==1&&parameters.material.x==2){
                cascadeActiveLevels_=std::clamp(int(parameters.sun.w),1,7);
                auto cascadePipeline=[&](int index){return pipelines_[CascadePipelineIndex(index,parameters.dimensions.w!=0)];};
                Barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT|VK_ACCESS_INDIRECT_COMMAND_READ_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT);
                fillBuffer_(command_,probeQueue_.handle,(CascadeStatsOffset()+16)*sizeof(uint32_t),64*sizeof(uint32_t),0);
                Barrier(VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT);
                auto dispatchCascade=[&](int pass,int level,bool integrate=false){
                    vkCmdBindPipeline(command_,VK_PIPELINE_BIND_POINT_COMPUTE,cascadePipeline(pass));
                    pushConstants_(command_,pipelineLayout_,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(level),&level);
                    dispatchIndirect_(command_,probeQueue_.handle,(CascadeStatsOffset()+24+level*6+(integrate?3:0))*sizeof(uint32_t));
                };
                if(parameters.material.z>0.0f||!cascadeCacheValid_||cascadePressure_){
                    Barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_WRITE_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT);
                    const int levels=std::clamp(int(parameters.sun.w),1,7);
                    const uint32_t dx=(width_+7)/8;
                    auto rows=[&](uint32_t entries){return ((entries+width_-1)/width_+7)/8;};
                    // Keep completed tiles for camera and bounded geometry edits.
                    // Prepare queues only tiles whose recorded dependencies changed;
                    // second-bounce intervals have a separate bank.
                    const bool rebuild=parameters.material.z>1.f||!cascadeCacheValid_||cascadePressure_;
                    if(rebuild){
                        fillBuffer_(command_,probeQueue_.handle,0,CascadeStateOffset()*sizeof(uint32_t),0xffffffffu);
                        fillBuffer_(command_,probeQueue_.handle,CascadeStateOffset()*sizeof(uint32_t),CascadeStateOffset()*sizeof(uint32_t),0);
                        fillBuffer_(command_,probeQueue_.handle,(CascadeStatsOffset()+80+13*CascadeStateOffset())*sizeof(uint32_t),CascadeStateOffset()*sizeof(uint32_t),0xffffffffu);
                        fillBuffer_(command_,probeQueue_.handle,(CascadeStatsOffset()+80+14*CascadeStateOffset())*sizeof(uint32_t),8*sizeof(uint32_t),0);
                        cascadePressure_=false;
                    }
                    fillBuffer_(command_,probeQueue_.handle,(CascadeStatsOffset()+2)*sizeof(uint32_t),14*sizeof(uint32_t),0);
                    Barrier(VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT);
                    vkCmdBindPipeline(command_,VK_PIPELINE_BIND_POINT_COMPUTE,cascadePipeline(17));
                    for(int level=0;level<levels;++level){
                        if(level)Barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_WRITE_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT);
                        dispatchBase_(command_,0,0,level,dx,level?rows(CascadeSlots(level-1)):(height_+7)/8,1);
                    }
                    Barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_WRITE_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT);
                    vkCmdBindPipeline(command_,VK_PIPELINE_BIND_POINT_COMPUTE,cascadePipeline(16));
                    for(int level=0;level<levels;++level)dispatchBase_(command_,0,0,level,dx,rows(CascadeSlots(level)),1);
                    Barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_WRITE_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT);
                    vkCmdBindPipeline(command_,VK_PIPELINE_BIND_POINT_COMPUTE,cascadePipeline(24));vkCmdDispatch(command_,1,1,1);
                    Barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_WRITE_BIT,VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT|VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_INDIRECT_COMMAND_READ_BIT|VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT);
                    for(int level=0;level<levels;++level)dispatchCascade(8,level);
                    for(int level=levels-2;level>=0;--level){Barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_WRITE_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT);dispatchCascade(9,level);}
                    Barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_WRITE_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT);
                    for(int level=0;level<levels;++level)dispatchCascade(11,level,true);
                    if(parameters.material.y>0.0f){
                        int level=std::clamp(int(parameters.previousEye.w),0,levels-1);
                        Barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_WRITE_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT);
                        dispatchCascade(13,level);
                        Barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_WRITE_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT);
                        dispatchCascade(14,level,true);
                    }
                    cascadeCacheValid_=true;
                }
                Stamp(phase,true);Stamp(Resolve,false);
                Barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_WRITE_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT);
                {fillBuffer_(command_,probeQueue_.handle,CascadeStatsOffset()*sizeof(uint32_t),2*sizeof(uint32_t),0);Barrier(VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT);}
                vkCmdBindPipeline(command_,VK_PIPELINE_BIND_POINT_COMPUTE,cascadePipeline(12));vkCmdDispatch(command_,(width_+7)/8,(height_+7)/8,1);
                Stamp(Resolve,true);continue;
            }
            vkCmdBindPipeline(command_,VK_PIPELINE_BIND_POINT_COMPUTE,pipelines_[pass==passCount?7:MainPipelineIndex(pass,parameters.dimensions.w!=0,parameters.timing.w!=0)]);
            vkCmdDispatch(command_,(width_+7)/8,(height_+7)/8,1);
            Stamp(phase,true);
        }
#if defined(ENGINE_NRD)
        if(nrdEnabled_&&nrdSpecular_){
            Barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_WRITE_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT);
            if(nrd_){nrd_->record(command_,outputView_,nrdFrame_,nrdMotion_);nrdActive_=true;}
            nrdSpecular_->record(command_,outputView_,nrdFrame_,nrdMotion_);nrdSpecularActive_=true;
            if(nrdTransmission_){nrdTransmission_->record(command_,outputView_,nrdFrame_,nrdMotion_);nrdTransmissionActive_=true;}
        }
#endif
        Stamp(ReleasePhase,false);
        SoftOwnership(false);
        VkImageMemoryBarrier release{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
        release.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT; release.srcQueueFamilyIndex = family_; release.dstQueueFamilyIndex = VK_QUEUE_FAMILY_EXTERNAL;
        release.oldLayout = release.newLayout = VK_IMAGE_LAYOUT_GENERAL; release.image = outputImage_; release.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,outputLayers_ };
        vkCmdPipelineBarrier(command_, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, nullptr, 0, nullptr, 1, &release);
        Stamp(ReleasePhase,true);
        Stamp(Total,true);
        if(parameters.material.x==2){
            Barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_WRITE_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_READ_BIT);
            VkBufferCopy copy{parameters.material.x==2?VkDeviceSize(CascadeStatsOffset())*sizeof(uint32_t):0,0,parameters.material.x==2?80*sizeof(uint32_t):sizeof(queueStats_)};
            Load<PFN_vkCmdCopyBuffer>("vkCmdCopyBuffer")(command_,probeQueue_.handle,statsReadback_.handle,1,&copy);
            Barrier(VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT,VK_PIPELINE_STAGE_HOST_BIT,VK_ACCESS_HOST_READ_BIT);
        }
        Check(vkEndCommandBuffer(command_), "end hardware frame");
        VkPipelineStageFlags stage = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
        VkSubmitInfo submit{ VK_STRUCTURE_TYPE_SUBMIT_INFO };
        submit.commandBufferCount = 1; submit.pCommandBuffers = &command_;
        if (handedOff_) { submit.waitSemaphoreCount = 1; submit.pWaitSemaphores = &glReady_; submit.pWaitDstStageMask = &stage; }
        submit.signalSemaphoreCount = 1; submit.pSignalSemaphores = &vkReady_;
        Check(vkQueueSubmit(queue_, 1, &submit, fence_), "submit hardware frame"); pending_ = true;timingPending_=timingEnabled_&&queryPool_;queueStatsPending_=false;cascadeStatsPending_=parameters.material.x==2;
        const GLenum layout = 0x958D;
        // Do not enqueue an OpenGL wait on a semaphore from a failed Vulkan job.
        // Verify completion here so the same frame can return to raster rendering.
        Wait();
        auto softBuffers=SoftBuffers();glWaitSemaphore_(glVkReady_, GLuint(softBuffers.size()), softBuffers.data(), 1, &sharedTexture_, &layout);
        CheckGlInterop("acquire hardware frame");
        historyIndex_ = 1 - historyIndex_;
        return sharedTexture_;
    }
    void ReleaseToVulkan() {
        RecordGlErrors("before hardware frame release");
        const GLenum layout = 0x958D;
        auto softBuffers=SoftBuffers();glSignalSemaphore_(glGlReady_, GLuint(softBuffers.size()), softBuffers.data(), 1, &sharedTexture_, &layout);CheckGlInterop("release hardware frame"); glFlush(); handedOff_ = true;
    }
    bool Dedicated()const noexcept{return dedicated_;}
    int MotionLayer()const noexcept{return outputMotionLayer_;}
    bool InputsChanged(int width,int height,bool soft=false,bool cascades=false,int cascadeCount=3,bool twoBounce=false,bool transmission=false)const {
        return width!=width_||height!=height_||outputLayers_!=OutputLayers(width,height,soft,cascades,cascadeCount,twoBounce,transmission);
    }
    GLuint Inputs(int width,int height,bool soft=false,bool cascades=false,int cascadeCount=3,bool twoBounce=false,bool transmission=false) {
        Wait();bool changed=InputsChanged(width,height,soft,cascades,cascadeCount,twoBounce,transmission);Resize(width,height,soft,cascades,cascadeCount,twoBounce,transmission);
        if(changed) {
            Begin();VkImageMemoryBarrier release{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            release.oldLayout=VK_IMAGE_LAYOUT_UNDEFINED;release.newLayout=VK_IMAGE_LAYOUT_GENERAL;
            release.srcQueueFamilyIndex=family_;release.dstQueueFamilyIndex=VK_QUEUE_FAMILY_EXTERNAL;
            release.image=outputImage_;release.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,outputLayers_};
            vkCmdPipelineBarrier(command_,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,0,0,nullptr,0,nullptr,1,&release);
            Check(vkEndCommandBuffer(command_),"initialize shared image");
            VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};submit.commandBufferCount=1;submit.pCommandBuffers=&command_;
            submit.signalSemaphoreCount=1;submit.pSignalSemaphores=&vkReady_;
            Check(vkQueueSubmit(queue_,1,&submit,fence_),"share initial image");pending_=true;
            const GLenum layout=0x958D;glWaitSemaphore_(glVkReady_,0,nullptr,1,&sharedTexture_,&layout);CheckGlInterop("acquire initial hardware image");
        }
        return sharedTexture_;
    }
    const std::string& DeviceName() const { return deviceName_; }
private:
    enum TimingPhase{Total,Top,Acquire,Reflection,Indirect,Resolve,Cache,Transmission,Shadows,ReleasePhase,Classify,QueueArgs,Fallback,TimingCount};
    VkQueryPool queryPool_=VK_NULL_HANDLE;
    PFN_vkCreateQueryPool createQueryPool_=nullptr;
    PFN_vkDestroyQueryPool destroyQueryPool_=nullptr;
    PFN_vkCmdResetQueryPool resetQueries_=nullptr;
    PFN_vkCmdWriteTimestamp writeTimestamp_=nullptr;
    PFN_vkGetQueryPoolResults queryResults_=nullptr;
    bool timingEnabled_=false,timingPending_=false;
    uint32_t timestampBits_=0;
    double timestampPeriod_=0;
    glm::ivec4 timingConfig_{-1};
    std::array<bool,TimingCount> timingUsed_{};bool cascadeTwoBounceTiming_=false,cascadeCacheValid_=false,cascadePressure_=false;
    std::array<RayTimingWindow,TimingCount> timingWindows_;
    void Stamp(int phase,bool end){
        if(!timingEnabled_||!queryPool_)return;
        // Bottom-of-pipe timestamps delimit completed GPU work. The first
        // timestamp follows the compute barrier gated by the GL semaphore.
        writeTimestamp_(command_,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,queryPool_,phase*2+int(end));
        if(end)timingUsed_[phase]=true;
    }
    std::array<uint32_t,14> queueStats_{};bool queueStatsPending_=false,queueStatsValid_=false;
    int cascadeActiveLevels_=0;std::array<uint32_t,14> cascadeHashStats_{};
    std::array<uint32_t,7> cascadeWorkStats_{};std::array<uint32_t,4> cascadeResolveStats_{};
    std::array<uint32_t,2> cascadeStats_{};bool cascadeStatsPending_=false,cascadeStatsValid_=false;
    std::deque<std::array<uint32_t,2>> cascadeRateWindow_;
    void CollectTimings(){
        if(cascadeStatsPending_){
            std::memcpy(cascadeWorkStats_.data(),static_cast<const uint32_t*>(statsReadback_.mapped)+16,sizeof(cascadeWorkStats_));
            std::memcpy(cascadeResolveStats_.data(),static_cast<const uint32_t*>(statsReadback_.mapped)+68,sizeof(cascadeResolveStats_));
            std::memcpy(cascadeHashStats_.data(),static_cast<const uint32_t*>(statsReadback_.mapped)+2,sizeof(cascadeHashStats_));std::memcpy(cascadeStats_.data(),static_cast<const uint32_t*>(statsReadback_.mapped),sizeof(cascadeStats_));cascadeStatsPending_=false;cascadeStatsValid_=true;
            for(int level=0;level<std::min(cascadeActiveLevels_,3);++level)if(cascadeHashStats_[level]>0||cascadeHashStats_[7+level]>CascadeSlots(level)*3/4)cascadePressure_=true;
            std::memcpy(cascadePoolDemand_.data(),static_cast<const uint32_t*>(statsReadback_.mapped)+72,sizeof(cascadePoolDemand_));
            cascadeRateWindow_.push_back(cascadeStats_);if(cascadeRateWindow_.size()>240)cascadeRateWindow_.pop_front();}
        if(queueStatsPending_){std::memcpy(queueStats_.data(),statsReadback_.mapped,sizeof(queueStats_));queueStatsPending_=false;queueStatsValid_=true;}
        if(!timingPending_)return;
        timingPending_=false;
        const uint64_t mask=timestampBits_>=64?UINT64_MAX:(uint64_t(1)<<timestampBits_)-1;
        for(int i=0;i<TimingCount;++i)if(timingUsed_[i]){
            std::array<uint64_t,4> values{};
            // Availability flags and no WAIT flag: never add a measurement wait.
            const auto result=queryResults_(device_,queryPool_,i*2,2,sizeof(values),values.data(),2*sizeof(uint64_t),VK_QUERY_RESULT_64_BIT|VK_QUERY_RESULT_WITH_AVAILABILITY_BIT);
            if(result==VK_SUCCESS&&values[1]&&values[3]){
                double ms=double((values[2]-values[0])&mask)*timestampPeriod_/1e6;
                if(std::isfinite(ms))timingWindows_[i].record(ms);
            }
        }
    }
    HardwareRayTracing() = default;
    HMODULE loader_=nullptr;
    PFN_vkAllocateCommandBuffers vkAllocateCommandBuffers=nullptr;
    PFN_vkAllocateDescriptorSets vkAllocateDescriptorSets=nullptr;
    PFN_vkAllocateMemory vkAllocateMemory=nullptr;
    PFN_vkBeginCommandBuffer vkBeginCommandBuffer=nullptr;
    PFN_vkBindBufferMemory vkBindBufferMemory=nullptr;
    PFN_vkBindImageMemory vkBindImageMemory=nullptr;
    PFN_vkCmdBindDescriptorSets vkCmdBindDescriptorSets=nullptr;
    PFN_vkCmdBindPipeline vkCmdBindPipeline=nullptr;
    PFN_vkCmdDispatch vkCmdDispatch=nullptr;
    PFN_vkCmdDispatchBase dispatchBase_=nullptr;
    PFN_vkCmdPushConstants pushConstants_=nullptr;
    PFN_vkCmdPipelineBarrier vkCmdPipelineBarrier=nullptr;
    PFN_vkCmdFillBuffer fillBuffer_=nullptr;PFN_vkCmdDispatchIndirect dispatchIndirect_=nullptr;
    PFN_vkCreateBuffer vkCreateBuffer=nullptr;
    PFN_vkCreateCommandPool vkCreateCommandPool=nullptr;
    PFN_vkCreateComputePipelines vkCreateComputePipelines=nullptr;
    PFN_vkCreateDescriptorPool vkCreateDescriptorPool=nullptr;
    PFN_vkCreateDescriptorSetLayout vkCreateDescriptorSetLayout=nullptr;
    PFN_vkCreateDevice vkCreateDevice=nullptr;
    PFN_vkCreateFence vkCreateFence=nullptr;
    PFN_vkCreateImage vkCreateImage=nullptr;
    PFN_vkCreateImageView vkCreateImageView=nullptr;
    PFN_vkCreateInstance vkCreateInstance=nullptr;
    PFN_vkCreatePipelineCache vkCreatePipelineCache=nullptr;
    PFN_vkCreatePipelineLayout vkCreatePipelineLayout=nullptr;
    PFN_vkCreateSemaphore vkCreateSemaphore=nullptr;
    PFN_vkCreateShaderModule vkCreateShaderModule=nullptr;
    PFN_vkDestroyBuffer vkDestroyBuffer=nullptr;
    PFN_vkDestroyCommandPool vkDestroyCommandPool=nullptr;
    PFN_vkDestroyDescriptorPool vkDestroyDescriptorPool=nullptr;
    PFN_vkDestroyDescriptorSetLayout vkDestroyDescriptorSetLayout=nullptr;
    PFN_vkDestroyDevice vkDestroyDevice=nullptr;
    PFN_vkDestroyFence vkDestroyFence=nullptr;
    PFN_vkDestroyImage vkDestroyImage=nullptr;
    PFN_vkDestroyImageView vkDestroyImageView=nullptr;
    PFN_vkDestroyInstance vkDestroyInstance=nullptr;
    PFN_vkDestroyPipeline vkDestroyPipeline=nullptr;
    PFN_vkDestroyPipelineCache vkDestroyPipelineCache=nullptr;
    PFN_vkDestroyPipelineLayout vkDestroyPipelineLayout=nullptr;
    PFN_vkDestroySemaphore vkDestroySemaphore=nullptr;
    PFN_vkDestroyShaderModule vkDestroyShaderModule=nullptr;
    PFN_vkDeviceWaitIdle vkDeviceWaitIdle=nullptr;
    PFN_vkEndCommandBuffer vkEndCommandBuffer=nullptr;
    PFN_vkEnumeratePhysicalDevices vkEnumeratePhysicalDevices=nullptr;
    PFN_vkFreeMemory vkFreeMemory=nullptr;
    PFN_vkGetBufferDeviceAddress vkGetBufferDeviceAddress=nullptr;
    PFN_vkGetBufferMemoryRequirements vkGetBufferMemoryRequirements=nullptr;
    PFN_vkGetDeviceProcAddr vkGetDeviceProcAddr=nullptr;
    PFN_vkGetDeviceQueue vkGetDeviceQueue=nullptr;
    PFN_vkGetImageMemoryRequirements vkGetImageMemoryRequirements=nullptr;
    PFN_vkGetPhysicalDeviceExternalSemaphoreProperties vkGetPhysicalDeviceExternalSemaphoreProperties=nullptr;
    PFN_vkGetPhysicalDeviceFeatures2 vkGetPhysicalDeviceFeatures2=nullptr;
    PFN_vkGetPhysicalDeviceImageFormatProperties2 vkGetPhysicalDeviceImageFormatProperties2=nullptr;
    PFN_vkGetPhysicalDeviceMemoryProperties vkGetPhysicalDeviceMemoryProperties=nullptr;
    PFN_vkGetPhysicalDeviceProperties2 vkGetPhysicalDeviceProperties2=nullptr;
    PFN_vkGetPhysicalDeviceQueueFamilyProperties vkGetPhysicalDeviceQueueFamilyProperties=nullptr;
    PFN_vkGetPipelineCacheData vkGetPipelineCacheData=nullptr;
    PFN_vkMapMemory vkMapMemory=nullptr;
    PFN_vkQueueSubmit vkQueueSubmit=nullptr;
    PFN_vkResetCommandBuffer vkResetCommandBuffer=nullptr;
    PFN_vkResetFences vkResetFences=nullptr;
    PFN_vkUnmapMemory vkUnmapMemory=nullptr;
    PFN_vkUpdateDescriptorSets vkUpdateDescriptorSets=nullptr;
    PFN_vkWaitForFences vkWaitForFences=nullptr;
    bool deviceLost_=false; void Check(VkResult r, const char* operation) {
        if(r==VK_ERROR_DEVICE_LOST){deviceLost_=true;throw DeviceLostError(std::string(operation)+": VK_ERROR_DEVICE_LOST (GPU execution failed)");}
        if (r != VK_SUCCESS)throw std::runtime_error(std::string(operation) + ": Vulkan " + std::to_string(r));
    }
    template<class T> T Load(const char* name) {
        auto p = reinterpret_cast<T>(vkGetDeviceProcAddr(device_, name));
        if (!p)throw std::runtime_error(std::string("Missing Vulkan function ") + name); return p;
    }
    template<class T> static T LoadGL(const char* name) {
        auto p = reinterpret_cast<T>(glfwGetProcAddress(name));
        if (!p)throw std::runtime_error(std::string("Missing OpenGL interop ") + name); return p;
    }
    void Initialize() {
        loader_=LoadLibraryW(L"vulkan-1.dll");if(!loader_)throw std::runtime_error("Vulkan loader is unavailable");
        vkAllocateCommandBuffers=reinterpret_cast<PFN_vkAllocateCommandBuffers>(GetProcAddress(loader_,"vkAllocateCommandBuffers"));if(!vkAllocateCommandBuffers)throw std::runtime_error("Vulkan loader lacks vkAllocateCommandBuffers");
        vkAllocateDescriptorSets=reinterpret_cast<PFN_vkAllocateDescriptorSets>(GetProcAddress(loader_,"vkAllocateDescriptorSets"));if(!vkAllocateDescriptorSets)throw std::runtime_error("Vulkan loader lacks vkAllocateDescriptorSets");
        vkAllocateMemory=reinterpret_cast<PFN_vkAllocateMemory>(GetProcAddress(loader_,"vkAllocateMemory"));if(!vkAllocateMemory)throw std::runtime_error("Vulkan loader lacks vkAllocateMemory");
        vkBeginCommandBuffer=reinterpret_cast<PFN_vkBeginCommandBuffer>(GetProcAddress(loader_,"vkBeginCommandBuffer"));if(!vkBeginCommandBuffer)throw std::runtime_error("Vulkan loader lacks vkBeginCommandBuffer");
        vkBindBufferMemory=reinterpret_cast<PFN_vkBindBufferMemory>(GetProcAddress(loader_,"vkBindBufferMemory"));if(!vkBindBufferMemory)throw std::runtime_error("Vulkan loader lacks vkBindBufferMemory");
        vkBindImageMemory=reinterpret_cast<PFN_vkBindImageMemory>(GetProcAddress(loader_,"vkBindImageMemory"));if(!vkBindImageMemory)throw std::runtime_error("Vulkan loader lacks vkBindImageMemory");
        vkCmdBindDescriptorSets=reinterpret_cast<PFN_vkCmdBindDescriptorSets>(GetProcAddress(loader_,"vkCmdBindDescriptorSets"));if(!vkCmdBindDescriptorSets)throw std::runtime_error("Vulkan loader lacks vkCmdBindDescriptorSets");
        vkCmdBindPipeline=reinterpret_cast<PFN_vkCmdBindPipeline>(GetProcAddress(loader_,"vkCmdBindPipeline"));if(!vkCmdBindPipeline)throw std::runtime_error("Vulkan loader lacks vkCmdBindPipeline");
        vkCmdDispatch=reinterpret_cast<PFN_vkCmdDispatch>(GetProcAddress(loader_,"vkCmdDispatch"));if(!vkCmdDispatch)throw std::runtime_error("Vulkan loader lacks vkCmdDispatch");
        vkCmdPipelineBarrier=reinterpret_cast<PFN_vkCmdPipelineBarrier>(GetProcAddress(loader_,"vkCmdPipelineBarrier"));if(!vkCmdPipelineBarrier)throw std::runtime_error("Vulkan loader lacks vkCmdPipelineBarrier");
        vkCreateBuffer=reinterpret_cast<PFN_vkCreateBuffer>(GetProcAddress(loader_,"vkCreateBuffer"));if(!vkCreateBuffer)throw std::runtime_error("Vulkan loader lacks vkCreateBuffer");
        vkCreateCommandPool=reinterpret_cast<PFN_vkCreateCommandPool>(GetProcAddress(loader_,"vkCreateCommandPool"));if(!vkCreateCommandPool)throw std::runtime_error("Vulkan loader lacks vkCreateCommandPool");
        vkCreateComputePipelines=reinterpret_cast<PFN_vkCreateComputePipelines>(GetProcAddress(loader_,"vkCreateComputePipelines"));if(!vkCreateComputePipelines)throw std::runtime_error("Vulkan loader lacks vkCreateComputePipelines");
        vkCreateDescriptorPool=reinterpret_cast<PFN_vkCreateDescriptorPool>(GetProcAddress(loader_,"vkCreateDescriptorPool"));if(!vkCreateDescriptorPool)throw std::runtime_error("Vulkan loader lacks vkCreateDescriptorPool");
        vkCreateDescriptorSetLayout=reinterpret_cast<PFN_vkCreateDescriptorSetLayout>(GetProcAddress(loader_,"vkCreateDescriptorSetLayout"));if(!vkCreateDescriptorSetLayout)throw std::runtime_error("Vulkan loader lacks vkCreateDescriptorSetLayout");
        vkCreateDevice=reinterpret_cast<PFN_vkCreateDevice>(GetProcAddress(loader_,"vkCreateDevice"));if(!vkCreateDevice)throw std::runtime_error("Vulkan loader lacks vkCreateDevice");
        vkCreateFence=reinterpret_cast<PFN_vkCreateFence>(GetProcAddress(loader_,"vkCreateFence"));if(!vkCreateFence)throw std::runtime_error("Vulkan loader lacks vkCreateFence");
        vkCreateImage=reinterpret_cast<PFN_vkCreateImage>(GetProcAddress(loader_,"vkCreateImage"));if(!vkCreateImage)throw std::runtime_error("Vulkan loader lacks vkCreateImage");
        vkCreateImageView=reinterpret_cast<PFN_vkCreateImageView>(GetProcAddress(loader_,"vkCreateImageView"));if(!vkCreateImageView)throw std::runtime_error("Vulkan loader lacks vkCreateImageView");
        vkCreateInstance=reinterpret_cast<PFN_vkCreateInstance>(GetProcAddress(loader_,"vkCreateInstance"));if(!vkCreateInstance)throw std::runtime_error("Vulkan loader lacks vkCreateInstance");
        vkCreatePipelineCache=reinterpret_cast<PFN_vkCreatePipelineCache>(GetProcAddress(loader_,"vkCreatePipelineCache"));if(!vkCreatePipelineCache)throw std::runtime_error("Vulkan loader lacks vkCreatePipelineCache");
        vkCreatePipelineLayout=reinterpret_cast<PFN_vkCreatePipelineLayout>(GetProcAddress(loader_,"vkCreatePipelineLayout"));if(!vkCreatePipelineLayout)throw std::runtime_error("Vulkan loader lacks vkCreatePipelineLayout");
        vkCreateSemaphore=reinterpret_cast<PFN_vkCreateSemaphore>(GetProcAddress(loader_,"vkCreateSemaphore"));if(!vkCreateSemaphore)throw std::runtime_error("Vulkan loader lacks vkCreateSemaphore");
        vkCreateShaderModule=reinterpret_cast<PFN_vkCreateShaderModule>(GetProcAddress(loader_,"vkCreateShaderModule"));if(!vkCreateShaderModule)throw std::runtime_error("Vulkan loader lacks vkCreateShaderModule");
        vkDestroyBuffer=reinterpret_cast<PFN_vkDestroyBuffer>(GetProcAddress(loader_,"vkDestroyBuffer"));if(!vkDestroyBuffer)throw std::runtime_error("Vulkan loader lacks vkDestroyBuffer");
        vkDestroyCommandPool=reinterpret_cast<PFN_vkDestroyCommandPool>(GetProcAddress(loader_,"vkDestroyCommandPool"));if(!vkDestroyCommandPool)throw std::runtime_error("Vulkan loader lacks vkDestroyCommandPool");
        vkDestroyDescriptorPool=reinterpret_cast<PFN_vkDestroyDescriptorPool>(GetProcAddress(loader_,"vkDestroyDescriptorPool"));if(!vkDestroyDescriptorPool)throw std::runtime_error("Vulkan loader lacks vkDestroyDescriptorPool");
        vkDestroyDescriptorSetLayout=reinterpret_cast<PFN_vkDestroyDescriptorSetLayout>(GetProcAddress(loader_,"vkDestroyDescriptorSetLayout"));if(!vkDestroyDescriptorSetLayout)throw std::runtime_error("Vulkan loader lacks vkDestroyDescriptorSetLayout");
        vkDestroyDevice=reinterpret_cast<PFN_vkDestroyDevice>(GetProcAddress(loader_,"vkDestroyDevice"));if(!vkDestroyDevice)throw std::runtime_error("Vulkan loader lacks vkDestroyDevice");
        vkDestroyFence=reinterpret_cast<PFN_vkDestroyFence>(GetProcAddress(loader_,"vkDestroyFence"));if(!vkDestroyFence)throw std::runtime_error("Vulkan loader lacks vkDestroyFence");
        vkDestroyImage=reinterpret_cast<PFN_vkDestroyImage>(GetProcAddress(loader_,"vkDestroyImage"));if(!vkDestroyImage)throw std::runtime_error("Vulkan loader lacks vkDestroyImage");
        vkDestroyImageView=reinterpret_cast<PFN_vkDestroyImageView>(GetProcAddress(loader_,"vkDestroyImageView"));if(!vkDestroyImageView)throw std::runtime_error("Vulkan loader lacks vkDestroyImageView");
        vkDestroyInstance=reinterpret_cast<PFN_vkDestroyInstance>(GetProcAddress(loader_,"vkDestroyInstance"));if(!vkDestroyInstance)throw std::runtime_error("Vulkan loader lacks vkDestroyInstance");
        vkDestroyPipeline=reinterpret_cast<PFN_vkDestroyPipeline>(GetProcAddress(loader_,"vkDestroyPipeline"));if(!vkDestroyPipeline)throw std::runtime_error("Vulkan loader lacks vkDestroyPipeline");
        vkDestroyPipelineCache=reinterpret_cast<PFN_vkDestroyPipelineCache>(GetProcAddress(loader_,"vkDestroyPipelineCache"));if(!vkDestroyPipelineCache)throw std::runtime_error("Vulkan loader lacks vkDestroyPipelineCache");
        vkDestroyPipelineLayout=reinterpret_cast<PFN_vkDestroyPipelineLayout>(GetProcAddress(loader_,"vkDestroyPipelineLayout"));if(!vkDestroyPipelineLayout)throw std::runtime_error("Vulkan loader lacks vkDestroyPipelineLayout");
        vkDestroySemaphore=reinterpret_cast<PFN_vkDestroySemaphore>(GetProcAddress(loader_,"vkDestroySemaphore"));if(!vkDestroySemaphore)throw std::runtime_error("Vulkan loader lacks vkDestroySemaphore");
        vkDestroyShaderModule=reinterpret_cast<PFN_vkDestroyShaderModule>(GetProcAddress(loader_,"vkDestroyShaderModule"));if(!vkDestroyShaderModule)throw std::runtime_error("Vulkan loader lacks vkDestroyShaderModule");
        vkDeviceWaitIdle=reinterpret_cast<PFN_vkDeviceWaitIdle>(GetProcAddress(loader_,"vkDeviceWaitIdle"));if(!vkDeviceWaitIdle)throw std::runtime_error("Vulkan loader lacks vkDeviceWaitIdle");
        vkEndCommandBuffer=reinterpret_cast<PFN_vkEndCommandBuffer>(GetProcAddress(loader_,"vkEndCommandBuffer"));if(!vkEndCommandBuffer)throw std::runtime_error("Vulkan loader lacks vkEndCommandBuffer");
        vkEnumeratePhysicalDevices=reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(GetProcAddress(loader_,"vkEnumeratePhysicalDevices"));if(!vkEnumeratePhysicalDevices)throw std::runtime_error("Vulkan loader lacks vkEnumeratePhysicalDevices");
        vkFreeMemory=reinterpret_cast<PFN_vkFreeMemory>(GetProcAddress(loader_,"vkFreeMemory"));if(!vkFreeMemory)throw std::runtime_error("Vulkan loader lacks vkFreeMemory");
        vkGetBufferDeviceAddress=reinterpret_cast<PFN_vkGetBufferDeviceAddress>(GetProcAddress(loader_,"vkGetBufferDeviceAddress"));if(!vkGetBufferDeviceAddress)throw std::runtime_error("Vulkan loader lacks vkGetBufferDeviceAddress");
        vkGetBufferMemoryRequirements=reinterpret_cast<PFN_vkGetBufferMemoryRequirements>(GetProcAddress(loader_,"vkGetBufferMemoryRequirements"));if(!vkGetBufferMemoryRequirements)throw std::runtime_error("Vulkan loader lacks vkGetBufferMemoryRequirements");
        vkGetDeviceProcAddr=reinterpret_cast<PFN_vkGetDeviceProcAddr>(GetProcAddress(loader_,"vkGetDeviceProcAddr"));if(!vkGetDeviceProcAddr)throw std::runtime_error("Vulkan loader lacks vkGetDeviceProcAddr");
        vkGetDeviceQueue=reinterpret_cast<PFN_vkGetDeviceQueue>(GetProcAddress(loader_,"vkGetDeviceQueue"));if(!vkGetDeviceQueue)throw std::runtime_error("Vulkan loader lacks vkGetDeviceQueue");
        vkGetImageMemoryRequirements=reinterpret_cast<PFN_vkGetImageMemoryRequirements>(GetProcAddress(loader_,"vkGetImageMemoryRequirements"));if(!vkGetImageMemoryRequirements)throw std::runtime_error("Vulkan loader lacks vkGetImageMemoryRequirements");
        vkGetPhysicalDeviceExternalSemaphoreProperties=reinterpret_cast<PFN_vkGetPhysicalDeviceExternalSemaphoreProperties>(GetProcAddress(loader_,"vkGetPhysicalDeviceExternalSemaphoreProperties"));if(!vkGetPhysicalDeviceExternalSemaphoreProperties)throw std::runtime_error("Vulkan loader lacks vkGetPhysicalDeviceExternalSemaphoreProperties");
        vkGetPhysicalDeviceFeatures2=reinterpret_cast<PFN_vkGetPhysicalDeviceFeatures2>(GetProcAddress(loader_,"vkGetPhysicalDeviceFeatures2"));if(!vkGetPhysicalDeviceFeatures2)throw std::runtime_error("Vulkan loader lacks vkGetPhysicalDeviceFeatures2");
        vkGetPhysicalDeviceImageFormatProperties2=reinterpret_cast<PFN_vkGetPhysicalDeviceImageFormatProperties2>(GetProcAddress(loader_,"vkGetPhysicalDeviceImageFormatProperties2"));if(!vkGetPhysicalDeviceImageFormatProperties2)throw std::runtime_error("Vulkan loader lacks vkGetPhysicalDeviceImageFormatProperties2");
        vkGetPhysicalDeviceMemoryProperties=reinterpret_cast<PFN_vkGetPhysicalDeviceMemoryProperties>(GetProcAddress(loader_,"vkGetPhysicalDeviceMemoryProperties"));if(!vkGetPhysicalDeviceMemoryProperties)throw std::runtime_error("Vulkan loader lacks vkGetPhysicalDeviceMemoryProperties");
        vkGetPhysicalDeviceProperties2=reinterpret_cast<PFN_vkGetPhysicalDeviceProperties2>(GetProcAddress(loader_,"vkGetPhysicalDeviceProperties2"));if(!vkGetPhysicalDeviceProperties2)throw std::runtime_error("Vulkan loader lacks vkGetPhysicalDeviceProperties2");
        vkGetPhysicalDeviceQueueFamilyProperties=reinterpret_cast<PFN_vkGetPhysicalDeviceQueueFamilyProperties>(GetProcAddress(loader_,"vkGetPhysicalDeviceQueueFamilyProperties"));if(!vkGetPhysicalDeviceQueueFamilyProperties)throw std::runtime_error("Vulkan loader lacks vkGetPhysicalDeviceQueueFamilyProperties");
        vkGetPipelineCacheData=reinterpret_cast<PFN_vkGetPipelineCacheData>(GetProcAddress(loader_,"vkGetPipelineCacheData"));if(!vkGetPipelineCacheData)throw std::runtime_error("Vulkan loader lacks vkGetPipelineCacheData");
        vkMapMemory=reinterpret_cast<PFN_vkMapMemory>(GetProcAddress(loader_,"vkMapMemory"));if(!vkMapMemory)throw std::runtime_error("Vulkan loader lacks vkMapMemory");
        vkQueueSubmit=reinterpret_cast<PFN_vkQueueSubmit>(GetProcAddress(loader_,"vkQueueSubmit"));if(!vkQueueSubmit)throw std::runtime_error("Vulkan loader lacks vkQueueSubmit");
        vkResetCommandBuffer=reinterpret_cast<PFN_vkResetCommandBuffer>(GetProcAddress(loader_,"vkResetCommandBuffer"));if(!vkResetCommandBuffer)throw std::runtime_error("Vulkan loader lacks vkResetCommandBuffer");
        vkResetFences=reinterpret_cast<PFN_vkResetFences>(GetProcAddress(loader_,"vkResetFences"));if(!vkResetFences)throw std::runtime_error("Vulkan loader lacks vkResetFences");
        vkUnmapMemory=reinterpret_cast<PFN_vkUnmapMemory>(GetProcAddress(loader_,"vkUnmapMemory"));if(!vkUnmapMemory)throw std::runtime_error("Vulkan loader lacks vkUnmapMemory");
        vkUpdateDescriptorSets=reinterpret_cast<PFN_vkUpdateDescriptorSets>(GetProcAddress(loader_,"vkUpdateDescriptorSets"));if(!vkUpdateDescriptorSets)throw std::runtime_error("Vulkan loader lacks vkUpdateDescriptorSets");
        vkWaitForFences=reinterpret_cast<PFN_vkWaitForFences>(GetProcAddress(loader_,"vkWaitForFences"));if(!vkWaitForFences)throw std::runtime_error("Vulkan loader lacks vkWaitForFences");
        if (!glfwExtensionSupported("GL_EXT_memory_object_win32") || !glfwExtensionSupported("GL_EXT_semaphore_win32"))throw std::runtime_error("OpenGL external memory/semaphore extensions missing");
        glCreateMemory_ = LoadGL<decltype(glCreateMemory_)>("glCreateMemoryObjectsEXT");
        glDeleteMemory_ = LoadGL<decltype(glDeleteMemory_)>("glDeleteMemoryObjectsEXT");
        glImportMemory_ = LoadGL<decltype(glImportMemory_)>("glImportMemoryWin32HandleEXT");
        glMemoryParameter_ = LoadGL<decltype(glMemoryParameter_)>("glMemoryObjectParameterivEXT");
        glStorageMemory_ = LoadGL<decltype(glStorageMemory_)>("glTexStorageMem3DEXT");
        glGenSemaphores_ = LoadGL<decltype(glGenSemaphores_)>("glGenSemaphoresEXT");
        glDeleteSemaphores_ = LoadGL<decltype(glDeleteSemaphores_)>("glDeleteSemaphoresEXT");
        glImportSemaphore_ = LoadGL<decltype(glImportSemaphore_)>("glImportSemaphoreWin32HandleEXT");
        glWaitSemaphore_ = LoadGL<decltype(glWaitSemaphore_)>("glWaitSemaphoreEXT");
        glSignalSemaphore_ = LoadGL<decltype(glSignalSemaphore_)>("glSignalSemaphoreEXT");
        auto getLuid = LoadGL<void(APIENTRY*)(GLenum, GLubyte*)>("glGetUnsignedBytevEXT");
        std::array<GLubyte, VK_LUID_SIZE> luid{}; getLuid(0x9599, luid.data());
        VkApplicationInfo app{ VK_STRUCTURE_TYPE_APPLICATION_INFO }; app.pApplicationName = "3DGameEngine Reflections"; app.apiVersion = VK_API_VERSION_1_2;
        VkInstanceCreateInfo info{ VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO }; info.pApplicationInfo = &app;
        Check(vkCreateInstance(&info, nullptr, &instance_), "create Vulkan instance");
        uint32_t count = 0; Check(vkEnumeratePhysicalDevices(instance_, &count, nullptr), "enumerate adapters");
        std::vector<VkPhysicalDevice> devices(count); Check(vkEnumeratePhysicalDevices(instance_, &count, devices.data()), "enumerate adapters");
        for (auto d : devices) {
            VkPhysicalDeviceIDProperties id{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES };
            VkPhysicalDeviceProperties2 props{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2 }; props.pNext = &id; vkGetPhysicalDeviceProperties2(d, &props);
            if (id.deviceLUIDValid && std::memcmp(id.deviceLUID, luid.data(), luid.size()) == 0) { physical_ = d; deviceName_ = props.properties.deviceName;
                const auto vendor=props.properties.vendorID;
                dedicated_=(vendor==0x10de && (deviceName_.find("RTX")!=std::string::npos)) ||
                    (vendor==0x1002 && (deviceName_.find("RX 6")!=std::string::npos || deviceName_.find("RX 7")!=std::string::npos || deviceName_.find("RX 9")!=std::string::npos)) ||
                    (vendor==0x8086 && deviceName_.find("Arc")!=std::string::npos);
                break; }
        }
        if (!physical_)throw std::runtime_error("No Vulkan adapter matching the OpenGL device");
        VkPhysicalDeviceExternalImageFormatInfo externalImage{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_IMAGE_FORMAT_INFO };
        externalImage.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_WIN32_BIT;
        VkPhysicalDeviceImageFormatInfo2 imageQuery{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2 };
        imageQuery.pNext = &externalImage; imageQuery.format = VK_FORMAT_R32G32B32A32_SFLOAT; imageQuery.type = VK_IMAGE_TYPE_2D;
        imageQuery.tiling = VK_IMAGE_TILING_OPTIMAL; imageQuery.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        VkExternalImageFormatProperties externalProperties{ VK_STRUCTURE_TYPE_EXTERNAL_IMAGE_FORMAT_PROPERTIES };
        VkImageFormatProperties2 imageProperties{ VK_STRUCTURE_TYPE_IMAGE_FORMAT_PROPERTIES_2 }; imageProperties.pNext = &externalProperties;
        Check(vkGetPhysicalDeviceImageFormatProperties2(physical_, &imageQuery, &imageProperties), "query shared image support");
        if (!(externalProperties.externalMemoryProperties.externalMemoryFeatures & VK_EXTERNAL_MEMORY_FEATURE_EXPORTABLE_BIT) || imageProperties.imageFormatProperties.maxArrayLayers < 6)
            throw std::runtime_error("Shared HDR image format is unsupported");
        VkPhysicalDeviceExternalSemaphoreInfo semaphoreQuery{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_SEMAPHORE_INFO };
        semaphoreQuery.handleType = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_WIN32_BIT;
        VkExternalSemaphoreProperties semaphoreProperties{ VK_STRUCTURE_TYPE_EXTERNAL_SEMAPHORE_PROPERTIES };
        vkGetPhysicalDeviceExternalSemaphoreProperties(physical_, &semaphoreQuery, &semaphoreProperties);
        if (!(semaphoreProperties.externalSemaphoreFeatures & VK_EXTERNAL_SEMAPHORE_FEATURE_EXPORTABLE_BIT))throw std::runtime_error("Shared GPU synchronization is unsupported");
        VkPhysicalDeviceDescriptorIndexingFeatures indexing{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES};
        VkPhysicalDeviceRayQueryFeaturesKHR ray{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR };ray.pNext=&indexing;
        VkPhysicalDeviceAccelerationStructureFeaturesKHR acceleration{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR }; acceleration.pNext = &ray;
        VkPhysicalDeviceBufferDeviceAddressFeatures address{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES }; address.pNext = &acceleration;
        VkPhysicalDeviceFeatures2 features{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 }; features.pNext = &address; vkGetPhysicalDeviceFeatures2(physical_, &features);
        if (!ray.rayQuery || !acceleration.accelerationStructure || !address.bufferDeviceAddress)throw std::runtime_error("Vulkan ray queries are unsupported");
        VkPhysicalDeviceProperties2 sampledProperties{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};vkGetPhysicalDeviceProperties2(physical_,&sampledProperties);
        sampledTexturesSupported_=indexing.shaderSampledImageArrayNonUniformIndexing&&features.features.shaderSampledImageArrayDynamicIndexing&&sampledProperties.properties.limits.maxPerStageDescriptorSampledImages>=SampledTextureCapacity&&sampledProperties.properties.limits.maxDescriptorSetSampledImages>=SampledTextureCapacity&&sampledProperties.properties.limits.maxPerStageDescriptorSamplers>=RaySamplerCount&&sampledProperties.properties.limits.maxDescriptorSetSamplers>=RaySamplerCount;
        indexing={VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES};indexing.shaderSampledImageArrayNonUniformIndexing=sampledTexturesSupported_;
        ray = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR }; ray.rayQuery = true;ray.pNext=&indexing;
        acceleration = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR }; acceleration.pNext = &ray; acceleration.accelerationStructure = true;
        address = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES }; address.pNext = &acceleration; address.bufferDeviceAddress = true;
        uint32_t queues = 0; vkGetPhysicalDeviceQueueFamilyProperties(physical_, &queues, nullptr);
        std::vector<VkQueueFamilyProperties> families(queues); vkGetPhysicalDeviceQueueFamilyProperties(physical_, &queues, families.data());
        family_ = UINT32_MAX;
        for (uint32_t i = 0; i < queues; ++i)if (families[i].queueFlags & VK_QUEUE_COMPUTE_BIT) { family_ = i; break; }
        if (family_ == UINT32_MAX)throw std::runtime_error("No Vulkan compute queue");
        float priority = 1;
        VkDeviceQueueCreateInfo queue{ VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO }; queue.queueFamilyIndex = family_; queue.queueCount = 1; queue.pQueuePriorities = &priority;
        const char* extensions[] = { VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME,VK_KHR_RAY_QUERY_EXTENSION_NAME,VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME,VK_KHR_EXTERNAL_MEMORY_WIN32_EXTENSION_NAME,VK_KHR_EXTERNAL_SEMAPHORE_WIN32_EXTENSION_NAME };
        VkPhysicalDeviceFeatures coreFeatures{};coreFeatures.shaderSampledImageArrayDynamicIndexing=sampledTexturesSupported_;
#if defined(ENGINE_NRD)
        nrdSupported_=features.features.shaderStorageImageExtendedFormats&&features.features.shaderStorageImageWriteWithoutFormat;
        coreFeatures.shaderStorageImageExtendedFormats=features.features.shaderStorageImageExtendedFormats;
        coreFeatures.shaderStorageImageWriteWithoutFormat=features.features.shaderStorageImageWriteWithoutFormat;
        coreFeatures.shaderStorageImageReadWithoutFormat=features.features.shaderStorageImageReadWithoutFormat;
#endif
        VkDeviceCreateInfo create{ VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO }; create.pEnabledFeatures=&coreFeatures;create.pNext = &address; create.queueCreateInfoCount = 1; create.pQueueCreateInfos = &queue;
        create.enabledExtensionCount = static_cast<uint32_t>(std::size(extensions)); create.ppEnabledExtensionNames = extensions;
        Check(vkCreateDevice(physical_, &create, nullptr, &device_), "create hardware RT device"); vkGetDeviceQueue(device_, family_, 0, &queue_);
        createAS_ = Load<PFN_vkCreateAccelerationStructureKHR>("vkCreateAccelerationStructureKHR"); destroyAS_ = Load<PFN_vkDestroyAccelerationStructureKHR>("vkDestroyAccelerationStructureKHR");
        getSizes_ = Load<PFN_vkGetAccelerationStructureBuildSizesKHR>("vkGetAccelerationStructureBuildSizesKHR"); buildAS_ = Load<PFN_vkCmdBuildAccelerationStructuresKHR>("vkCmdBuildAccelerationStructuresKHR");
        getASAddress_ = Load<PFN_vkGetAccelerationStructureDeviceAddressKHR>("vkGetAccelerationStructureDeviceAddressKHR");
        getMemoryHandle_ = Load<PFN_vkGetMemoryWin32HandleKHR>("vkGetMemoryWin32HandleKHR"); getSemaphoreHandle_ = Load<PFN_vkGetSemaphoreWin32HandleKHR>("vkGetSemaphoreWin32HandleKHR");
        VkPhysicalDeviceAccelerationStructurePropertiesKHR asProps{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR };
        VkPhysicalDeviceProperties2 props{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2 }; props.pNext = &asProps; vkGetPhysicalDeviceProperties2(physical_, &props);cacheDevice_=props.properties;
        timestampBits_=families[family_].timestampValidBits;timestampPeriod_=props.properties.limits.timestampPeriod;
        if(timestampBits_&&timestampPeriod_>0){
            createQueryPool_=Load<PFN_vkCreateQueryPool>("vkCreateQueryPool");
            destroyQueryPool_=Load<PFN_vkDestroyQueryPool>("vkDestroyQueryPool");
            resetQueries_=Load<PFN_vkCmdResetQueryPool>("vkCmdResetQueryPool");
            writeTimestamp_=Load<PFN_vkCmdWriteTimestamp>("vkCmdWriteTimestamp");
            queryResults_=Load<PFN_vkGetQueryPoolResults>("vkGetQueryPoolResults");
            VkQueryPoolCreateInfo query{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};query.queryType=VK_QUERY_TYPE_TIMESTAMP;query.queryCount=TimingCount*2;
            // Optional diagnostics must not disable hardware rendering.
            if(createQueryPool_(device_,&query,nullptr,&queryPool_)!=VK_SUCCESS)queryPool_=VK_NULL_HANDLE;
        }
        scratchAlignment_ = asProps.minAccelerationStructureScratchOffsetAlignment; storageLimit_ = props.properties.limits.maxStorageBufferRange;
        VkCommandPoolCreateInfo pool{ VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO }; pool.queueFamilyIndex = family_; pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        Check(vkCreateCommandPool(device_, &pool, nullptr, &commandPool_), "create command pool");
        VkCommandBufferAllocateInfo command{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO }; command.commandPool = commandPool_; command.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY; command.commandBufferCount = 1;
        Check(vkAllocateCommandBuffers(device_, &command, &command_), "allocate commands");
        VkFenceCreateInfo fence{ VK_STRUCTURE_TYPE_FENCE_CREATE_INFO }; Check(vkCreateFence(device_, &fence, nullptr, &fence_), "create fence");
        pushConstants_=Load<PFN_vkCmdPushConstants>("vkCmdPushConstants");dispatchBase_=Load<PFN_vkCmdDispatchBase>("vkCmdDispatchBase");fillBuffer_=Load<PFN_vkCmdFillBuffer>("vkCmdFillBuffer");dispatchIndirect_=Load<PFN_vkCmdDispatchIndirect>("vkCmdDispatchIndirect");
        parameters_ = Allocate(sizeof(Parameters), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, true);
        ddgiProbes_=Allocate(16,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT);
        CreatePipelines();
        std::cout << "Hardware ray tracing active: " << deviceName_ << " (Vulkan Ray Query)\n";
    }
    VkPipeline skinPipeline_=VK_NULL_HANDLE;VkPipelineLayout skinLayout_=VK_NULL_HANDLE;VkDescriptorSetLayout skinDescriptors_=VK_NULL_HANDLE;VkDescriptorPool skinPool_=VK_NULL_HANDLE;
    std::vector<std::pair<int,uint32_t>> skinUpdates_;
    VkPipeline emitterPipeline_=VK_NULL_HANDLE;VkDescriptorSet emitterSet_=VK_NULL_HANDLE;Buffer emitterScratch_;uint32_t emitterOffset_=0,emitterCount_=0;
    void ReleaseMesh(Mesh& mesh){ReleaseSoftPositions(mesh);Release(mesh.structure);Release(mesh.vertices);Release(mesh.skinBind);Release(mesh.skinStaging);Release(mesh.skinBones);if(mesh.skinSet&&skinPool_)Load<PFN_vkFreeDescriptorSets>("vkFreeDescriptorSets")(device_,skinPool_,1,&mesh.skinSet);mesh.skinSet=VK_NULL_HANDLE;}
    std::vector<GLuint> SoftBuffers()const{std::vector<GLuint> buffers;for(const auto& [root,mesh]:meshes_)if(mesh.softBuffer)buffers.push_back(mesh.softBuffer);return buffers;}
    void SoftOwnership(bool acquire){
        std::vector<VkBufferMemoryBarrier> barriers;
        for(const auto& [root,mesh]:meshes_)if(mesh.softBuffer){VkBufferMemoryBarrier b{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};b.buffer=mesh.skinBones.handle;b.size=VK_WHOLE_SIZE;b.srcQueueFamilyIndex=acquire?VK_QUEUE_FAMILY_EXTERNAL:family_;b.dstQueueFamilyIndex=acquire?family_:VK_QUEUE_FAMILY_EXTERNAL;b.srcAccessMask=acquire?0:VK_ACCESS_SHADER_READ_BIT;b.dstAccessMask=acquire?VK_ACCESS_SHADER_READ_BIT:0;barriers.push_back(b);}
        if(!barriers.empty())vkCmdPipelineBarrier(command_,acquire?VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT:VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,acquire?VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT:VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,0,0,nullptr,uint32_t(barriers.size()),barriers.data(),0,nullptr);
    }
    void ReleaseSoftPositions(Mesh& mesh){
        if(mesh.softBuffer){glFinish();gl::DeleteBuffers(1,&mesh.softBuffer);mesh.softBuffer=0;}
        if(mesh.softMemory){glDeleteMemory_(1,&mesh.softMemory);mesh.softMemory=0;}
        if(mesh.softHandle){CloseHandle(mesh.softHandle);mesh.softHandle=nullptr;}
    }
    void CreateSoftPositions(Mesh& mesh,VkDeviceSize bytes){
        auto& b=mesh.skinBones;b.size=bytes;
        VkExternalMemoryBufferCreateInfo external{VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO};external.handleTypes=VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_WIN32_BIT;
        VkBufferCreateInfo create{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};create.pNext=&external;create.size=bytes;create.usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        Check(vkCreateBuffer(device_,&create,nullptr,&b.handle),"create shared soft positions");
        VkMemoryRequirements requirements;vkGetBufferMemoryRequirements(device_,b.handle,&requirements);b.allocation=requirements.size;
        VkPhysicalDeviceMemoryProperties memory;vkGetPhysicalDeviceMemoryProperties(physical_,&memory);uint32_t type=UINT32_MAX;
        for(uint32_t i=0;i<memory.memoryTypeCount;++i)if((requirements.memoryTypeBits&(1u<<i))&&(memory.memoryTypes[i].propertyFlags&VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)){type=i;break;}
        if(type==UINT32_MAX)throw std::runtime_error("No shared soft-body memory type");
        VkMemoryDedicatedAllocateInfo dedicated{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO};dedicated.buffer=b.handle;
        VkExportMemoryAllocateInfo exportInfo{VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO};exportInfo.handleTypes=external.handleTypes;exportInfo.pNext=&dedicated;
        VkMemoryAllocateInfo allocate{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};allocate.pNext=&exportInfo;allocate.allocationSize=requirements.size;allocate.memoryTypeIndex=type;
        Check(vkAllocateMemory(device_,&allocate,nullptr,&b.memory),"allocate shared soft positions");Check(vkBindBufferMemory(device_,b.handle,b.memory,0),"bind shared soft positions");
        VkMemoryGetWin32HandleInfoKHR info{VK_STRUCTURE_TYPE_MEMORY_GET_WIN32_HANDLE_INFO_KHR};info.memory=b.memory;info.handleType=VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_WIN32_BIT;Check(getMemoryHandle_(device_,&info,&mesh.softHandle),"export soft position memory");
        glCreateMemory_(1,&mesh.softMemory);GLint dedicatedMemory=GL_TRUE;glMemoryParameter_(mesh.softMemory,0x9581,&dedicatedMemory);glImportMemory_(mesh.softMemory,requirements.size,0x9587,mesh.softHandle);
        gl::GenBuffers(1,&mesh.softBuffer);const auto storage=LoadGL<void(APIENTRY*)(GLuint,std::ptrdiff_t,GLuint,uint64_t)>("glNamedBufferStorageMemEXT");storage(mesh.softBuffer,std::ptrdiff_t(bytes),mesh.softMemory,0);CheckGlInterop("import shared soft positions");
        // The first GL copy happens before the frame semaphore is signalled.
        Begin();VkBufferMemoryBarrier release{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};release.buffer=b.handle;release.size=VK_WHOLE_SIZE;release.srcQueueFamilyIndex=family_;release.dstQueueFamilyIndex=VK_QUEUE_FAMILY_EXTERNAL;
        vkCmdPipelineBarrier(command_,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,0,0,nullptr,1,&release,0,nullptr);Finish();
    }
    VkAccelerationStructureGeometryKHR SkinGeometry(const Mesh& mesh){VkAccelerationStructureGeometryKHR geometry{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};geometry.geometryType=VK_GEOMETRY_TYPE_TRIANGLES_KHR;geometry.flags=VK_GEOMETRY_OPAQUE_BIT_KHR;auto& t=geometry.geometry.triangles;t.sType=VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;t.vertexFormat=VK_FORMAT_R32G32B32_SFLOAT;t.vertexData.deviceAddress=Address(mesh.vertices);t.vertexStride=sizeof(glm::vec4);t.maxVertex=mesh.skinTriangles*3-1;t.indexType=VK_INDEX_TYPE_NONE_KHR;return geometry;}
    void ReserveScratch(const VkAccelerationStructureGeometryKHR& geometry,uint32_t count,bool top){VkAccelerationStructureBuildGeometryInfoKHR info{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};info.type=top?VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR:VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;info.flags=VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR|VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_UPDATE_BIT_KHR;info.geometryCount=1;info.pGeometries=&geometry;VkAccelerationStructureBuildSizesInfoKHR sizes{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};getSizes_(device_,VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR,&info,&count,&sizes);const auto needed=std::max(sizes.buildScratchSize,sizes.updateScratchSize)+scratchAlignment_;if(scratch_.size<needed){Release(scratch_);scratch_=Allocate(needed,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT);}}
    std::vector<VkDeviceSize> ReserveSkinBatch(){
        std::vector<VkDeviceSize> offsets;VkDeviceSize total=0;
        for(const auto& [root,joints]:skinUpdates_){const auto& mesh=meshes_.at(root);auto geometry=SkinGeometry(mesh);
            VkAccelerationStructureBuildGeometryInfoKHR info{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};info.type=VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;info.flags=VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR|VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_UPDATE_BIT_KHR;info.geometryCount=1;info.pGeometries=&geometry;
            VkAccelerationStructureBuildSizesInfoKHR sizes{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};getSizes_(device_,VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR,&info,&mesh.skinTriangles,&sizes);
            offsets.push_back(total);total+=(std::max(sizes.buildScratchSize,sizes.updateScratchSize)+scratchAlignment_-1)&~(VkDeviceSize(scratchAlignment_)-1);
        }
        if(!offsets.empty()&&scratch_.size<total+scratchAlignment_){Release(scratch_);scratch_=Allocate(total+scratchAlignment_,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT);}
        return offsets;
    }
    void EnsureSkinPipeline(){
        if(skinPipeline_)return;
        std::ifstream stream(ResolveShaderFile("RaySkinning.spv"),std::ios::binary|std::ios::ate);if(!stream)throw std::runtime_error("Missing GPU skinning shader");const auto bytes=stream.tellg();if(bytes<=0||bytes%4)throw std::runtime_error("Invalid GPU skinning shader");std::vector<uint32_t> code(std::size_t(bytes)/4);stream.seekg(0);stream.read(reinterpret_cast<char*>(code.data()),bytes);
        std::array<VkDescriptorSetLayoutBinding,4> bindings{};for(uint32_t i=0;i<4;++i)bindings[i]={i,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr};VkDescriptorSetLayoutCreateInfo descriptors{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};descriptors.bindingCount=4;descriptors.pBindings=bindings.data();Check(vkCreateDescriptorSetLayout(device_,&descriptors,nullptr,&skinDescriptors_),"create skin descriptors");
        VkPushConstantRange push{VK_SHADER_STAGE_COMPUTE_BIT,0,16};VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};layout.setLayoutCount=1;layout.pSetLayouts=&skinDescriptors_;layout.pushConstantRangeCount=1;layout.pPushConstantRanges=&push;Check(vkCreatePipelineLayout(device_,&layout,nullptr,&skinLayout_),"create skin layout");
        VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,16384};VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};pool.flags=VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;pool.maxSets=4096;pool.poolSizeCount=1;pool.pPoolSizes=&size;Check(vkCreateDescriptorPool(device_,&pool,nullptr,&skinPool_),"create skin pool");
        VkShaderModuleCreateInfo moduleInfo{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};moduleInfo.codeSize=code.size()*4;moduleInfo.pCode=code.data();VkShaderModule module=VK_NULL_HANDLE;Check(vkCreateShaderModule(device_,&moduleInfo,nullptr,&module),"create skin shader");VkComputePipelineCreateInfo pipeline{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};pipeline.layout=skinLayout_;pipeline.stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};pipeline.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;pipeline.stage.module=module;pipeline.stage.pName="main";const auto result=vkCreateComputePipelines(device_,VK_NULL_HANDLE,1,&pipeline,nullptr,&skinPipeline_);vkDestroyShaderModule(device_,module,nullptr);Check(result,"create skin pipeline");
    }
    Buffer Allocate(VkDeviceSize size, VkBufferUsageFlags usage, bool host = false, bool preferSystemMemory = false) {
        Buffer b; b.size = size;
        VkBufferCreateInfo create{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO }; create.size = size; create.usage = usage;
        Check(vkCreateBuffer(device_, &create, nullptr, &b.handle), "create buffer");
        try {
            VkMemoryRequirements requirements; vkGetBufferMemoryRequirements(device_, b.handle, &requirements); b.allocation = requirements.size;
            VkPhysicalDeviceMemoryProperties memory; vkGetPhysicalDeviceMemoryProperties(physical_, &memory);
            VkMemoryPropertyFlags required = host ? VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
            uint32_t type = UINT32_MAX;
            for (uint32_t i = 0; i < memory.memoryTypeCount; ++i)if ((requirements.memoryTypeBits & (1u << i)) && (memory.memoryTypes[i].propertyFlags & required) == required) {
                if (type == UINT32_MAX)type = i;
                // Transfer staging/readback should prefer system memory, avoiding
                // another VRAM-sized allocation alongside the GPU-only table.
                const bool local=(memory.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)!=0;
                if (local != (host && preferSystemMemory)) { type = i; break; }
            }
            if (type == UINT32_MAX)throw std::runtime_error("No suitable Vulkan memory type");
            VkMemoryAllocateFlagsInfo flags{ VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO }; flags.flags = (usage & VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT) ? VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT : 0;
            VkMemoryAllocateInfo allocation{ VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO }; allocation.pNext = &flags; allocation.allocationSize = requirements.size; allocation.memoryTypeIndex = type;
            Check(vkAllocateMemory(device_, &allocation, nullptr, &b.memory), "allocate GPU memory"); Check(vkBindBufferMemory(device_, b.handle, b.memory, 0), "bind GPU memory");
            if (host)Check(vkMapMemory(device_, b.memory, 0, size, 0, &b.mapped), "map upload buffer");
        }
        catch (...) { Release(b); throw; }
        return b;
    }
    void Release(Buffer& b) {
        if (b.mapped)vkUnmapMemory(device_, b.memory);
        if (b.handle)vkDestroyBuffer(device_, b.handle, nullptr);
        if (b.memory)vkFreeMemory(device_, b.memory, nullptr); b = {};
    }
    void Release(Structure& s) { if (s.handle)destroyAS_(device_, s.handle, nullptr); Release(s.storage); s = {}; }
    VkDeviceAddress Address(const Buffer& b) const {
        VkBufferDeviceAddressInfo info{ VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO }; info.buffer = b.handle; return vkGetBufferDeviceAddress(device_, &info);
    }
    void Wait() { if (pending_) { Check(vkWaitForFences(device_, 1, &fence_, VK_TRUE, UINT64_MAX), "wait GPU"); pending_ = false; CollectTimings(); } }
    void Begin() {
        Wait(); Check(vkResetFences(device_, 1, &fence_), "reset fence"); Check(vkResetCommandBuffer(command_, 0), "reset commands");
        VkCommandBufferBeginInfo begin{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO }; begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT; Check(vkBeginCommandBuffer(command_, &begin), "begin commands");
    }
    void Finish() {
        Check(vkEndCommandBuffer(command_), "end commands"); VkSubmitInfo submit{ VK_STRUCTURE_TYPE_SUBMIT_INFO }; submit.commandBufferCount = 1; submit.pCommandBuffers = &command_;
        Check(vkQueueSubmit(queue_, 1, &submit, fence_), "submit commands"); pending_ = true; Wait();
    }
    void Barrier(VkPipelineStageFlags from, VkAccessFlags source, VkPipelineStageFlags to, VkAccessFlags destination) {
        VkMemoryBarrier barrier{ VK_STRUCTURE_TYPE_MEMORY_BARRIER }; barrier.srcAccessMask = source; barrier.dstAccessMask = destination;
        vkCmdPipelineBarrier(command_, from, to, 0, 1, &barrier, 0, nullptr, 0, nullptr);
    }
    void ReserveStructure(Structure& structure,const VkAccelerationStructureGeometryKHR& geometry,uint32_t count,bool top){
        VkAccelerationStructureBuildGeometryInfoKHR build{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};
        build.type=top?VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR:VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
        build.flags=VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR|VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_UPDATE_BIT_KHR;
        build.geometryCount=1;build.pGeometries=&geometry;
        VkAccelerationStructureBuildSizesInfoKHR sizes{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};
        getSizes_(device_,VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR,&build,&count,&sizes);
        Release(structure);structure.storage=Allocate(sizes.accelerationStructureSize,VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR|VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT);
        VkAccelerationStructureCreateInfoKHR create{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR};
        create.type=build.type;create.buffer=structure.storage.handle;create.size=sizes.accelerationStructureSize;
        Check(createAS_(device_,&create,nullptr,&structure.handle),"reserve acceleration structure");
        VkAccelerationStructureDeviceAddressInfoKHR info{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR};
        info.accelerationStructure=structure.handle;structure.address=getASAddress_(device_,&info);
    }
    void Build(Structure& structure, const VkAccelerationStructureGeometryKHR& geometry, uint32_t count, bool top, bool update, bool recording = false, VkDeviceSize scratchOffset = 0, bool synchronize = true, bool reserved = false) {
        VkAccelerationStructureBuildGeometryInfoKHR build{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR };
        build.type = top ? VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR : VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
        build.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR | VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_UPDATE_BIT_KHR;
        build.mode = update ? VK_BUILD_ACCELERATION_STRUCTURE_MODE_UPDATE_KHR : VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
        build.geometryCount = 1; build.pGeometries = &geometry;
        VkAccelerationStructureBuildSizesInfoKHR sizes{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR };
        getSizes_(device_, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &build, &count, &sizes);
        if (!update&&!reserved) {
            Release(structure); structure.storage = Allocate(sizes.accelerationStructureSize, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT);
            VkAccelerationStructureCreateInfoKHR create{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR }; create.type = build.type; create.buffer = structure.storage.handle; create.size = sizes.accelerationStructureSize;
            Check(createAS_(device_, &create, nullptr, &structure.handle), "create acceleration structure");
            VkAccelerationStructureDeviceAddressInfoKHR info{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR }; info.accelerationStructure = structure.handle; structure.address = getASAddress_(device_, &info);
        }
        VkDeviceSize needed = std::max(sizes.buildScratchSize, sizes.updateScratchSize) + scratchAlignment_;
        if (scratch_.size < needed) { Release(scratch_); scratch_ = Allocate(needed, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT); }
        build.srcAccelerationStructure = update ? structure.handle : VK_NULL_HANDLE; build.dstAccelerationStructure = structure.handle;
        build.scratchData.deviceAddress = ((Address(scratch_) + scratchAlignment_ - 1) & ~(VkDeviceAddress(scratchAlignment_) - 1)) + scratchOffset;
        VkAccelerationStructureBuildRangeInfoKHR range{}; range.primitiveCount = count; const auto* rangePointer = &range;
        if (!recording)Begin();
        if(synchronize)Barrier(VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR | VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR, VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR | VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR);
        buildAS_(command_, 1, &build, &rangePointer);
        if(synchronize)Barrier(VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR);
        if (!recording)Finish();
    }
    #include "RaySampledTextureSupport.inl"
    void CreatePipelines() {
        std::vector<VkDescriptorSetLayoutBinding> bindings(8);
        for (uint32_t i = 0; i < bindings.size(); ++i)bindings[i] = { i,i == 0 ? VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR : i == 6 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER : i == 3 ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr };
        if(sampledTexturesSupported_){bindings.push_back({8,VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,SampledTextureCapacity,VK_SHADER_STAGE_COMPUTE_BIT,nullptr});bindings.push_back({9,VK_DESCRIPTOR_TYPE_SAMPLER,RaySamplerCount,VK_SHADER_STAGE_COMPUTE_BIT,nullptr});}
        bindings.push_back({10,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr});
        VkDescriptorSetLayoutCreateInfo layout{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO }; layout.bindingCount = static_cast<uint32_t>(bindings.size()); layout.pBindings = bindings.data();
        Check(vkCreateDescriptorSetLayout(device_, &layout, nullptr, &descriptorLayout_), "create descriptor layout");
        VkPipelineLayoutCreateInfo pipelineLayout{ VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO }; pipelineLayout.setLayoutCount = 1; pipelineLayout.pSetLayouts = &descriptorLayout_;
        VkPushConstantRange cascadePush{VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(int)};
        pipelineLayout.pushConstantRangeCount=1;pipelineLayout.pPushConstantRanges=&cascadePush;
        Check(vkCreatePipelineLayout(device_, &pipelineLayout, nullptr, &pipelineLayout_), "create pipeline layout");
        std::vector<VkDescriptorPoolSize> sizes{{VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR,1},{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,6},{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,1},{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,1}};if(sampledTexturesSupported_){sizes.push_back({VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,SampledTextureCapacity});sizes.push_back({VK_DESCRIPTOR_TYPE_SAMPLER,RaySamplerCount});}
        VkDescriptorPoolCreateInfo pool{ VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO }; pool.maxSets = 1; pool.poolSizeCount = uint32_t(sizes.size()); pool.pPoolSizes = sizes.data();
        Check(vkCreateDescriptorPool(device_, &pool, nullptr, &descriptorPool_), "create descriptors");
        VkDescriptorSetAllocateInfo allocate{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO }; allocate.descriptorPool = descriptorPool_; allocate.descriptorSetCount = 1; allocate.pSetLayouts = &descriptorLayout_;
        Check(vkAllocateDescriptorSets(device_, &allocate, &descriptorSet_), "allocate descriptors");

        InitializeSampledTextures();InitializeShaderCaches(bindings);
    }
    inline static constexpr std::array<const char*,30> ShaderNames{"RayReflection.spv","RayIndirect.spv","RayTransmission.spv","RayReflectionBasic.spv","RayIndirectBasic.spv","RayReflectionClassic.spv","RayIndirectClassic.spv","RaySoftShadows.spv","RayProbeCascadeTrace.spv","RayProbeCascadeMergeFar.spv","RayProbeCascadeMergeNear.spv","RayProbeCascadeIntegrate.spv","RayProbeCascadeResolve.spv","RayProbeCascadeBounceTrace.spv","RayProbeCascadeBounceIntegrate.spv","RayProbeCascadeBounceResolve.spv","RayProbeCascadePrepare.spv","RayProbeCascRequest.spv","RayProbeCascadeTraceBasic.spv","RayProbeCascadeMergeFarBasic.spv","RayProbeCascadeIntegrateBasic.spv","RayProbeCascadeResolveBasic.spv","RayProbeCascadeBounceTraceBasic.spv","RayProbeCascadePrepareBasic.spv","RayProbeCascadeArgs.spv","RayTransmissionBasic.spv","RayDDGIUpdate.spv","RayDDGIResolve.spv","RayDDGIUpdateBasic.spv","RayDDGIResolveBasic.spv"};
    struct CachedShader {std::filesystem::path file,cacheFile;std::vector<uint32_t> code;std::string error;};
    std::filesystem::path ResolveShaderFile(const char* name)const{
        auto file=ShaderAssets::rayBinary(shaderPath_,name);std::error_code error;
        if(!std::filesystem::exists(file,error)){
            std::array<wchar_t,32768> module{};auto length=GetModuleFileNameW(nullptr,module.data(),static_cast<DWORD>(module.size()));
            if(length&&length<module.size())file=ShaderAssets::rayBinary(std::filesystem::path(std::wstring(module.data(),length)).parent_path()/"Assets"/"Shaders",name);
        }
        return file;
    }
    void InitializeShaderCaches(std::span<const VkDescriptorSetLayoutBinding> bindings){
        // Freeze binary inputs for this renderer. The version key and every
        // lazily created pipeline then describe the same shader snapshot.
        for(size_t i=0;i<ShaderNames.size();++i){auto& shader=cachedShaders_[i];std::string name=ShaderNames[i];if(sampledTexturesSupported_)name.insert(name.size()-4,"Native");shader.file=ResolveShaderFile(name.c_str());
            std::ifstream file(shader.file,std::ios::binary|std::ios::ate);
            if(!file){shader.error="Missing hardware shader: "+shader.file.string();continue;}
            const auto size=static_cast<std::streamoff>(file.tellg());
            if(size<=0||size%4||size>16*1024*1024){shader.error="Invalid SPIR-V: "+shader.file.string();continue;}
            shader.code.resize(static_cast<size_t>(size)/4);file.seekg(0);file.read(reinterpret_cast<char*>(shader.code.data()),size);
            if(!file){shader.code.clear();shader.error="Cannot read "+shader.file.string();continue;}
            // Apply before hashing: cached and newly compiled pipelines must use
            // identical code. Other vendors/passes retain their original hints.
            if(i==2&&cacheDevice_.vendorID==0x10de){
                try{LimitGlassShaderInlining(shader.code);}
                catch(const std::exception& e){shader.code.clear();shader.error=e.what();}
            }
        }
        try{
            std::error_code error;auto temporary=std::filesystem::temp_directory_path(error);if(error)return;
            cacheStore_=std::make_unique<RayPipelineCacheStore>(temporary/"3DGameEngine-RayCache",shaderPath_);legacyCachePath_=temporary/"3DGameEngine-Reflections.pipelinecache";
            RayCacheFingerprint layout;layout.text("HardwareRayTracing pipeline layout v2, cascade int push constant");layout.number(1);layout.number(0);layout.number(bindings.size());
            for(const auto& binding:bindings){layout.number(binding.binding);layout.number(binding.descriptorType);layout.number(binding.descriptorCount);layout.number(binding.stageFlags);layout.number(0);}
            layout.number(sizeof(Parameters));
            for(size_t offset:{offsetof(Parameters,inverseVP),offsetof(Parameters,viewProjection),offsetof(Parameters,previousVP),offsetof(Parameters,previousInverseVP),offsetof(Parameters,eye),offsetof(Parameters,sun),offsetof(Parameters,previousEye),offsetof(Parameters,dimensions),offsetof(Parameters,material),offsetof(Parameters,timing),offsetof(Parameters,cascadePools),offsetof(Parameters,ddgiOrigin),offsetof(Parameters,ddgiCounts),offsetof(Parameters,ddgiOptions)})layout.number(offset);
            layout.text("main");layout.number(VK_SHADER_STAGE_COMPUTE_BIT);layout.number(0);layout.number(0);const auto layoutKey=layout.key();
            RayCacheFingerprint device;device.number(cacheDevice_.vendorID);device.number(cacheDevice_.deviceID);device.number(cacheDevice_.driverVersion);device.number(cacheDevice_.apiVersion);device.bytes(cacheDevice_.pipelineCacheUUID);const auto deviceKey=device.key();
            for(size_t i=0;i<ShaderNames.size();++i){auto& shader=cachedShaders_[i];if(shader.code.empty())continue;
                RayCacheFingerprint version;version.text("RayPipelineCache v1");if(i>=8)version.number(UsesDispatchBase(i)?VK_PIPELINE_CREATE_DISPATCH_BASE_BIT:0);version.text(ShaderNames[i]);version.text(layoutKey);version.text(deviceKey);version.bytes({reinterpret_cast<const unsigned char*>(shader.code.data()),shader.code.size()*sizeof(uint32_t)});
                shader.cacheFile=cacheStore_->path(std::filesystem::path(ShaderNames[i]).stem().string(),version.key());currentCacheNames_.insert(shader.cacheFile.filename().string());
            }
        }catch(const std::exception& e){cacheStore_.reset();std::cerr<<"Ray pipeline disk cache disabled: "<<e.what()<<'\n';}
    }
    VkPipelineCache ShaderCache(size_t index){
        if(pipelineCaches_[index])return pipelineCaches_[index];std::vector<unsigned char> cached;
        if(cacheStore_)try{cached=cacheStore_->load(cachedShaders_[index].cacheFile);}catch(const std::exception& e){std::cerr<<"Ray pipeline cache read skipped: "<<e.what()<<'\n';}
        VkPipelineCacheCreateInfo info{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};info.initialDataSize=cached.size();info.pInitialData=cached.data();
        auto result=vkCreatePipelineCache(device_,&info,nullptr,&pipelineCaches_[index]);
        if(result!=VK_SUCCESS){info.initialDataSize=0;info.pInitialData=nullptr;cached.clear();Check(vkCreatePipelineCache(device_,&info,nullptr,&pipelineCaches_[index]),"create shader pipeline cache");}
        if(!cached.empty())persistedCacheNames_.insert(cachedShaders_[index].cacheFile.filename().string());
        std::clog<<"Ray pipeline cache "<<(cached.empty()?"new: ":"loaded: ")<<ShaderNames[index]<<'\n';return pipelineCaches_[index];
    }
    bool SaveShaderCache(size_t index){
        if(!cacheStore_)return false;
        try{size_t size=0;if(vkGetPipelineCacheData(device_,pipelineCaches_[index],&size,nullptr)!=VK_SUCCESS||size==0||size>RayPipelineCacheStore::Limit)return false;
            std::vector<unsigned char> bytes(size);if(vkGetPipelineCacheData(device_,pipelineCaches_[index],&size,bytes.data())!=VK_SUCCESS)return false;bytes.resize(size);
            if(cacheStore_->save(cachedShaders_[index].cacheFile,bytes)){persistedCacheNames_.insert(cachedShaders_[index].cacheFile.filename().string());return true;}
            std::cerr<<"Ray pipeline cache save skipped: "<<ShaderNames[index]<<'\n';
        }catch(const std::exception& e){std::cerr<<"Ray pipeline cache save skipped: "<<e.what()<<'\n';}return false;
    }
    static int CascadePipelineIndex(int index,bool basic){
        if(!basic)return index;
        switch(index){case 8:return 18;case 9:return 19;case 11:return 20;case 12:return 21;case 13:return 22;case 16:return 23;default:return index;}
    }
    static constexpr bool UsesDispatchBase(std::size_t index){return index>=8&&index<=24&&index!=10&&index!=12&&index!=15&&index!=21;}
    static int MainPipelineIndex(int pass,bool basic,bool classic){
        if(pass==0)return classic?5:basic?3:0;
        if(pass==1)return classic?6:basic?4:1;
        if(pass==2)return basic?25:2;
        throw std::logic_error("Invalid main ray pass");
    }
    static std::vector<int> RequiredPipelines(bool basic,bool transmission,bool classic,bool soft,bool worldProbes,bool cascades,bool twoBounce,bool /*spatialLod*/){
        std::vector<int> requested{MainPipelineIndex(0,basic,classic)};
        if(transmission&&!classic)requested.push_back(MainPipelineIndex(2,basic,classic));
        if(soft)requested.push_back(7);
        if(cascades){
            for(int i:{8,9,11,12,16})requested.push_back(CascadePipelineIndex(i,basic));
            if(twoBounce){requested.push_back(CascadePipelineIndex(13,basic));requested.push_back(14);}
            requested.push_back(17);requested.push_back(24);
        }else if(worldProbes){requested.push_back(basic?28:26);requested.push_back(basic?29:27);}
        else requested.push_back(MainPipelineIndex(1,basic,classic));
        return requested;
    }
    void EnsurePipelines(const std::vector<int>& requested){
        std::vector<int> pending;
        for(int i:requested)if(!pipelines_[i]){
            if(cachedShaders_[i].code.empty())throw std::runtime_error(cachedShaders_[i].error);
            ShaderCache(i);pending.push_back(i);
        }
        std::array<std::exception_ptr,ShaderNames.size()> errors{};
        std::array<double,ShaderNames.size()> compileMs{};
        std::atomic<size_t> cursor{0};
        const size_t workers=std::min(pending.size(),size_t(std::clamp(std::thread::hardware_concurrency()>1?std::thread::hardware_concurrency()-1:1u,1u,4u)));
        std::vector<std::future<void>> jobs;
        for(size_t worker=0;worker<workers;++worker)jobs.push_back(std::async(std::launch::async,[&]{
            for(size_t task;(task=cursor.fetch_add(1,std::memory_order_relaxed))<pending.size();){
                int i=pending[task];VkShaderModule module=VK_NULL_HANDLE;
                try{
                    const auto& code=cachedShaders_[i].code;
                    VkShaderModuleCreateInfo moduleInfo{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};moduleInfo.codeSize=code.size()*sizeof(uint32_t);moduleInfo.pCode=code.data();
                    Check(vkCreateShaderModule(device_,&moduleInfo,nullptr,&module),"create ray query shader");
                    VkComputePipelineCreateInfo pipeline{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};pipeline.flags=UsesDispatchBase(i)?VK_PIPELINE_CREATE_DISPATCH_BASE_BIT:0;pipeline.layout=pipelineLayout_;pipeline.stage.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
                    pipeline.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;pipeline.stage.module=module;pipeline.stage.pName="main";
                    auto begin=std::chrono::steady_clock::now();
                    Check(vkCreateComputePipelines(device_,pipelineCaches_[i],1,&pipeline,nullptr,&pipelines_[i]),"create ray query pipeline");
                    compileMs[i]=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count();
                }catch(...){
                    if(pipelines_[i])vkDestroyPipeline(device_,pipelines_[i],nullptr);
                    pipelines_[i]=VK_NULL_HANDLE;errors[i]=std::current_exception();
                }
                if(module)vkDestroyShaderModule(device_,module,nullptr);
            }
        }));
        for(auto& job:jobs)job.get();
        bool saved=false;
        for(int i:pending)if(pipelines_[i]){std::clog<<"Ray pipeline ready: "<<ShaderNames[i]<<" | "<<compileMs[i]<<" ms\n";saved=SaveShaderCache(i)||saved;}
        for(int i:pending)if(errors[i])std::rethrow_exception(errors[i]);
        if(saved&&cacheStore_)try{cacheStore_->prune(currentCacheNames_,persistedCacheNames_);cacheStore_->removeLegacy(legacyCachePath_);}
        catch(const std::exception& e){std::cerr<<"Ray pipeline cache cleanup skipped: "<<e.what()<<'\n';}
    }
    void UpdateDescriptors() {
        VkWriteDescriptorSetAccelerationStructureKHR acceleration{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR }; acceleration.accelerationStructureCount = 1; acceleration.pAccelerationStructures = &top_.handle;
        std::array<VkWriteDescriptorSet, 8> writes{};
        const Buffer* buffers[] = { &triangles_,&instanceData_,nullptr,&textureData_,&ddgiProbes_,&parameters_,&probeQueue_ };
        std::array<VkDescriptorBufferInfo, 7> infos{};
        VkDescriptorImageInfo image{ VK_NULL_HANDLE,outputView_,VK_IMAGE_LAYOUT_GENERAL };
        for (uint32_t i = 0; i < writes.size(); ++i) {
            auto& w = writes[i]; w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET; w.dstSet = descriptorSet_; w.dstBinding = i; w.descriptorCount = 1;
            w.descriptorType = i == 0 ? VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR : i == 6 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER : i == 3 ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            if (!i)w.pNext = &acceleration;
            else if (i == 3)w.pImageInfo = &image;
            else { infos[i - 1] = { buffers[i - 1]->handle,0,buffers[i - 1]->size }; w.pBufferInfo = &infos[i - 1]; }
        }
        vkUpdateDescriptorSets(device_, static_cast<uint32_t>(writes.size()), writes.data(), 0, nullptr);
        VkDescriptorBufferInfo poolInfo{cascadeRadiance_.handle,0,cascadeRadiance_.size};
        VkWriteDescriptorSet poolWrite{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};poolWrite.dstSet=descriptorSet_;poolWrite.dstBinding=10;poolWrite.descriptorCount=1;poolWrite.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;poolWrite.pBufferInfo=&poolInfo;
        vkUpdateDescriptorSets(device_,1,&poolWrite,0,nullptr);
    }
    static std::string GlErrorCode(GLenum error) {
        std::ostringstream code;code<<"0x"<<std::hex<<error;return code.str();
    }
    static void RecordGlErrors(const char* boundary) {
        // GL error flags belong to the whole context, not the following call.
        for(GLenum error;(error=glGetError())!=GL_NO_ERROR;)
            std::cerr<<"OpenGL error "<<boundary<<": "<<GlErrorCode(error)<<'\n';
    }
    static void CheckGlInterop(const char* operation) {
        std::string errors;
        for(GLenum error;(error=glGetError())!=GL_NO_ERROR;){
            if(!errors.empty())errors+=", ";errors+=GlErrorCode(error);
        }
        if(!errors.empty())throw std::runtime_error(std::string("OpenGL/Vulkan ")+operation+" failed (GL "+errors+")");
    }
    void Semaphore(VkSemaphore& vkSemaphore, GLuint& glSemaphore) {
        VkExportSemaphoreCreateInfo exportInfo{ VK_STRUCTURE_TYPE_EXPORT_SEMAPHORE_CREATE_INFO }; exportInfo.handleTypes = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_WIN32_BIT;
        VkSemaphoreCreateInfo create{ VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO }; create.pNext = &exportInfo; Check(vkCreateSemaphore(device_, &create, nullptr, &vkSemaphore), "create shared semaphore");
        VkSemaphoreGetWin32HandleInfoKHR info{ VK_STRUCTURE_TYPE_SEMAPHORE_GET_WIN32_HANDLE_INFO_KHR }; info.semaphore = vkSemaphore; info.handleType = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_WIN32_BIT;
        HANDLE handle = nullptr; Check(getSemaphoreHandle_(device_, &info, &handle), "export semaphore");
        sharedHandles_.push_back(handle);
        glGenSemaphores_(1, &glSemaphore);CheckGlInterop("semaphore creation");
        glImportSemaphore_(glSemaphore, 0x9587, handle);CheckGlInterop("semaphore import");
    }
    int outputMotionLayer_=13;
    void ReleaseOutput() {
#if defined(ENGINE_NRD)
        nrd_.reset();nrdSpecular_.reset();nrdTransmission_.reset();nrdAttempted_=false;nrdActive_=nrdSpecularActive_=nrdTransmissionActive_=false;
#endif
        if (sharedTexture_)glDeleteTextures(1, &sharedTexture_);

        if (sharedMemory_)glDeleteMemory_(1, &sharedMemory_);
        if (glVkReady_)glDeleteSemaphores_(1, &glVkReady_);
        if (glGlReady_)glDeleteSemaphores_(1, &glGlReady_);
        if (vkReady_)vkDestroySemaphore(device_, vkReady_, nullptr);
        if (glReady_)vkDestroySemaphore(device_, glReady_, nullptr);
        sharedTexture_ = sharedMemory_ = glVkReady_ = glGlReady_ = 0; vkReady_ = glReady_ = VK_NULL_HANDLE;
        if (outputView_)vkDestroyImageView(device_, outputView_, nullptr);
        if (outputImage_)vkDestroyImage(device_, outputImage_, nullptr);
        if (outputMemory_)vkFreeMemory(device_, outputMemory_, nullptr);
        for (auto handle : sharedHandles_)CloseHandle(handle);
        sharedHandles_.clear();
        outputView_ = VK_NULL_HANDLE; outputImage_ = VK_NULL_HANDLE; outputMemory_ = VK_NULL_HANDLE; handedOff_ = false;
    }
    // Hash capacity is independent of render resolution. Expensive radiance
    // storage uses compact physical slots and grows only for actual requests.
    static uint32_t CascadeBase(int,int){return 524288;}
    static uint32_t CascadeSlots(int level,int width,int height){return std::max(CascadeBase(width,height)>>(2*level),8u);}
    uint32_t CascadeSlots(int level)const{return CascadeSlots(level,width_,height_);}
    static uint32_t CascadeStateOffset(int width,int height){uint32_t n=0;for(int level=0;level<7;++level)n+=CascadeSlots(level,width,height);return n;}
    uint32_t CascadeStateOffset()const{return CascadeStateOffset(width_,height_);}
    static uint32_t CascadeStatsOffset(int width,int height){return 2*CascadeStateOffset(width,height);}
    uint32_t CascadeStatsOffset()const{return CascadeStatsOffset(width_,height_);}
    static uint32_t CascadeLayers(int width,int height,bool soft,int count,bool){
        const uint32_t capacity=width*height;uint32_t total=0;
        for(int level=0;level<count;++level)total+=CascadeSlots(level,width,height);
        return (soft?15:13)+2*((total+capacity-1)/capacity);
    }
    static VkDeviceSize CascadePoolBytes(const std::array<uint32_t,7>& pools,int levels,bool twoBounce){
        VkDeviceSize entries=0,sh=0,bounce=0;
        for(int i=0;i<levels;++i){const VkDeviceSize directions=VkDeviceSize(pools[i])*(8u<<i)*(8u<<i);entries+=directions;sh+=pools[i]*18;bounce=std::max(bounce,directions);}
        return (entries+sh+(twoBounce?bounce:0))*sizeof(glm::vec4);
    }
    void ResizeCascadePool(bool cascades,int levels,bool twoBounce){
        if(!cascades){if(cascadeRadiance_.size!=16){Release(cascadeRadiance_);cascadeRadiance_=Allocate(16,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);cascadeCacheValid_=false;}return;}
        auto next=cascadePools_;
        const VkDeviceSize budget=std::min<VkDeviceSize>(storageLimit_,256ull*1024*1024);
        for(int i=0;i<levels;++i){
            while(next[i]<CascadeSlots(i)&&next[i]<cascadePoolDemand_[i]){
                auto grown=next;grown[i]*=2;
                if(CascadePoolBytes(grown,levels,twoBounce)>budget)break;
                next=grown;
            }
        }
        auto bytes=CascadePoolBytes(next,levels,twoBounce);
        // A different level/bounce configuration may need a smaller pool.
        if(bytes>budget){for(int i=0;i<7;++i)next[i]=std::max(4096u>>(2*i),8u);bytes=CascadePoolBytes(next,levels,twoBounce);}
        if(bytes>budget)throw std::runtime_error("RC world pool exceeds Vulkan storage limit");
        if(next!=cascadePools_||bytes!=cascadeRadiance_.size){
            // Inputs waits for the previous submission before reaching here.
            // Cache invalidation also resets mappings and allocator counters.
            Release(cascadeRadiance_);cascadeRadiance_=Allocate(bytes,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
            cascadePools_=next;cascadeCacheValid_=false;
        }
        cascadePoolDemand_.fill(0);
    }
    static uint32_t OutputLayers(int width,int height,bool soft,bool cascades,int cascadeCount,bool twoBounce,bool transmission){
        // RC metadata starts at 13/15; its skeletal-motion guide must follow
        // metadata. Transmission receiver guides occupy two immutable tail banks.
        return (cascades?CascadeLayers(width,height,soft,cascadeCount,twoBounce)+1:soft?16:14)+(transmission?4:0);
    }
    void Resize(int width,int height,bool soft,bool cascades=false,int cascadeCount=3,bool twoBounce=false,bool transmission=false) {
        // Header: counters [0..13], normal dispatch [8..10], overflow
        // dispatch [16..18]; packed pixel payload starts at word 24.
        const VkDeviceSize queueBytes=std::max<VkDeviceSize>(96,cascades?(CascadeStatsOffset(width,height)+88+14*CascadeStateOffset(width,height))*sizeof(uint32_t):96);
        if(queueBytes>storageLimit_)throw std::runtime_error("GI fallback queue exceeds Vulkan storage limit");
        if(probeQueue_.size!=queueBytes){cascadeCacheValid_=false;Release(probeQueue_);probeQueue_=Allocate(queueBytes,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT|VK_BUFFER_USAGE_TRANSFER_SRC_BIT);}

        ResizeCascadePool(cascades,cascadeCount,twoBounce);
        if(!statsReadback_.handle)statsReadback_=Allocate(80*sizeof(uint32_t),VK_BUFFER_USAGE_TRANSFER_DST_BIT,true,true);
        const uint32_t layers=OutputLayers(width,height,soft,cascades,cascadeCount,twoBounce,transmission);
        outputMotionLayer_=cascades?CascadeLayers(width,height,soft,cascadeCount,twoBounce):soft?15:13;
        if (width == width_ && height == height_ && outputLayers_==layers)return;

        // GL errors persist across unrelated renderer calls and scene switches.
        // Record them before this boundary instead of attributing them to import.
        RecordGlErrors("before shared image setup");
        glFinish(); Check(vkDeviceWaitIdle(device_), "resize hardware targets"); ReleaseOutput();cascadeCacheValid_=false;
        CheckGlInterop("shared image cleanup");
        for (auto& b : history_) { Release(b); b = Allocate(16, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT); }
        VkExternalMemoryImageCreateInfo external{ VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO }; external.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_WIN32_BIT;
        VkImageCreateInfo create{ VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO }; create.pNext = &external; create.imageType = VK_IMAGE_TYPE_2D;
        create.format = VK_FORMAT_R32G32B32A32_SFLOAT; create.extent = { static_cast<uint32_t>(width),static_cast<uint32_t>(height),1 };
        create.mipLevels = 1; create.arrayLayers = layers; create.samples = VK_SAMPLE_COUNT_1_BIT; create.tiling = VK_IMAGE_TILING_OPTIMAL;
        create.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        Check(vkCreateImage(device_, &create, nullptr, &outputImage_), "create shared image");
        VkMemoryRequirements requirements; vkGetImageMemoryRequirements(device_, outputImage_, &requirements);
        VkPhysicalDeviceMemoryProperties properties; vkGetPhysicalDeviceMemoryProperties(physical_, &properties);
        uint32_t memoryType = UINT32_MAX;
        for (uint32_t i = 0; i < properties.memoryTypeCount; ++i)if ((requirements.memoryTypeBits & (1u << i)) && (properties.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) { memoryType = i; break; }
        if (memoryType == UINT32_MAX)throw std::runtime_error("No shared image memory type");
        VkMemoryDedicatedAllocateInfo dedicated{ VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO }; dedicated.image = outputImage_;
        VkExportMemoryAllocateInfo exportInfo{ VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO }; exportInfo.handleTypes = external.handleTypes; exportInfo.pNext = &dedicated;
        VkMemoryAllocateInfo allocate{ VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO }; allocate.pNext = &exportInfo; allocate.allocationSize = requirements.size; allocate.memoryTypeIndex = memoryType;
        Check(vkAllocateMemory(device_, &allocate, nullptr, &outputMemory_), "allocate shared image");
        Check(vkBindImageMemory(device_, outputImage_, outputMemory_, 0), "bind shared image");
        VkImageViewCreateInfo view{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO }; view.image = outputImage_; view.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY; view.format = create.format; view.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,layers };
        Check(vkCreateImageView(device_, &view, nullptr, &outputView_), "create shared image view");
        VkMemoryGetWin32HandleInfoKHR info{ VK_STRUCTURE_TYPE_MEMORY_GET_WIN32_HANDLE_INFO_KHR }; info.memory = outputMemory_; info.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_WIN32_BIT;
        HANDLE handle = nullptr; Check(getMemoryHandle_(device_, &info, &handle), "export frame memory");
        sharedHandles_.push_back(handle);
        glCreateMemory_(1, &sharedMemory_);CheckGlInterop("memory object creation");
        GLint isDedicated = GL_TRUE; glMemoryParameter_(sharedMemory_, 0x9581, &isDedicated);CheckGlInterop("dedicated memory setup");
        glImportMemory_(sharedMemory_, requirements.size, 0x9587, handle);CheckGlInterop("memory import");
        glGenTextures(1, &sharedTexture_); glBindTexture(0x8C1A, sharedTexture_);
        glTexParameteri(0x8C1A, 0x9580, 0x9584);CheckGlInterop("shared texture setup");
        glStorageMemory_(0x8C1A, 1, 0x8814, width, height, layers, sharedMemory_, 0);CheckGlInterop("texture storage import");
        glTexParameteri(0x8C1A, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(0x8C1A, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        CheckGlInterop("shared texture filtering");
        Semaphore(vkReady_, glVkReady_); Semaphore(glReady_, glGlReady_);
        glFinish();CheckGlInterop("shared image completion");
        width_ = width; height_ = height; outputLayers_=layers; historyIndex_ = 0;
    }
    VkInstance instance_ = VK_NULL_HANDLE;
    VkPhysicalDevice physical_ = VK_NULL_HANDLE;
    VkDevice device_ = VK_NULL_HANDLE;
    VkQueue queue_ = VK_NULL_HANDLE;
    uint32_t family_ = 0, scratchAlignment_ = 256, instanceCount_ = 0;
    VkDeviceSize storageLimit_ = 0;
    VkCommandPool commandPool_ = VK_NULL_HANDLE;
    VkCommandBuffer command_ = VK_NULL_HANDLE;
    VkFence fence_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout descriptorLayout_ = VK_NULL_HANDLE;
    VkPipelineLayout pipelineLayout_ = VK_NULL_HANDLE;
    VkPhysicalDeviceProperties cacheDevice_{};
    std::array<VkPipelineCache,ShaderNames.size()> pipelineCaches_{};
    std::array<CachedShader,ShaderNames.size()> cachedShaders_;
    std::unique_ptr<RayPipelineCacheStore> cacheStore_;
    std::set<std::string> currentCacheNames_,persistedCacheNames_;
    std::filesystem::path legacyCachePath_;
    VkDescriptorPool descriptorPool_ = VK_NULL_HANDLE;
    VkDescriptorSet descriptorSet_ = VK_NULL_HANDLE;
    std::future<void> pipelineBuild_;std::array<VkPipeline,ShaderNames.size()> pipelines_{};
    std::map<int, Mesh> meshes_;
    std::vector<Mesh> terrainMeshPool_;
    Structure top_;
    std::array<uint32_t,7> cascadePools_{4096,1024,256,64,16,8,8},cascadePoolDemand_{};
    Buffer cascadeRadiance_;bool ddgiValid_=false;
    Buffer textureStaging_,statsReadback_,triangleStaging_;std::vector<VkBufferCopy> textureCopies_,geometryCopies_;Buffer probeQueue_,ddgiProbes_,textureData_,triangles_, instances_, instanceData_, scratch_, parameters_, history_[2];
#if defined(ENGINE_NRD)
    std::unique_ptr<RayNrdDenoiser> nrd_,nrdSpecular_,nrdTransmission_;RayNrdDenoiser::Frame nrdFrame_;std::span<const glm::vec4> nrdMotion_{};
    bool nrdEnabled_=false,nrdActive_=false,nrdSpecularActive_=false,nrdTransmissionActive_=false,nrdAttempted_=false,nrdSupported_=false;std::string nrdError_;
#endif
    VkImage outputImage_ = VK_NULL_HANDLE;
    VkImageView outputView_ = VK_NULL_HANDLE;
    VkDeviceMemory outputMemory_ = VK_NULL_HANDLE;
    uint32_t outputLayers_=0;int width_ = 0, height_ = 0, historyIndex_ = 0;
    bool pending_ = false, handedOff_ = false;
    std::string deviceName_;
    std::filesystem::path shaderPath_;
    bool dedicated_=false;
    std::vector<glm::vec4> previousSource_;
    std::vector<VkAccelerationStructureInstanceKHR> previousInstances_;bool topGeometryChanged_=false;
    std::map<int,std::vector<glm::vec4>> geometryCache_;
    std::vector<HANDLE> sharedHandles_;
    GLuint sharedTexture_ = 0, sharedMemory_ = 0, glVkReady_ = 0, glGlReady_ = 0;
    VkSemaphore vkReady_ = VK_NULL_HANDLE, glReady_ = VK_NULL_HANDLE;
    PFN_vkCreateAccelerationStructureKHR createAS_ = nullptr;
    PFN_vkDestroyAccelerationStructureKHR destroyAS_ = nullptr;
    PFN_vkGetAccelerationStructureBuildSizesKHR getSizes_ = nullptr;
    PFN_vkCmdBuildAccelerationStructuresKHR buildAS_ = nullptr;
    PFN_vkGetAccelerationStructureDeviceAddressKHR getASAddress_ = nullptr;
    PFN_vkGetMemoryWin32HandleKHR getMemoryHandle_ = nullptr;
    PFN_vkGetSemaphoreWin32HandleKHR getSemaphoreHandle_ = nullptr;
    void(APIENTRY* glCreateMemory_)(GLsizei, GLuint*) = nullptr;
    void(APIENTRY* glDeleteMemory_)(GLsizei, const GLuint*) = nullptr;
    void(APIENTRY* glImportMemory_)(GLuint, uint64_t, GLenum, void*) = nullptr;
    void(APIENTRY* glMemoryParameter_)(GLuint, GLenum, const GLint*) = nullptr;
    void(APIENTRY* glStorageMemory_)(GLenum, GLsizei, GLenum, GLsizei, GLsizei, GLsizei, GLuint, uint64_t) = nullptr;
    void(APIENTRY* glGenSemaphores_)(GLsizei, GLuint*) = nullptr;
    void(APIENTRY* glDeleteSemaphores_)(GLsizei, const GLuint*) = nullptr;
    void(APIENTRY* glImportSemaphore_)(GLuint, GLenum, void*) = nullptr;
    void(APIENTRY* glWaitSemaphore_)(GLuint, GLuint, const GLuint*, GLuint, const GLuint*, const GLenum*) = nullptr;
    void(APIENTRY* glSignalSemaphore_)(GLuint, GLuint, const GLuint*, GLuint, const GLuint*, const GLenum*) = nullptr;
};

}
