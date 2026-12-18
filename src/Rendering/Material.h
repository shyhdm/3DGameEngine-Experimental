#pragma once
#include "Rendering/MaterialParameters.h"
#include "Rendering/Shader.h"
#include "Rendering/Texture.h"
#include <glm/glm.hpp>
#include <map>
#include <variant>
#include <array>
#include <memory>
#include <tuple>

namespace engine {
// 每个模板和实例各自持有参数，切换材质不修改模型或碰撞。
inline constexpr std::size_t materialMapCount=21;
inline constexpr std::array<const char*,materialMapCount> materialMapNames={
    "baseTexture","normalTexture","metallicTexture","roughnessTexture","aoTexture","emissiveTexture",
    "clearcoatTexture","clearcoatRoughnessTexture","clearcoatNormalTexture","sheenColorTexture","sheenRoughnessTexture",
    "specularTexture","specularColorTexture","anisotropyTexture","iridescenceTexture","iridescenceThicknessTexture",
    "transmissionTexture","thicknessTexture","diffuseTransmissionTexture","diffuseTransmissionColorTexture","retroreflectionTexture"};
struct TextureRotationAnimation {std::vector<float> times,values;};
struct MaterialMapping {
    bool operator==(const MaterialMapping&)const=default;
    int uv=0,wrapS=10497,wrapT=10497,minFilter=9987,magFilter=9729;
    glm::vec2 offset{0},scale{1};float rotation=0;
    std::shared_ptr<const TextureRotationAnimation> animation;
};
// Keep legacy field names accessible to scene codecs and glTF import.
struct MaterialSettings :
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
    bool jelly=false,diamond=false;
    bool useJelly()const{return jelly&&!unlit&&transmission>0&&thickness>0&&metallic<1;}
    bool operator==(const MaterialSettings&)const=default;
    std::string id="material.standard";
    std::string name="Standard";
    std::array<std::shared_ptr<const std::vector<std::uint8_t>>,materialMapCount> images{};
    std::array<MaterialMapping,materialMapCount> mappings{};
    std::array<std::filesystem::path,materialMapCount-6> extraTextures{};
    bool doubleSided=false;
    std::filesystem::path texture,normalTexture,metallicTexture,roughnessTexture,aoTexture,emissiveTexture;
    glm::vec3 emissiveColor{1};
    float normalScale=1,aoStrength=1,emissiveStrength=0;
    glm::vec2 tiling{1};
    float ambient=.2f,diffuse=.8f;
    int alphaMode=0;float opacity=1,alphaCutoff=.5f;
    bool unlit=false;
    // Material labels affect editing, not the pixels submitted to the renderer.
    auto renderKey()const{return std::tie(jelly,diamond,images,mappings,extraTextures,metallicChannel,roughnessChannel,doubleSided,texture,normalTexture,metallicTexture,roughnessTexture,aoTexture,emissiveTexture,emissiveColor,normalScale,aoStrength,emissiveStrength,tiling,metallic,roughness,ambient,diffuse,clearcoat,clearcoatRoughness,clearcoatNormalScale,alphaMode,opacity,alphaCutoff,unlit,sheenColor,specularColor,attenuationColor,diffuseTransmissionColor,sheenRoughness,specularFactor,anisotropy,anisotropyRotation,iridescence,iridescenceIor,iridescenceThicknessMin,iridescenceThicknessMax,transmission,ior,thickness,attenuationDistance,dispersion,diffuseTransmission,retroreflection,volumeScatter,scatterAnisotropy,multiscatterColor);}
    bool renderEquivalent(const MaterialSettings& other)const{return renderKey()==other.renderKey();}
    // A glTF material can combine several independent PBR extensions.
    enum Effect : unsigned {
        Coat=1, Velvet=2, Specular=4, Brushed=8, Film=16, Glass=32,
        Translucent=64, Retro=128, Scatter=256, Refraction=512
    };
    unsigned effects()const {
        unsigned mask=0;
        if(clearcoat>0)mask|=Coat;
        if(glm::any(glm::greaterThan(sheenColor,glm::vec3(0))))mask|=Velvet;
        if(specularFactor!=1||specularColor!=glm::vec3(1))mask|=Specular;
        if(anisotropy>0)mask|=Brushed;
        if(iridescence>0)mask|=Film;
        if(transmission>0)mask|=Glass;
        if(diffuseTransmission>0)mask|=Translucent;
        if(retroreflection>0)mask|=Retro;
        if(volumeScatter>0)mask|=Scatter;
        if(ior!=1.5f)mask|=Refraction;
        static constexpr std::array<Effect,materialMapCount-6> extensions={
            Coat,Coat,Coat,Velvet,Velvet,Specular,Specular,Brushed,Film,Film,
            Glass,Glass,Translucent,Translucent,Retro};
        for(std::size_t i=6;i<materialMapCount;++i)
            if(images[i]||!extraTextures[i-6].empty())mask|=extensions[i-6];
        return mask;
    }
    bool advanced()const{return effects()!=0;}
    bool transparent(bool pbr=true)const{return alphaMode==2||(pbr&&!unlit&&transmission>0);}
};
// Non-owning shader/texture references must outlive the material.
class Material final {
public:
    using Uniform = std::variant<bool,int,float,glm::vec2,glm::vec3,glm::vec4,glm::mat4>;
    explicit Material(Shader& shader) : shader_(shader) {}
    [[nodiscard]] Shader& shader() const noexcept { return shader_; }
    void set(const std::string& name, Uniform value) { uniforms_.insert_or_assign(name,std::move(value)); }
    void setTexture(const std::string& name,const Texture& texture,unsigned int unit,GLuint sampler=0) {
        textures_.insert_or_assign(name,TextureBinding{&texture,unit,sampler});
    }
    void setPunctualLighting(bool enabled){punctualLighting_=enabled;}
    bool usesPbr()const{return litPass_!="LitClassic";}
    void setLitPass(bool advanced,bool pbr=true){litPass_=pbr?(advanced?"Lit":"LitBasic"):"LitClassic";}
    void clearUniform(const std::string& name){uniforms_.erase(name);}
    void clearTexture(const std::string& name) { textures_.erase(name); }
    // Valid only for an uninterrupted run of ordinary rigid draws in a single pass.
    struct BindingCache {
        struct Entry { std::uint64_t identity=0; GLuint sampler=0; };
        std::array<Entry,32> units{};
    };
    void use(const std::string& pass="Default",BindingCache* cache=nullptr) {
        const std::string& selected=punctualLighting_?(litPass_=="LitBasic"?basicPunctualPass_:litPass_=="LitClassic"?classicPunctualPass_:litPass_):litPass_;
        shader_.usePass(pass=="Lit"&&shader_.passes().contains(Shader::normalizePassName(selected))?selected:pass);
        auto batch=shader_.uniformBatch();
        for (const auto& [name,value] : uniforms_) std::visit([&](const auto& v) { apply(name,v); },value);
        for (const auto& [name,binding] : textures_) {
            if(!shader_.hasUniform(name))continue;
            auto* last=cache&&binding.unit<cache->units.size()?&cache->units[binding.unit]:nullptr;
            const auto id=binding.texture->identity();
            if(!last||!id||last->identity!=id||last->sampler!=binding.sampler){
                binding.texture->bind(binding.unit);gl::BindSampler(binding.unit,binding.sampler);
                if(last)*last={id,binding.sampler};
            }
            shader_.setInt(name,static_cast<int>(binding.unit));
        }
    }
private:
    struct TextureBinding { const Texture* texture; unsigned int unit;GLuint sampler; };
    bool punctualLighting_=false;
    inline static const std::string basicPunctualPass_="LitBasicPunctual",classicPunctualPass_="LitClassicPunctual";
    std::string litPass_="Lit";
    Shader& shader_;
    std::map<std::string,Uniform> uniforms_;
    std::map<std::string,TextureBinding> textures_;
    void apply(const std::string& n,bool v) { shader_.setBool(n,v); }
    void apply(const std::string& n,int v) { shader_.setInt(n,v); }
    void apply(const std::string& n,float v) { shader_.setFloat(n,v); }
    void apply(const std::string& n,const glm::vec2& v) { shader_.setVector2(n,v); }
    void apply(const std::string& n,const glm::vec3& v) { shader_.setVector3(n,v); }
    void apply(const std::string& n,const glm::vec4& v) { shader_.setVector4(n,v); }
    void apply(const std::string& n,const glm::mat4& v) { shader_.setMatrix4(n,v); }
};
} // namespace engine
