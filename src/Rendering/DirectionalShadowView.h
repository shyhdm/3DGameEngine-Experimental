#pragma once
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>

namespace engine {
// Keep the original world-space texel density and depth range. Only translate
// the light volume toward the camera's nearby view; do not fit the far plane.
inline glm::mat4 directionalShadowView(const glm::mat4& view,glm::vec3 toLight,int resolution) {
    constexpr double extent=18.,lookAhead=12.;
    const double texel=2.*extent/std::max(resolution,4);
    const auto inverseView=glm::inverse(glm::dmat4(view));
    const auto center=inverseView*glm::dvec4(0,0,-lookAhead,1);
    const auto direction=glm::normalize(glm::dvec3(toLight));
    const auto up=std::abs(direction.y)>.99?glm::dvec3(0,0,1):glm::dvec3(0,1,0);
    const auto lightView=glm::lookAtRH(direction,glm::dvec3(0),up);
    auto lightCenter=glm::dvec3(lightView*center);
    lightCenter=glm::round(lightCenter/texel)*texel;
    // Match the original eye distance 40 and near/far 1/100, preserving bias.
    return glm::mat4(glm::orthoRH_NO(lightCenter.x-extent,lightCenter.x+extent,
        lightCenter.y-extent,lightCenter.y+extent,-lightCenter.z-39.,
        -lightCenter.z+60.)*lightView);
}
} // namespace engine
