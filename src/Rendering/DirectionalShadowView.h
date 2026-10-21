#pragma once
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <array>
#include <limits>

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

namespace engine {
struct DirectionalCascades {
    std::array<glm::mat4,4> matrices{};
    glm::vec4 splits{0},biasScales{1};
    int count=4;
};
// Unjittered camera slices; fixed bounding spheres keep the world texel size
// unchanged during camera rotation. Expand upstream for off-camera casters.
inline DirectionalCascades directionalCascades(const glm::mat4& view,const glm::mat4& projection,
        glm::vec3 toLight,float nearPlane,float farPlane,float distance,int resolution,bool enabled=true) {
    DirectionalCascades result;
    if(!enabled){result.count=1;result.matrices.fill(directionalShadowView(view,toLight,resolution));result.splits=glm::vec4(farPlane);return result;}
    const double first=std::max(.001,double(nearPlane));
    const double last=std::max(first+.01,std::min(double(farPlane),double(std::isfinite(distance)?std::clamp(distance,10.f,20000.f):4000.f)));
    result.splits={first,std::min(100.,first+(last-first)*.25),std::min(500.,first+(last-first)*.5),last};
    // Unusually large near planes still produce four nonempty ordered slices.
    for(int i=1;i<3;++i)result.splits[i]=std::max(result.splits[i],float(first+(last-first)*(i+1)*.001));
    const auto inverseProjection=glm::inverse(glm::dmat4(projection)),inverseView=glm::inverse(glm::dmat4(view));
    auto direction=glm::dvec3(toLight);if(!std::isfinite(glm::dot(direction,direction))||glm::length(direction)<1e-8)direction={0,1,0};direction=glm::normalize(direction);
    const auto up=std::abs(direction.y)>.99?glm::dvec3(0,0,1):glm::dvec3(0,1,0);
    const auto lightView=glm::lookAtRH(direction,glm::dvec3(0),up);
    for(int c=0;c<4;++c){
        if(c==0){
            // Preserve the legacy near map's exact XY footprint and texel
            // density, independent of lens, view depth or far shadow distance.
            const double texel=36./std::max(resolution,4);
            auto center=glm::dvec3(lightView*inverseView*glm::dvec4(0,0,-12,1));
            center=glm::round(center/texel)*texel;
            const double upstream=std::max(1000.,last);
            result.matrices[0]=glm::mat4(glm::orthoRH_NO(center.x-18.,center.x+18.,center.y-18.,center.y+18.,-center.z-upstream,-center.z+60.)*lightView);
            result.biasScales[0]=float(99./(upstream+60.));continue;
        }
        const double begin=c>1?std::max(first,double(result.splits[c-1])-(double(result.splits[c-1])-(c>1?double(result.splits[c-2]):first))*.12):first;
        const double end=result.splits[c];std::array<glm::dvec3,8> corners;glm::dvec3 center{0};int index=0;
        for(double depth:{begin,end})for(int y:{-1,1})for(int x:{-1,1}){
            auto ray=inverseProjection*glm::dvec4(x,y,-1,1);ray/=ray.w;
            const auto camera=glm::dvec3(ray)*(depth/-ray.z);corners[index++]=camera;center+=camera;
        }
        center/=8.;double radius=0;for(const auto& p:corners)radius=std::max(radius,glm::length(p-center));
        // Include a full PCF footprint and snapped-center displacement.
        const int tileResolution=std::max(8,c==0?resolution:resolution/2);radius=std::ceil(radius*16.)/16.;radius/=1.-8./tileResolution;
        const double texel=2.*radius/tileResolution;
        auto lightCenter=glm::dvec3(lightView*inverseView*glm::dvec4(center,1));
        lightCenter.x=std::round(lightCenter.x/texel)*texel;lightCenter.y=std::round(lightCenter.y/texel)*texel;lightCenter.z=std::round(lightCenter.z/texel)*texel;
        const double upstream=std::max(1000.,last),downstream=radius+32.;
        const double low=lightCenter.z-downstream,high=lightCenter.z+radius+upstream;
        result.matrices[c]=glm::mat4(glm::orthoRH_NO(lightCenter.x-radius,lightCenter.x+radius,lightCenter.y-radius,lightCenter.y+radius,-high,-low)*lightView);
        result.biasScales[c]=float(99./(high-low));
    }
    return result;
}
} // namespace engine
