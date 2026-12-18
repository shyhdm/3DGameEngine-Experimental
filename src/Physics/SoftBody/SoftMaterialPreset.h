#pragma once
#include <cmath>

namespace engine {
struct SoftMaterialPreset {
    const char* name;
    float stiffness,poisson,damping;

    template<class Body> void apply(Body& body)const {
        body.SetMaterial(stiffness,poisson);
        body.SetElasticityDamping(damping);
    }
};
inline constexpr SoftMaterialPreset softMaterialPresets[]={
    {"橡胶",.5f,.45f,.03f},
    {"果冻",.006f,.42f,.01f},
    {"普通海绵",.03f,.10f,.10f},
    {"记忆海绵",.03f,.10f,.50f}
};
// The saved coefficients are authoritative even for older scenes.
inline const SoftMaterialPreset* findSoftMaterial(float stiffness,float poisson,float damping){
    for(const auto& p:softMaterialPresets)
        if(std::abs(p.stiffness-stiffness)<1e-6f&&std::abs(p.poisson-poisson)<1e-6f&&std::abs(p.damping-damping)<1e-6f)return &p;
    return nullptr;
}
}
