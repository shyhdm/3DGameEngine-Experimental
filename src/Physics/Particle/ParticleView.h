#pragma once
#include <glm/glm.hpp>
#include <functional>
namespace engine::particles {
struct Camera {
    glm::mat4 view, projection;
    unsigned environment=0;
    glm::vec3 position{};
    // Optional behind-water color pass. The argument is the reconstructed
    // surface distance texture, in metres along each camera ray.
    std::function<void(unsigned)> behindWater;
    const glm::mat4& GetViewMatrix()const{return view;}
    const glm::mat4& GetProjectionMatrix(float)const{return projection;}
};
}
