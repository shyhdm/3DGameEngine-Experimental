#pragma once
#include <glm/glm.hpp>
#include "Rendering/SurfaceProgram.h"
#include <variant>
#include <type_traits>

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
struct IorParameters {
    float ior=1.5f;
    bool operator==(const IorParameters&)const=default;
    void bind(auto& target)const{target.set("ior",ior);}
};
struct GlassParameters : IorParameters {
    float transmission=0,dispersion=0;
    bool operator==(const GlassParameters&)const=default;
    void bind(auto& target)const{
        target.set("transmission",transmission);
        IorParameters::bind(target);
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
struct SurfaceInputs :
    MetallicRoughnessParameters,
    ClearcoatParameters,
    SheenParameters,
    SpecularParameters,
    AnisotropyParameters,
    IridescenceParameters,
    GlassParameters,
    AbsorptionParameters,
    DiffuseTransmissionParameters,
    RetroreflectionParameters,
    VolumeParameters {
    bool operator==(const SurfaceInputs&)const=default;
    // Shared non-color passes need a complete snapshot, including resets between objects.
    void bindAuxiliary(auto& target)const{
        MetallicRoughnessParameters::bind(target);
        ClearcoatParameters::bind(target);
        SheenParameters::bind(target);
        SpecularParameters::bind(target);
        AnisotropyParameters::bind(target);
        IridescenceParameters::bind(target);
        GlassParameters::bind(target);
        AbsorptionParameters::bind(target);
        DiffuseTransmissionParameters::bind(target);
        RetroreflectionParameters::bind(target);
        VolumeParameters::bind(target);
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
// Color passes own typed packets. No references to editor drafts survive a draw.
namespace surface {
using P=SurfaceProgram;
struct Base {
    MetallicRoughnessParameters base;
    void bind(auto& t)const{base.bind(t);}
};
template<class... Layers> struct Lit : Base,Layers... {
    explicit Lit(const SurfaceInputs& s):Base{s},Layers(s)...{}
    void bind(auto& t)const{Base::bind(t);(Layers::bind(t),...);}
};
struct Glass : Lit<GlassParameters,AbsorptionParameters>{
    using Lit::Lit;
};
struct Volume : Lit<VolumeParameters,AbsorptionParameters>{
    using Lit::Lit;
};
struct Diamond {
    float roughness,ior,distance,dispersion,transmission;
    glm::vec3 absorption;
    void bind(auto& t)const{
        t.set("roughness",roughness);t.set("ior",ior);t.set("dispersion",dispersion);
        t.set("attenuationColor",absorption);t.set("attenuationDistance",distance);
        t.set("transmission",transmission);
    }
};
struct Bubble {
    IridescenceParameters film;
    float roughness;
    void bind(auto& t)const{film.bind(t);t.set("roughness",roughness);}
};
struct Jelly {
    float roughness,clearcoat,transmission,ior,thickness,distance;
    glm::vec3 absorption;
    void bind(auto& t)const{
        t.set("roughness",roughness);t.set("clearcoat",clearcoat);t.set("transmission",transmission);
        t.set("ior",ior);t.set("thickness",thickness);
        t.set("attenuationColor",absorption);t.set("attenuationDistance",distance);
    }
};
struct Unlit {
    void bind(auto& t)const{t.set("unlit",true);}
};
struct Classic {
    float diffuse;
    void bind(auto& t)const{t.set("diffuseStrength",diffuse);}
};
// The editor and the GPU binder traverse the same typed layers in the same order.
template<class Inputs,class Visitor>
void visitLayers(unsigned mask,Inputs& inputs,Visitor visit){
    auto layer=[&]<class T>(std::type_identity<T>){
        using Layer=std::conditional_t<std::is_const_v<Inputs>,const T,T>;
        visit(static_cast<Layer&>(inputs));
    };
    mask=P::layers(mask);
    layer(std::type_identity<MetallicRoughnessParameters>{});
    if(mask&(P::Coat))layer(std::type_identity<ClearcoatParameters>{});
    if(mask&(P::Velvet))layer(std::type_identity<SheenParameters>{});
    if(mask&(P::Specular))layer(std::type_identity<SpecularParameters>{});
    if(mask&(P::Brushed))layer(std::type_identity<AnisotropyParameters>{});
    if(mask&(P::Film))layer(std::type_identity<IridescenceParameters>{});
    if(mask&(P::Glass))layer(std::type_identity<GlassParameters>{});
    else if(mask&(P::Refraction))layer(std::type_identity<IorParameters>{});
    if(mask&(P::Glass|P::Scatter))layer(std::type_identity<AbsorptionParameters>{});
    if(mask&(P::Translucent))layer(std::type_identity<DiffuseTransmissionParameters>{});
    if(mask&(P::Retro))layer(std::type_identity<RetroreflectionParameters>{});
    if(mask&(P::Scatter))layer(std::type_identity<VolumeParameters>{});
}
// Imported multi-extension materials get their own program per combination.
struct Composite {
    unsigned mask;
    SurfaceInputs inputs;
    void bind(auto& t)const{
        visitLayers(mask,inputs,[&](const auto& layer){layer.bind(t);});
    }
};
using Packet=std::variant<Base,Classic,Unlit,Jelly,Bubble,Diamond,Glass,Volume,Composite,
    Lit<IorParameters>,Lit<ClearcoatParameters>,Lit<SheenParameters>,Lit<SpecularParameters>,Lit<AnisotropyParameters>,
    Lit<IridescenceParameters>,Lit<DiffuseTransmissionParameters>,Lit<RetroreflectionParameters>>;
inline Packet packet(unsigned key,const SurfaceInputs& s){
    switch(P::layers(key)){
    case 0:return Base{s};
    case P::Unlit:return Unlit{};
    case P::Bubble:return Bubble{static_cast<const IridescenceParameters&>(s),s.roughness};
    case P::Jelly:return Jelly{s.roughness,s.clearcoat,s.transmission,s.ior,s.thickness,s.attenuationDistance,s.attenuationColor};
    case P::Diamond:return Diamond{s.roughness,s.ior,s.attenuationDistance,s.dispersion,s.transmission,s.attenuationColor};
    case P::Refraction:return Lit<IorParameters>{s};
    case P::Glass:return Glass{s};
    case P::Scatter:return Volume{s};
    case P::Coat:return Lit<ClearcoatParameters>{s};
    case P::Velvet:return Lit<SheenParameters>{s};
    case P::Specular:return Lit<SpecularParameters>{s};
    case P::Brushed:return Lit<AnisotropyParameters>{s};
    case P::Film:return Lit<IridescenceParameters>{s};
    case P::Translucent:return Lit<DiffuseTransmissionParameters>{s};
    case P::Retro:return Lit<RetroreflectionParameters>{s};
    default:return Composite{key,s};
    }
}
} // namespace surface
} // namespace engine
