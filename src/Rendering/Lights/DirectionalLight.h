#pragma once
#include <glm/glm.hpp>
#include <cmath>

namespace engine {
// 平行光的参数与方向换算；场景拥有实例，Object 仅引用它。
class DirectionalLight final {
public:
    float azimuth=21.f,elevation=59.f;
    glm::vec3 color{1};
    float intensity=3.f;
    float angularDiameter=0.f; // Degrees; zero keeps a point-like sun.

    [[nodiscard]] glm::vec3 direction() const noexcept {
        const float az=glm::radians(std::remainder(azimuth,360.f));
        const float el=glm::radians(std::remainder(elevation,360.f));
        // 方位从 +Z 朝 +X 增加；返回光线传播方向，角度可跨越任意圈数。
        return -glm::vec3{std::sin(az)*std::cos(el),std::sin(el),std::cos(az)*std::cos(el)};
    }
    [[nodiscard]] glm::vec3 radiance() const noexcept { return color*intensity; }
};
} // namespace engine
