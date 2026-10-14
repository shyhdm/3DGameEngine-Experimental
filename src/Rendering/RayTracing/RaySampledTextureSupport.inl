    static constexpr uint32_t SampledTextureCapacity=1024;
    static constexpr uint32_t RaySamplerCount=18;
    bool sampledTexturesSupported_=false;
    struct SampledImage {VkImage image=VK_NULL_HANDLE;VkDeviceMemory memory=VK_NULL_HANDLE;VkImageView view=VK_NULL_HANDLE;int width=0,height=0,levels=0;};
    std::map<uint32_t,SampledImage> sampledImages_;
    SampledImage whiteImage_;
    std::array<VkSampler,RaySamplerCount> raySamplers_{};
    void ReleaseSampledImage(SampledImage& image){if(image.view)vkDestroyImageView(device_,image.view,nullptr);if(image.image)vkDestroyImage(device_,image.image,nullptr);if(image.memory)vkFreeMemory(device_,image.memory,nullptr);image={};}
    void ReleaseSampledTextures(){for(auto& [id,image]:sampledImages_)ReleaseSampledImage(image);sampledImages_.clear();}
    SampledImage UploadSampledImage(const RayTextureImage& source){
        if(source.mips.empty())throw std::runtime_error("Missing sampled ray texture mip data");
        SampledImage result;Buffer staging;
        try{
            result.width=source.width;result.height=source.height;result.levels=source.levels;
            VkImageCreateInfo create{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};create.imageType=VK_IMAGE_TYPE_2D;create.format=VK_FORMAT_R8G8B8A8_UNORM;create.extent={uint32_t(source.width),uint32_t(source.height),1};create.mipLevels=source.levels;create.arrayLayers=1;create.samples=VK_SAMPLE_COUNT_1_BIT;create.tiling=VK_IMAGE_TILING_OPTIMAL;create.usage=VK_IMAGE_USAGE_TRANSFER_DST_BIT|VK_IMAGE_USAGE_SAMPLED_BIT;
            Check(vkCreateImage(device_,&create,nullptr,&result.image),"create sampled ray texture");
            VkMemoryRequirements requirements;vkGetImageMemoryRequirements(device_,result.image,&requirements);VkPhysicalDeviceMemoryProperties properties;vkGetPhysicalDeviceMemoryProperties(physical_,&properties);uint32_t type=UINT32_MAX;
            for(uint32_t i=0;i<properties.memoryTypeCount;++i)if((requirements.memoryTypeBits&(1u<<i))&&(properties.memoryTypes[i].propertyFlags&VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)){type=i;break;}
            if(type==UINT32_MAX)throw std::runtime_error("No memory for sampled ray texture");
            VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};allocation.allocationSize=requirements.size;allocation.memoryTypeIndex=type;Check(vkAllocateMemory(device_,&allocation,nullptr,&result.memory),"allocate sampled ray texture");Check(vkBindImageMemory(device_,result.image,result.memory,0),"bind sampled ray texture");
            VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};view.image=result.image;view.viewType=VK_IMAGE_VIEW_TYPE_2D;view.format=create.format;view.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,uint32_t(source.levels),0,1};Check(vkCreateImageView(device_,&view,nullptr,&result.view),"create sampled ray texture view");
            std::size_t bytes=0;for(const auto& mip:source.mips)bytes+=mip.size();staging=Allocate(bytes,VK_BUFFER_USAGE_TRANSFER_SRC_BIT,true,true);
            std::vector<VkBufferImageCopy> copies;std::size_t offset=0;int width=source.width,height=source.height;
            for(uint32_t level=0;level<source.mips.size();++level){const auto& mip=source.mips[level];if(mip.size()!=std::size_t(width)*height*4)throw std::runtime_error("Invalid sampled ray texture dimensions");std::memcpy(static_cast<unsigned char*>(staging.mapped)+offset,mip.data(),mip.size());VkBufferImageCopy copy{};copy.bufferOffset=offset;copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,level,0,1};copy.imageExtent={uint32_t(width),uint32_t(height),1};copies.push_back(copy);offset+=mip.size();width=std::max(1,width/2);height=std::max(1,height/2);}
            Begin();VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};barrier.oldLayout=VK_IMAGE_LAYOUT_UNDEFINED;barrier.newLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;barrier.srcQueueFamilyIndex=barrier.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;barrier.image=result.image;barrier.subresourceRange=view.subresourceRange;barrier.dstAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
            vkCmdPipelineBarrier(command_,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,nullptr,0,nullptr,1,&barrier);
            Load<PFN_vkCmdCopyBufferToImage>("vkCmdCopyBufferToImage")(command_,staging.handle,result.image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,uint32_t(copies.size()),copies.data());
            barrier.oldLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;barrier.newLayout=VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;barrier.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;barrier.dstAccessMask=VK_ACCESS_SHADER_READ_BIT;
            vkCmdPipelineBarrier(command_,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,0,nullptr,0,nullptr,1,&barrier);Finish();Release(staging);return result;
        }catch(...){Release(staging);ReleaseSampledImage(result);throw;}
    }
    void InitializeSampledTextures(){
        if(!sampledTexturesSupported_)return;
        const std::array<VkSamplerAddressMode,3> wrap{VK_SAMPLER_ADDRESS_MODE_REPEAT,VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT,VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE};
        for(uint32_t filter=0;filter<2;++filter)for(uint32_t t=0;t<3;++t)for(uint32_t s=0;s<3;++s){VkSamplerCreateInfo info{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};info.magFilter=info.minFilter=filter?VK_FILTER_LINEAR:VK_FILTER_NEAREST;info.mipmapMode=VK_SAMPLER_MIPMAP_MODE_LINEAR;info.addressModeU=wrap[s];info.addressModeV=wrap[t];info.addressModeW=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;info.maxLod=10;Check(Load<PFN_vkCreateSampler>("vkCreateSampler")(device_,&info,nullptr,&raySamplers_[filter*9+t*3+s]),"create ray texture sampler");}
        RayTextureImage white;white.width=white.height=white.levels=1;white.mips={{255,255,255,255}};whiteImage_=UploadSampledImage(white);UpdateSampledTextures({});
    }
    void UpdateSampledTextures(const std::vector<RayTextureImage>& sources){
        if(!sampledTexturesSupported_)return;
        if(sources.size()>SampledTextureCapacity)throw std::runtime_error("Too many sampled ray textures");Wait();std::set<uint32_t> active;
        std::array<VkDescriptorImageInfo,SampledTextureCapacity> images{};
        for(auto& descriptor:images){descriptor.imageView=whiteImage_.view;descriptor.imageLayout=VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;}
        for(std::size_t index=0;index<sources.size();++index){const auto& source=sources[index];active.insert(source.source);auto& image=sampledImages_[source.source];if(!image.image||image.width!=source.width||image.height!=source.height||image.levels!=source.levels){ReleaseSampledImage(image);image=UploadSampledImage(source);}images[index].imageView=image.view;}
        for(auto it=sampledImages_.begin();it!=sampledImages_.end();)if(!active.contains(it->first)){ReleaseSampledImage(it->second);it=sampledImages_.erase(it);}else ++it;
        std::array<VkDescriptorImageInfo,RaySamplerCount> samplers{};for(std::size_t i=0;i<samplers.size();++i)samplers[i].sampler=raySamplers_[i];
        std::array<VkWriteDescriptorSet,2> writes{};for(auto& write:writes){write.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;write.dstSet=descriptorSet_;}
        writes[0].dstBinding=8;writes[0].descriptorType=VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;writes[0].descriptorCount=uint32_t(images.size());writes[0].pImageInfo=images.data();writes[1].dstBinding=9;writes[1].descriptorType=VK_DESCRIPTOR_TYPE_SAMPLER;writes[1].descriptorCount=uint32_t(samplers.size());writes[1].pImageInfo=samplers.data();vkUpdateDescriptorSets(device_,uint32_t(writes.size()),writes.data(),0,nullptr);
    }
