#pragma once
#include <vulkan/vulkan.h>
#include <glm/glm.hpp>
#include <filesystem>
#include <memory>
#include <span>

namespace engine {
// Vulkan-owned resources. Record is called only after the previous submission
// has completed, so descriptor/constant storage can be recycled each frame.
class RayNrdDenoiser final {
public:
    enum class Signal {Diffuse,Specular,Transmission};
    struct Frame {
        glm::mat4 view{1},projection{1};
        uint32_t width=0,height=0,bank=0;
        bool reset=false;glm::vec2 jitterPixels{0};uint32_t motionCount=0,motionLayer=15;bool lightingMoving=false;bool geometryMoving=false,diffuseEnabled=true,diffuseFallbackOnly=false;
    };
    RayNrdDenoiser(VkPhysicalDevice physical,VkDevice device,const std::filesystem::path& shaderRoot,uint32_t width,uint32_t height,Signal signal=Signal::Diffuse);
    ~RayNrdDenoiser();
    RayNrdDenoiser(const RayNrdDenoiser&)=delete;
    RayNrdDenoiser& operator=(const RayNrdDenoiser&)=delete;
    void record(VkCommandBuffer command,VkImageView surfaces,const Frame& frame,std::span<const glm::vec4> motion);
    void resetHistory();
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
