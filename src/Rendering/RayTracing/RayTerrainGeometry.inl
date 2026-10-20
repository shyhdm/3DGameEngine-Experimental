// Included inside HardwareRayTracing. Heights are shared by patches of the same
// terrain resource; camera movement only uploads a small parameter block.
private:
    struct TerrainResource {
        Buffer samples;
        std::shared_ptr<const TerrainData> data;
    };
    std::map<std::uint64_t,TerrainResource> terrainResources_;
    // SetTerrains waits for the previous submission before recycling buffers.
    // Bound this pool to 32 small patches (at most 8 MiB), not full terrain tiles.
    std::vector<Buffer> terrainSamplePool_;
    void RetireTerrainSamples(Buffer& samples){
        if(samples.handle&&samples.size<=256*1024&&terrainSamplePool_.size()<32){
            terrainSamplePool_.push_back(samples);samples={};
        }else Release(samples);
    }
    Buffer AcquireTerrainSamples(VkDeviceSize bytes){
        const auto found=std::find_if(terrainSamplePool_.begin(),terrainSamplePool_.end(),
            [bytes](const Buffer& buffer){return buffer.size==bytes;});
        if(found!=terrainSamplePool_.end()){
            const auto buffer=*found;terrainSamplePool_.erase(found);return buffer;
        }
        return Allocate(bytes,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,true);
    }
    void ReleaseTerrains(){
        for(auto& [id,resource]:terrainResources_)Release(resource.samples);
        terrainResources_.clear();
        for(auto& buffer:terrainSamplePool_)Release(buffer);terrainSamplePool_.clear();
    }
