#pragma once
#include <glm/glm.hpp>
namespace engine::particles {
struct SceneLight {
    static inline glm::vec3 sun{0,1,0};
    static inline glm::vec3 interiorPosition{};
    static inline float interiorPower=0;
    static glm::vec3 Direction(){return sun;}
    template<class S> static void ApplyInterior(S& s){
        s.SetVector3("interiorPosition",interiorPosition);s.SetFloat("interiorPower",interiorPower);
    }
};
}
