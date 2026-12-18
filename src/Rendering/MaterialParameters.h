#pragma once
#include <glm/glm.hpp>

namespace engine {
struct MetallicRoughnessParameters {
    int metallicChannel=0,roughnessChannel=0;
    float metallic=0,roughness=.3f;
    bool operator==(const MetallicRoughnessParameters&)const=default;
    void bind(auto& target)const{
        target.set("metallicChannel",metallicChannel);
        target.set("roughnessChannel",roughnessChannel);
        target.set("metallic",metallic);
        target.set("roughness",roughness);
    }
};
struct ClearcoatParameters {
    float clearcoat=0,clearcoatRoughness=.1f,clearcoatNormalScale=1;
    bool operator==(const ClearcoatParameters&)const=default;
    void bind(auto& target)const{
        target.set("clearcoat",clearcoat);
        target.set("clearcoatRoughness",clearcoatRoughness);
        target.set("clearcoatNormalScale",clearcoatNormalScale);
    }
};
struct SheenParameters {
    glm::vec3 sheenColor{0};
    float sheenRoughness=.5f;
    bool operator==(const SheenParameters&)const=default;
    void bind(auto& target)const{
        target.set("sheenColor",sheenColor);
        target.set("sheenRoughness",sheenRoughness);
    }
};
struct SpecularParameters {
    float specularFactor=1;
    glm::vec3 specularColor{1};
    bool operator==(const SpecularParameters&)const=default;
    void bind(auto& target)const{
        target.set("specularFactor",specularFactor);
        target.set("specularColor",specularColor);
    }
};
struct AnisotropyParameters {
    float anisotropy=0,anisotropyRotation=0;
    bool operator==(const AnisotropyParameters&)const=default;
    void bind(auto& target)const{
        target.set("anisotropy",anisotropy);
        target.set("anisotropyRotation",anisotropyRotation);
    }
};
struct IridescenceParameters {
    float iridescence=0,iridescenceIor=1.3f,iridescenceThicknessMin=100,iridescenceThicknessMax=400;
    bool operator==(const IridescenceParameters&)const=default;
    void bind(auto& target)const{
        target.set("iridescence",iridescence);
        target.set("iridescenceIor",iridescenceIor);
        target.set("iridescenceThicknessMin",iridescenceThicknessMin);
        target.set("iridescenceThicknessMax",iridescenceThicknessMax);
    }
};
struct GlassParameters {
    float transmission=0,ior=1.5f,dispersion=0;
    bool operator==(const GlassParameters&)const=default;
    void bind(auto& target)const{
        target.set("transmission",transmission);
        target.set("ior",ior);
        target.set("dispersion",dispersion);
    }
};
struct AbsorptionParameters {
    float thickness=0,attenuationDistance=0;
    glm::vec3 attenuationColor{1};
    bool operator==(const AbsorptionParameters&)const=default;
    void bind(auto& target)const{
        target.set("thickness",thickness);
        target.set("attenuationDistance",attenuationDistance);
        target.set("attenuationColor",attenuationColor);
    }
};
struct DiffuseTransmissionParameters {
    float diffuseTransmission=0;
    glm::vec3 diffuseTransmissionColor{1};
    bool operator==(const DiffuseTransmissionParameters&)const=default;
    void bind(auto& target)const{
        target.set("diffuseTransmission",diffuseTransmission);
        target.set("diffuseTransmissionColor",diffuseTransmissionColor);
    }
};
struct RetroreflectionParameters {
    float retroreflection=0;
    bool operator==(const RetroreflectionParameters&)const=default;
    void bind(auto& target)const{
        target.set("retroreflection",retroreflection);
    }
};
struct VolumeParameters {
    float volumeScatter=0,scatterAnisotropy=0;
    glm::vec3 multiscatterColor{0};
    bool operator==(const VolumeParameters&)const=default;
    void bind(auto& target)const{
        target.set("volumeScatter",volumeScatter);
        target.set("scatterAnisotropy",scatterAnisotropy);
        target.set("multiscatterColor",multiscatterColor);
    }
};
// These shaders reuse optical values from the asset. Views expose only their
// own inputs, with no second copy to synchronize on edits or undo.
struct DiamondParameters {
    float &roughness,&ior;
    glm::vec3& attenuationColor;
    float &attenuationDistance,&dispersion;
};
struct JellyParameters {
    float &roughness,&clearcoat,&transmission,&ior,&thickness;
    glm::vec3& attenuationColor;
    float& attenuationDistance;
};
struct ClassicParameters {
    float &specular,&shininess,&diffuse;
};
} // namespace engine
