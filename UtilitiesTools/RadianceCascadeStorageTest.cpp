#include <vulkan/vulkan.h>
#include <vector>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <cstring>
#include <cmath>
#include <array>
#include <string>
void check(VkResult r){if(r!=VK_SUCCESS)throw std::runtime_error("Vulkan error "+std::to_string(r));}
void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
int main(int argc,char** argv)try{
    require(argc==2,"shader path required");
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};app.apiVersion=VK_API_VERSION_1_2;
    VkInstanceCreateInfo instanceInfo{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};instanceInfo.pApplicationInfo=&app;
    VkInstance instance;check(vkCreateInstance(&instanceInfo,nullptr,&instance));
    uint32_t n=0;check(vkEnumeratePhysicalDevices(instance,&n,nullptr));require(n>0,"no Vulkan GPU");
    std::vector<VkPhysicalDevice> devices(n);check(vkEnumeratePhysicalDevices(instance,&n,devices.data()));
    VkPhysicalDevice physical=devices[0];VkPhysicalDeviceProperties props{};vkGetPhysicalDeviceProperties(physical,&props);
    std::cout<<"GPU: "<<props.deviceName<<"\n";
    vkGetPhysicalDeviceQueueFamilyProperties(physical,&n,nullptr);std::vector<VkQueueFamilyProperties> families(n);vkGetPhysicalDeviceQueueFamilyProperties(physical,&n,families.data());
    uint32_t family=0;while(family<n&&!(families[family].queueFlags&VK_QUEUE_COMPUTE_BIT))++family;require(family<n,"no compute queue");
    float priority=1;VkDeviceQueueCreateInfo queueInfo{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};queueInfo.queueFamilyIndex=family;queueInfo.queueCount=1;queueInfo.pQueuePriorities=&priority;
    VkDeviceCreateInfo deviceInfo{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};deviceInfo.queueCreateInfoCount=1;deviceInfo.pQueueCreateInfos=&queueInfo;
    VkDevice device;check(vkCreateDevice(physical,&deviceInfo,nullptr,&device));VkQueue queue;vkGetDeviceQueue(device,family,0,&queue);
    struct Buffer {VkBuffer buffer;VkDeviceMemory memory;void* mapped;VkDeviceSize size;};
    auto allocate=[&](VkDeviceSize size){Buffer b{};b.size=size;VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};info.size=size;info.usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
        check(vkCreateBuffer(device,&info,nullptr,&b.buffer));VkMemoryRequirements req;vkGetBufferMemoryRequirements(device,b.buffer,&req);
        VkPhysicalDeviceMemoryProperties memoryProps;vkGetPhysicalDeviceMemoryProperties(physical,&memoryProps);uint32_t type=0;
        for(;type<memoryProps.memoryTypeCount;++type)if((req.memoryTypeBits&(1u<<type))&&(memoryProps.memoryTypes[type].propertyFlags&(VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT))==(VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT))break;
        require(type<memoryProps.memoryTypeCount,"coherent memory required");VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};alloc.allocationSize=req.size;alloc.memoryTypeIndex=type;
        check(vkAllocateMemory(device,&alloc,nullptr,&b.memory));check(vkBindBufferMemory(device,b.buffer,b.memory,0));check(vkMapMemory(device,b.memory,0,size,0,&b.mapped));std::memset(b.mapped,0,size);return b;};
    constexpr int cases=1;auto output=allocate(cases*3*64*4*sizeof(float));auto stats=allocate(4096*sizeof(uint32_t));
    std::array<VkDescriptorSetLayoutBinding,2> bindings{};for(int i=0;i<2;++i)bindings[i]={uint32_t(i),VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr};
    VkDescriptorSetLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};layoutInfo.bindingCount=2;layoutInfo.pBindings=bindings.data();VkDescriptorSetLayout layout;check(vkCreateDescriptorSetLayout(device,&layoutInfo,nullptr,&layout));
    VkPipelineLayoutCreateInfo pipelineLayoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};pipelineLayoutInfo.setLayoutCount=1;pipelineLayoutInfo.pSetLayouts=&layout;VkPipelineLayout pipelineLayout;check(vkCreatePipelineLayout(device,&pipelineLayoutInfo,nullptr,&pipelineLayout));
    VkDescriptorPoolSize poolSize{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,2};VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};poolInfo.maxSets=1;poolInfo.poolSizeCount=1;poolInfo.pPoolSizes=&poolSize;VkDescriptorPool pool;check(vkCreateDescriptorPool(device,&poolInfo,nullptr,&pool));
    VkDescriptorSetAllocateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};setInfo.descriptorPool=pool;setInfo.descriptorSetCount=1;setInfo.pSetLayouts=&layout;VkDescriptorSet set;check(vkAllocateDescriptorSets(device,&setInfo,&set));
    std::array<VkDescriptorBufferInfo,2> buffers{{{output.buffer,0,output.size},{stats.buffer,0,stats.size}}};std::array<VkWriteDescriptorSet,2> writes{};
    for(int i=0;i<2;++i){writes[i]={VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};writes[i].dstSet=set;writes[i].dstBinding=i;writes[i].descriptorCount=1;writes[i].descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;writes[i].pBufferInfo=&buffers[i];}vkUpdateDescriptorSets(device,2,writes.data(),0,nullptr);
    std::ifstream file(argv[1],std::ios::binary|std::ios::ate);require(bool(file),"shader not found");auto bytes=file.tellg();std::vector<uint32_t> code(size_t(bytes)/4);file.seekg(0);file.read(reinterpret_cast<char*>(code.data()),bytes);
    VkShaderModuleCreateInfo moduleInfo{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};moduleInfo.codeSize=size_t(bytes);moduleInfo.pCode=code.data();VkShaderModule module;check(vkCreateShaderModule(device,&moduleInfo,nullptr,&module));
    VkComputePipelineCreateInfo pipelineInfo{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};pipelineInfo.layout=pipelineLayout;pipelineInfo.stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};pipelineInfo.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;pipelineInfo.stage.module=module;pipelineInfo.stage.pName="main";VkPipeline pipeline;check(vkCreateComputePipelines(device,VK_NULL_HANDLE,1,&pipelineInfo,nullptr,&pipeline));
    VkCommandPoolCreateInfo commandPoolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};commandPoolInfo.queueFamilyIndex=family;VkCommandPool commandPool;check(vkCreateCommandPool(device,&commandPoolInfo,nullptr,&commandPool));
    VkCommandBufferAllocateInfo commandInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};commandInfo.commandPool=commandPool;commandInfo.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;commandInfo.commandBufferCount=1;VkCommandBuffer command;check(vkAllocateCommandBuffers(device,&commandInfo,&command));
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};check(vkBeginCommandBuffer(command,&begin));vkCmdBindPipeline(command,VK_PIPELINE_BIND_POINT_COMPUTE,pipeline);vkCmdBindDescriptorSets(command,VK_PIPELINE_BIND_POINT_COMPUTE,pipelineLayout,0,1,&set,0,nullptr);vkCmdDispatch(command,1,1,cases);
    VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};barrier.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;barrier.dstAccessMask=VK_ACCESS_HOST_READ_BIT;vkCmdPipelineBarrier(command,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&barrier,0,nullptr,0,nullptr);check(vkEndCommandBuffer(command));
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};submit.commandBufferCount=1;submit.pCommandBuffers=&command;check(vkQueueSubmit(queue,1,&submit,VK_NULL_HANDLE));check(vkQueueWaitIdle(queue));
    auto* counts=static_cast<uint32_t*>(stats.mapped);auto* values=static_cast<float*>(output.mapped);

    for(int level=0;level<2;++level){
        int capacity=level==0?4:16;std::vector<bool> used(capacity,false);int accepted=0;
        for(int lane=0;lane<64;++lane){auto* value=values+(level*64+lane)*4;
            if(value[0]>0){int physical=int(value[1]);require(physical>=0&&physical<capacity,"out-of-range physical mapping");require(!used[physical],"duplicate physical allocation");used[physical]=true;++accepted;require(value[2]==1,"existing allocation was not reused");require(int(value[3])==(physical+(level?4:0))*9,"SH address mismatch");}
            else require(value[1]==-1&&value[2]==0&&value[3]==-1,"overflow published an invalid donor");
        }
        require(accepted==capacity,"wrong accepted reservation count");
        require(counts[256+72+level]==64,"growth demand was not recorded");
        require(counts[256+80+14*128+level]==64,"reuse allocated a second physical slot");
        std::cout<<"PASS level "<<level<<": unique mappings, overflow fallback, SH address, reuse and growth demand\n";
    }
    vkDestroyCommandPool(device,commandPool,nullptr);vkDestroyPipeline(device,pipeline,nullptr);vkDestroyShaderModule(device,module,nullptr);vkDestroyDescriptorPool(device,pool,nullptr);vkDestroyPipelineLayout(device,pipelineLayout,nullptr);vkDestroyDescriptorSetLayout(device,layout,nullptr);
    for(auto b:{output,stats}){vkUnmapMemory(device,b.memory);vkDestroyBuffer(device,b.buffer,nullptr);vkFreeMemory(device,b.memory,nullptr);}vkDestroyDevice(device,nullptr);vkDestroyInstance(instance,nullptr);
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
