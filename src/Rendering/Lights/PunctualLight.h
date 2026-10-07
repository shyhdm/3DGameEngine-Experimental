#pragma once
#include <glm/glm.hpp>
namespace engine {
struct PointLight {
    glm::vec3 color{1};
    float intensity=10,range=10,radius=0;
    bool enabled=true,debugGrid=false,unlimitedRange=false;
};
struct SpotLight : PointLight {
    float innerDegrees=20,outerDegrees=30;
};
struct PunctualLightData {
    int type=1;
    glm::vec3 position{0},direction{0,0,-1},color{1};
    float intensity=1,range=0,innerCos=1,outerCos=.70710678f,radius=0;
};
}
