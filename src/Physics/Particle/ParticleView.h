#pragma once
#include <glm/glm.hpp>
namespace engine::particles {
struct Camera {
    glm::mat4 view, projection;
    unsigned environment=0;
    glm::vec3 position{};
    const glm::mat4& GetViewMatrix()const{return view;}
    const glm::mat4& GetProjectionMatrix(float)const{return projection;}
};
}