public:
    struct TerrainEntry {
        int root;
        std::uint64_t identity,revision,pose;
        const TerrainDrawData* draw;
        std::span<const uint32_t> indices,order;
        glm::vec4 uvTransform;glm::vec2 uvRotation;
    };
    void SetTerrains(const std::vector<TerrainEntry>& entries){
        Wait();
        if(!entries.empty())EnsureSkinPipeline();
        std::set<std::uint64_t> retained;
        for(const auto& entry:entries){
            const auto& draw=*entry.draw;const auto& data=*draw.data;
            retained.insert(draw.resource);
            auto& resource=terrainResources_[draw.resource];
            if(!resource.data||!resource.data->heights.sharesStorage(data.heights)||!resource.data->colors.sharesStorage(data.colors)){
                const auto bytes=data.heights.size()*sizeof(glm::vec4);
                if(bytes>storageLimit_)throw std::runtime_error("Ray terrain exceeds Vulkan storage limits");
                if(resource.samples.size!=bytes){RetireTerrainSamples(resource.samples);resource.samples=AcquireTerrainSamples(bytes);}
                auto* samples=static_cast<glm::vec4*>(resource.samples.mapped);
                for(std::size_t i=0;i<data.heights.size();++i)samples[i]=glm::vec4(data.heights[i],data.colors[i]);
            }
            resource.data=draw.data;
            auto& mesh=meshes_.at(entry.root);mesh.skinned=true;mesh.terrainIdentity=entry.identity;
            const auto count=uint32_t(entry.order.size());
            // SetGeometry can replace the posed buffer when the active tile layout
            // changes. UINT64_MAX is also a valid initial Mesh pose, so a pose
            // sentinel alone cannot force the first dispatch into that buffer.
            const bool bindingChanged=mesh.terrainBuildPending||mesh.vertices.mapped||mesh.skinRevision!=entry.revision||mesh.skinTriangles!=count;
            const auto bytes=(16+std::size_t(count)*3)*sizeof(glm::vec4);
            if(mesh.skinBind.size<bytes){Release(mesh.skinBind);mesh.skinBind=Allocate(bytes,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT);}
            if(mesh.skinStaging.size<bytes){Release(mesh.skinStaging);mesh.skinStaging=Allocate(bytes,VK_BUFFER_USAGE_TRANSFER_SRC_BIT,true,true);}
            mesh.bindBytes=bytes;
            auto* parameters=static_cast<glm::vec4*>(mesh.skinStaging.mapped);
            if(bindingChanged){
                const auto vertices=draw.topology->topologyVertices();
                for(std::size_t t=0;t<count;++t)for(int c=0;c<3;++c){
                    const auto i=entry.order[t]*3+c;
                    parameters[16+t*3+c]=glm::vec4(vertices[entry.indices.empty()?i:entry.indices[i]].position,0);
                }
                mesh.skinRevision=entry.revision;mesh.skinTriangles=count;
            }
            if(mesh.vertices.mapped){
                Release(mesh.vertices);
                mesh.vertices=Allocate(std::size_t(count)*3*sizeof(glm::vec4),VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR|VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT|VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
                mesh.skinPose=UINT64_MAX;
            }
                        if(bindingChanged||mesh.terrainRefresh||mesh.skinPose!=entry.pose||parameters[14]!=entry.uvTransform||glm::vec2(parameters[15])!=entry.uvRotation){
                for(int i=0;i<4;++i){parameters[i]=draw.world[i];parameters[4+i]=draw.texture[i];}
                parameters[8]=draw.rect;parameters[9]=draw.edges;parameters[10]=draw.bounds;
                parameters[11]=glm::vec4(draw.limit,draw.morph);
                parameters[12]=glm::vec4(draw.camera,data.skirtDepth);
                parameters[13]=glm::vec4(float(data.resolution),0,0,0);
                parameters[14]=entry.uvTransform;parameters[15]=glm::vec4(entry.uvRotation,0,0);
                mesh.bindPending=true;mesh.bindCopyBytes=bindingChanged?bytes:16*sizeof(glm::vec4);
                mesh.terrainRefresh=false;mesh.skinPose=entry.pose;skinUpdates_.push_back({entry.root,UINT32_MAX});
                topGeometryChanged_=true;
            }
            if(!mesh.skinSet){
                VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
                allocate.descriptorPool=skinPool_;allocate.descriptorSetCount=1;allocate.pSetLayouts=&skinDescriptors_;
                Check(vkAllocateDescriptorSets(device_,&allocate,&mesh.skinSet),"allocate terrain descriptor");
            }
            std::array<VkDescriptorBufferInfo,4> buffers{{{mesh.skinBind.handle,0,bytes},{resource.samples.handle,0,resource.samples.size},{mesh.vertices.handle,0,mesh.vertices.size},{triangles_.handle,0,triangles_.size}}};
            std::array<VkWriteDescriptorSet,4> writes{};
            for(uint32_t i=0;i<4;++i){auto& w=writes[i];w.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;w.dstSet=mesh.skinSet;w.dstBinding=i;w.descriptorCount=1;w.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;w.pBufferInfo=&buffers[i];}
            vkUpdateDescriptorSets(device_,4,writes.data(),0,nullptr);
            ReserveScratch(SkinGeometry(mesh),count,false);
        }
        for(auto it=terrainResources_.begin();it!=terrainResources_.end();){
            if(retained.contains(it->first)){++it;continue;}
            RetireTerrainSamples(it->second.samples);it=terrainResources_.erase(it);
        }
    }
#if defined(ENGINE_VALIDATE_TERRAIN_RT)
    std::pair<std::vector<glm::vec4>,std::vector<glm::vec4>> DebugTerrainGeometry(int root){
        Wait();const auto& mesh=meshes_.at(root);
        const auto packedBytes=VkDeviceSize(mesh.skinTriangles)*16*sizeof(glm::vec4);
        const auto vertexBytes=VkDeviceSize(mesh.skinTriangles)*3*sizeof(glm::vec4);
        auto output=Allocate(packedBytes+vertexBytes,VK_BUFFER_USAGE_TRANSFER_DST_BIT,true);
        Begin();
        Barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,VK_ACCESS_SHADER_WRITE_BIT|VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_READ_BIT);
        const auto copy=Load<PFN_vkCmdCopyBuffer>("vkCmdCopyBuffer");
        VkBufferCopy packed{VkDeviceSize(mesh.first)*16*sizeof(glm::vec4),0,packedBytes},vertices{0,packedBytes,vertexBytes};
        copy(command_,triangles_.handle,output.handle,1,&packed);
        copy(command_,mesh.vertices.handle,output.handle,1,&vertices);
        Barrier(VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT,VK_PIPELINE_STAGE_HOST_BIT,VK_ACCESS_HOST_READ_BIT);Finish();
        const auto* data=static_cast<const glm::vec4*>(output.mapped);
        std::pair<std::vector<glm::vec4>,std::vector<glm::vec4>> result{
            {data,data+packedBytes/sizeof(glm::vec4)},
            {data+packedBytes/sizeof(glm::vec4),data+(packedBytes+vertexBytes)/sizeof(glm::vec4)}};
        Release(output);return result;
    }
#endif
