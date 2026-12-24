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
struct MaterialSettings : SurfaceInputs {
    unsigned declaredEffects=0;
    bool jelly=false,diamond=false;
    bool useBubble()const{return declaredEffects==SurfaceProgram::Bubble;}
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
    // -1 inherits the material family. Explicit values are instance-local.
    float wettability=-1.f;
    float groundRepeatMeters=0; // Zero keeps authored UVs for non-metric materials.
    glm::vec2 terrainTiling()const{
        // Only LOD patches retain the historical terrain UV domain.
        return groundRepeatMeters>0?tiling*(200.f/groundRepeatMeters):tiling;
    }
    // Only legacy local fabric definitions used generic lighting programs.
    void migrateFabricShader(){
        if(id=="material.cloth.Silk"&&(declaredEffects==Brushed||!declaredEffects))declaredEffects=Silk;
        else if(id=="material.cloth.Cotton"&&(declaredEffects==Velvet||!declaredEffects))declaredEffects=Cotton;
        else if(id=="material.cloth.Denim"&&(declaredEffects==Velvet||!declaredEffects))declaredEffects=Denim;
        else if(id=="material.cloth.Leather"&&!declaredEffects)declaredEffects=Leather;
    }
    const char* localShaderName()const{
        for(auto module:SurfaceProgram::modules)if(module.bit==declaredEffects)return module.name;
        return "StandardLighting";
    }
    void migrateGroundTiling(){
        if(groundRepeatMeters!=0)return;
        if(id=="material.checkerboard")groundRepeatMeters=2;
        else if(id=="material.marble.grid")groundRepeatMeters=4;
        else return;
        tiling/=200.f/groundRepeatMeters;
    }
    float ambient=.2f,diffuse=.8f;
    int alphaMode=0;float opacity=1,alphaCutoff=.5f;
    bool unlit=false;
    // Material labels affect editing, not the pixels submitted to the renderer.
    // Coverage, textures and shader features must match even when the shader
    // reads individual surface values. Keep full equality for uniform draws.
    auto sharedStateKey()const{return std::tie(jelly,diamond,declaredEffects,images,mappings,extraTextures,metallicChannel,roughnessChannel,doubleSided,texture,normalTexture,metallicTexture,roughnessTexture,aoTexture,emissiveTexture,normalScale,aoStrength,tiling,groundRepeatMeters,ambient,diffuse,clearcoat,clearcoatRoughness,clearcoatNormalScale,alphaMode,opacity,alphaCutoff,unlit,sheenColor,specularColor,diffuseTransmissionColor,sheenRoughness,specularFactor,anisotropy,anisotropyRotation,iridescence,iridescenceIor,iridescenceThicknessMin,iridescenceThicknessMax,transmission,diffuseTransmission,retroreflection,volumeScatter,scatterAnisotropy,multiscatterColor);}
    auto opticsKey()const{return std::tie(attenuationColor,ior,thickness,attenuationDistance,dispersion);}
    auto surfaceKey()const{return std::tie(emissiveColor,emissiveStrength,metallic);}
    auto surfaceSharedKey()const{return std::make_pair(sharedStateKey(),opticsKey());}
    auto diamondSharedKey()const{return std::make_pair(sharedStateKey(),surfaceKey());}
    auto renderKey()const{return std::make_tuple(surfaceSharedKey(),surfaceKey(),roughness);}
    bool renderEquivalent(const MaterialSettings& other)const{return renderKey()==other.renderKey();}
    // A glTF material can combine several independent PBR extensions.
    using Effect=SurfaceProgram::Effect;
    using enum SurfaceProgram::Effect;
    unsigned effects()const {
        if(declaredEffects&SurfaceProgram::fabricMask)return declaredEffects;
        unsigned mask=declaredEffects&SurfaceProgram::layerMask;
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
    static unsigned surfaceMask(const MaterialSettings& m,bool pbr,bool diamond){
        unsigned key=m.unlit?SurfaceProgram::Unlit:!pbr?0u:diamond?SurfaceProgram::Diamond:
            m.useBubble()?SurfaceProgram::Bubble:m.useJelly()?SurfaceProgram::Jelly:m.effects();
        if((key&SurfaceProgram::Glass)!=0)key&=~unsigned(SurfaceProgram::Refraction);
        return key;
    }
    void prepareSurface(const MaterialSettings& m,bool pbr,bool diamond=false){
        inputs_=m;
        surfaceKey_=surfaceMask(m,pbr,diamond);
        litPass_=pbr?(surfaceKey_?"Lit":"LitBasic"):"LitClassic";
        if(!pbr&&!m.unlit)packet_=surface::Classic{m.diffuse};
        else packet_=surface::packet(surfaceKey_,m);
        hasInputs_=true;
    }
    void clearUniform(const std::string& name){uniforms_.erase(name);}
    void clearTexture(const std::string& name) { textures_.erase(name); }
    // Valid only for an uninterrupted run of ordinary rigid draws in a single pass.
    struct BindingCache {
        struct Entry { std::uint64_t identity=0; GLuint sampler=0; };
        std::array<Entry,32> units{};
    };
    void use(const std::string& pass="Default",BindingCache* cache=nullptr) {
        const std::string& selected=punctualLighting_?(litPass_=="LitBasic"?basicPunctualPass_:litPass_=="LitClassic"?classicPunctualPass_:litPass_):litPass_;
        const bool color=pass=="Lit"&&hasInputs_&&shader_.supportsSurfaces();
        bool specialized=true;
        if(color&&surfaceKey_)specialized=shader_.useSurface(surfaceKey_);
        else shader_.usePass(pass=="Lit"&&shader_.passes().contains(Shader::normalizePassName(selected))?selected:pass);
        auto batch=shader_.uniformBatch();
        if(hasInputs_){
            UniformSink sink{*this};
            if(!specialized)inputs_.bindAuxiliary(sink);
            else if(color)std::visit([&](const auto& packet){packet.bind(sink);},packet_);
            else if(usesPbr())inputs_.bindAuxiliary(sink);
        }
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
    struct UniformSink {
        Material& material;
        template<class T> void set(const char* name,const T& v){material.apply(name,v);}
    };
    SurfaceInputs inputs_;
    surface::Packet packet_{surface::Base{}};
    unsigned surfaceKey_=0;
    bool hasInputs_=false;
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
