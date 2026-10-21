// Standalone Vulkan regression. Build outside the source tree; see TestNrdDiffuse.py.
#include "Rendering/RayTracing/RayNrdDenoiser.h"
#include <glm/gtc/matrix_transform.hpp>
#include <vector>
#include <iostream>
#include <cstring>
#include <cmath>
#include <stdexcept>
#include <string>
using namespace engine;
void check(VkResult value){if(value!=VK_SUCCESS)throw std::runtime_error("Vulkan error "+std::to_string(value));}
void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
int main(int argc,char** argv)try{
    require(argc==2||argc==3,"shader root argument required");bool fallbackOnly=argc==3&&std::string(argv[2])=="rc-fallback";bool transmission=argc==3&&std::string(argv[2])=="transmission",specular=argc==3&&!fallbackOnly;constexpr uint32_t size=64;const uint32_t layers=transmission?20:16;
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};app.apiVersion=VK_API_VERSION_1_2;
    VkInstanceCreateInfo instanceInfo{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};instanceInfo.pApplicationInfo=&app;VkInstance instance;check(vkCreateInstance(&instanceInfo,nullptr,&instance));
    uint32_t count=0;check(vkEnumeratePhysicalDevices(instance,&count,nullptr));require(count>0,"No Vulkan GPU");std::vector<VkPhysicalDevice> devices(count);check(vkEnumeratePhysicalDevices(instance,&count,devices.data()));auto physical=devices.front();
    VkPhysicalDeviceProperties properties;vkGetPhysicalDeviceProperties(physical,&properties);std::cout<<"GPU: "<<properties.deviceName<<'\n';
    vkGetPhysicalDeviceQueueFamilyProperties(physical,&count,nullptr);std::vector<VkQueueFamilyProperties> families(count);vkGetPhysicalDeviceQueueFamilyProperties(physical,&count,families.data());uint32_t family=0;while(family<count&&!(families[family].queueFlags&VK_QUEUE_COMPUTE_BIT))++family;require(family<count,"No compute queue");
    float priority=1;VkDeviceQueueCreateInfo queueInfo{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};queueInfo.queueFamilyIndex=family;queueInfo.queueCount=1;queueInfo.pQueuePriorities=&priority;
    VkPhysicalDeviceFeatures features{};vkGetPhysicalDeviceFeatures(physical,&features);VkDeviceCreateInfo deviceInfo{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};deviceInfo.queueCreateInfoCount=1;deviceInfo.pQueueCreateInfos=&queueInfo;deviceInfo.pEnabledFeatures=&features;VkDevice device;check(vkCreateDevice(physical,&deviceInfo,nullptr,&device));VkQueue queue;vkGetDeviceQueue(device,family,0,&queue);
    auto memoryType=[&](uint32_t bits,VkMemoryPropertyFlags flags){VkPhysicalDeviceMemoryProperties p;vkGetPhysicalDeviceMemoryProperties(physical,&p);for(uint32_t i=0;i<p.memoryTypeCount;++i)if((bits&(1u<<i))&&(p.memoryTypes[i].propertyFlags&flags)==flags)return i;throw std::runtime_error("Memory type missing");};
    struct Buffer{VkBuffer buffer;VkDeviceMemory memory;void* mapped;};
    auto buffer=[&](VkDeviceSize bytes){Buffer b{};VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};info.size=bytes;info.usage=VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT;check(vkCreateBuffer(device,&info,nullptr,&b.buffer));VkMemoryRequirements req;vkGetBufferMemoryRequirements(device,b.buffer,&req);VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};allocation.allocationSize=req.size;allocation.memoryTypeIndex=memoryType(req.memoryTypeBits,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);check(vkAllocateMemory(device,&allocation,nullptr,&b.memory));check(vkBindBufferMemory(device,b.buffer,b.memory,0));check(vkMapMemory(device,b.memory,0,bytes,0,&b.mapped));return b;};
    auto upload=buffer(size*size*layers*sizeof(glm::vec4)),download=buffer(size*size*2*sizeof(glm::vec4));
    VkImageCreateInfo imageInfo{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};imageInfo.imageType=VK_IMAGE_TYPE_2D;imageInfo.format=VK_FORMAT_R32G32B32A32_SFLOAT;imageInfo.extent={size,size,1};imageInfo.arrayLayers=layers;imageInfo.mipLevels=1;imageInfo.samples=VK_SAMPLE_COUNT_1_BIT;imageInfo.usage=VK_IMAGE_USAGE_STORAGE_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT;VkImage image;check(vkCreateImage(device,&imageInfo,nullptr,&image));
    VkMemoryRequirements req;vkGetImageMemoryRequirements(device,image,&req);VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};allocation.allocationSize=req.size;allocation.memoryTypeIndex=memoryType(req.memoryTypeBits,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);VkDeviceMemory memory;check(vkAllocateMemory(device,&allocation,nullptr,&memory));check(vkBindImageMemory(device,image,memory,0));
    VkImageViewCreateInfo viewInfo{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};viewInfo.image=image;viewInfo.viewType=VK_IMAGE_VIEW_TYPE_2D_ARRAY;viewInfo.format=imageInfo.format;viewInfo.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,layers};VkImageView view;check(vkCreateImageView(device,&viewInfo,nullptr,&view));
    VkCommandPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};poolInfo.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;poolInfo.queueFamilyIndex=family;VkCommandPool pool;check(vkCreateCommandPool(device,&poolInfo,nullptr,&pool));VkCommandBufferAllocateInfo commandInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};commandInfo.commandPool=pool;commandInfo.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;commandInfo.commandBufferCount=1;VkCommandBuffer command;check(vkAllocateCommandBuffers(device,&commandInfo,&command));
    {
        RayNrdDenoiser nrd(physical,device,argv[1],size,size,transmission?RayNrdDenoiser::Signal::Transmission:specular?RayNrdDenoiser::Signal::Specular:RayNrdDenoiser::Signal::Diffuse);
        std::cout<<(specular?"REBLUR_SPECULAR":"REBLUR_DIFFUSE")<<'\n';
        RayNrdDenoiser::Frame frame;frame.width=frame.height=size;frame.view=glm::lookAtRH(glm::vec3(0,0,5),glm::vec3(0),glm::vec3(0,1,0));frame.projection=glm::perspectiveRH_NO(glm::radians(60.f),1.f,.1f,100.f);
        std::vector<glm::vec4> records(14,glm::vec4(0));for(int i=0;i<4;++i)records[5+i]=glm::mat4(1)[i];records[9].x=1;frame.motionCount=2;frame.diffuseFallbackOnly=fallbackOnly;
        auto* inputs=static_cast<glm::vec4*>(upload.mapped);double rawError=0,filteredError=0;
        for(uint32_t index=0;index<(transmission?53u:fallbackOnly?51u:49u);++index){
            std::memset(inputs,0,size*size*layers*sizeof(glm::vec4));frame.bank=index%2;frame.reset=index==0||index==48;
            // Preserve history while the plane translates tangentially. Camera
            // motion is supplied separately by the current/previous matrices.
            records[8].x=index>=36?-.025f:0.f;records[9].w=index>=40?10.f:0.f;
            float multiplier=fallbackOnly&&index>=49?1.f:transmission&&index>=49?float(index==49?4:index==50?3:index==51?2:1):index==48?2.f:1.f;rawError=0;
            for(uint32_t y=0;y<size;++y)for(uint32_t x=0;x<size;++x){auto pixel=y*size+x;
                inputs[(frame.bank*6)*size*size+pixel]=glm::vec4((float(x)+.5f)/size*5.7735f-2.88675f,(float(y)+.5f)/size*5.7735f-2.88675f,0,1);
                inputs[15*size*size+pixel]=glm::vec4(glm::vec3(inputs[(frame.bank*6)*size*size+pixel])+glm::vec3(-.025f,0,0),1);
                inputs[(frame.bank*6+1)*size*size+pixel]=glm::vec4(0,0,1,specular?.35f:1.f);
                uint32_t random=(pixel+1)*747796405u+(index+1)*2891336453u;random=((random^(random>>16))*2246822519u);float noise=.2f+1.6f*float(random&65535u)/65535.f;
                glm::vec3 expected=glm::vec3(.75f+.5f*(float(y)+.5f)/size,1.5f,2.f)*multiplier;
                inputs[4*size*size+pixel]=glm::vec4(expected*noise,7.25f);
                if(specular)inputs[3*size*size+pixel]=glm::vec4(expected*noise,3.f);inputs[(9+frame.bank*2)*size*size+pixel].w=2;
                if(fallbackOnly){
                    bool probe=x<20||(index==49&&x<32);
                    inputs[(10+frame.bank*2)*size*size+pixel]=glm::vec4(0,1,probe?0.f:1.f,probe?1.f:0.f);
                    bool oldProbe=x<20||(index==50&&x<32);
                    inputs[(10+(1-frame.bank)*2)*size*size+pixel]=glm::vec4(0,1,oldProbe?0.f:1.f,oldProbe?1.f:0.f);
                    if(probe)inputs[4*size*size+pixel]=glm::vec4(9.125f,3.0625f,7.875f,7.25f);
                }
                if(transmission){
                    // Alternating receiver texels must survive lighting filtering.
                    float albedo=(x/2)%2?.2f:1.f;
                    inputs[5*size*size+pixel]=glm::vec4(expected*albedo*noise,index==52?0.f:3.f);
                    float key=index>=49?456.f:123.f;glm::vec3 receiver(index>=50?.5f:0.f,0,-2);
                    inputs[(18+frame.bank)*size*size+pixel]=glm::vec4(.5f,.5f,albedo<.5f?3355443.f:16777215.f,.35f);
                    inputs[(16+frame.bank)*size*size+pixel]=glm::vec4(receiver,index==51?-key:index==52?0.f:key);
                    float oldKey=index>=50?456.f:123.f;glm::vec3 oldReceiver(index>=51?.5f:0.f,0,-2);
                    inputs[(16+1-frame.bank)*size*size+pixel]=glm::vec4(oldReceiver,oldKey);
                }
                if(x>=8&&x<size-8&&y>=8&&y<size-8)rawError+=std::pow(double(expected.r)*(noise-1),2);
            }
            check(vkResetCommandBuffer(command,0));VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};check(vkBeginCommandBuffer(command,&begin));
            VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};barrier.oldLayout=index==0?VK_IMAGE_LAYOUT_UNDEFINED:VK_IMAGE_LAYOUT_GENERAL;barrier.newLayout=VK_IMAGE_LAYOUT_GENERAL;barrier.srcAccessMask=index==0?0:VK_ACCESS_SHADER_WRITE_BIT|VK_ACCESS_TRANSFER_READ_BIT;barrier.dstAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;barrier.srcQueueFamilyIndex=barrier.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;barrier.image=image;barrier.subresourceRange=viewInfo.subresourceRange;vkCmdPipelineBarrier(command,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,nullptr,0,nullptr,1,&barrier);
            VkBufferImageCopy copy{};copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,layers};copy.imageExtent={size,size,1};vkCmdCopyBufferToImage(command,upload.buffer,image,VK_IMAGE_LAYOUT_GENERAL,1,&copy);
            VkMemoryBarrier transfer{VK_STRUCTURE_TYPE_MEMORY_BARRIER};transfer.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;transfer.dstAccessMask=VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT;vkCmdPipelineBarrier(command,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,1,&transfer,0,nullptr,0,nullptr);
            nrd.record(command,view,frame,records);
            transfer.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;transfer.dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT;vkCmdPipelineBarrier(command,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,1,&transfer,0,nullptr,0,nullptr);
            copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,transmission?5u:specular?3u:4u,specular&&!transmission?2u:1u};vkCmdCopyImageToBuffer(command,image,VK_IMAGE_LAYOUT_GENERAL,download.buffer,1,&copy);
            transfer.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;transfer.dstAccessMask=VK_ACCESS_HOST_READ_BIT;vkCmdPipelineBarrier(command,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&transfer,0,nullptr,0,nullptr);check(vkEndCommandBuffer(command));
            VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};submit.commandBufferCount=1;submit.pCommandBuffers=&command;check(vkQueueSubmit(queue,1,&submit,VK_NULL_HANDLE));check(vkQueueWaitIdle(queue));
            auto* result=static_cast<glm::vec4*>(download.mapped);double mean=0,lower=0,upper=0;filteredError=0;
            for(uint32_t y=8;y<size-8;++y)for(uint32_t x=8;x<size-8;++x){auto value=result[y*size+x];
                if(fallbackOnly&&(x<20||(index==49&&x<32))){require(value==glm::vec4(9.125f,3.0625f,7.875f,7.25f),"NRD modified supported RC reconstruction");continue;}
if(transmission)value.r/=((x/2)%2?.2f:1.f);require(std::isfinite(value.x)&&std::isfinite(value.y)&&std::isfinite(value.z),"NRD produced nonfinite lighting");require(value.a==(transmission&&index==52?0.f:specular?3.f:7.25f),"NRD overwrote hit-distance or shadow metadata");if(specular&&!transmission)require(result[size*size+y*size+x].a==7.25f,"Specular NRD overwrote diffuse shadow metadata");float expected=(.75f+.5f*(float(y)+.5f)/size)*multiplier;filteredError+=std::pow(value.r-expected,2);mean+=value.r;if(y<24)lower+=value.r;if(y>=40)upper+=value.r;}
            mean/=fallbackOnly?(index==49?24*48:36*48):48*48;
            if(index==47){if(transmission)std::cout<<"Receiver texture demodulation/remodulation: ";require(std::abs(mean-1.0)<.15,"NRD changed the mean illumination");require(filteredError<rawError*.5,"NRD failed to reduce actual noise variance");require(upper>lower+(fallbackOnly?36:48)*16*.1,"NRD output vertical orientation is wrong");std::cout<<"PASS: noise MSE "<<rawError/(48*48)<<" -> "<<filteredError/(48*48)<<"; mean="<<mean<<"; rigid + deformation motion/orientation/metadata preserved\n";}
            if((transmission||fallbackOnly)&&index>=49){require(std::abs(mean-multiplier)<multiplier*.15,"NRD retained incompatible path/receiver or probe history");std::cout<<(fallbackOnly?"PASS: RC probe preservation / fallback transition ":"PASS: transmission path/receiver/dispersion/invalid case ")<<index<<" mean="<<mean<<'\n';}
            if(index==48){require(mean>1.6&&mean<2.4,"NRD history reset retained stale illumination");std::cout<<"PASS: lighting history reset, mean="<<mean<<'\n';}
        }
    }
    vkDestroyCommandPool(device,pool,nullptr);vkDestroyImageView(device,view,nullptr);vkDestroyImage(device,image,nullptr);vkFreeMemory(device,memory,nullptr);
    for(auto& b:{upload,download}){vkUnmapMemory(device,b.memory);vkDestroyBuffer(device,b.buffer,nullptr);vkFreeMemory(device,b.memory,nullptr);}vkDestroyDevice(device,nullptr);vkDestroyInstance(instance,nullptr);
}catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
