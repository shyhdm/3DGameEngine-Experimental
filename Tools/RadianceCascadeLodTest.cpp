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
    constexpr int cases=15;auto output=allocate(cases*3*64*4*sizeof(float));auto stats=allocate(cases*80*sizeof(uint32_t));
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
    const char* names[]={"LOD disabled","2x2 flat","4x4 flat","4x4 fallback","object boundary","depth boundary","normal boundary","partial viewport","thin background hole","near field","spacing multiplier 4","spacing multiplier .25","empty viewport","normal-mapped supported SH","normal-mapped fallback"};
    std::array<int,cases> expected{64,16,4,4,22,22,22,-1,-1,64,4,64,0,4,36};
    for(int test=0;test<cases;++test){auto* c=counts+test*80;int width=test==7?7:8,height=test==7?5:8;int visible=test==12?0:width*height-(test==8?1:0);
        require(c[0]==uint32_t(visible),"visible count mismatch");if(expected[test]>=0)require(c[68]==uint32_t(expected[test]),"evaluation count mismatch");
        require(c[68]+c[70]+c[71]==c[0],"shared/evaluation accounting mismatch");require(c[69]==(test==3?4u:test==14?36u:0u),"fallback executed per pixel instead of per representative");require(c[1]==(test==3||test==14?64u:0u),"fallback coverage mismatch");
        for(int y=0;y<height;++y)for(int x=0;x<width;++x){auto* value=values+(test*3*64+y*8+x)*4;
            require(std::isfinite(value[0])&&std::isfinite(value[1])&&std::isfinite(value[2]),"nonfinite output");require(value[3]==float(y*8+x),"per-pixel direct visibility was overwritten");
            if(test==12||(test==8&&x==1&&y==1))continue;
            int donorX=int(std::lround(value[0]*100)),donorY=int(std::lround(value[1]*100));require(donorX>=0&&donorX<width&&donorY>=0&&donorY<height,"invalid donor at viewport edge");
            if(test==4||test==5||test==6)require((x==3)==(donorX==3),"shared lighting crossed discontinuity");if(test==8)require(!(donorX==1&&donorY==1),"background hole used as donor");
        }
        std::cout<<names[test]<<": "<<c[68]<<" evaluations / "<<c[0]<<" visible pixels; PASS\n";
    }
    vkDestroyCommandPool(device,commandPool,nullptr);vkDestroyPipeline(device,pipeline,nullptr);vkDestroyShaderModule(device,module,nullptr);vkDestroyDescriptorPool(device,pool,nullptr);vkDestroyPipelineLayout(device,pipelineLayout,nullptr);vkDestroyDescriptorSetLayout(device,layout,nullptr);
    for(auto b:{output,stats}){vkUnmapMemory(device,b.memory);vkDestroyBuffer(device,b.buffer,nullptr);vkFreeMemory(device,b.memory,nullptr);}vkDestroyDevice(device,nullptr);vkDestroyInstance(instance,nullptr);
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
