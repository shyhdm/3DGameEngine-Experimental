#pragma once
#include "Rendering/Shader.h"
#include "Rendering/Texture.h"
#include <glm/glm.hpp>
#include <map>
#include <variant>

namespace engine {
enum class MaterialKind { Solid, Checkerboard };
// 每个模板和实例各自持有参数，切换材质不修改模型或碰撞。
struct MaterialSettings {
    MaterialKind kind=MaterialKind::Solid;
    glm::vec2 tiling{1};
    float metallic=0,roughness=.3f,ambient=.2f,diffuse=.8f;
};
// Non-owning shader/texture references must outlive the material.
class Material final {
public:
    using Uniform = std::variant<bool,int,float,glm::vec2,glm::vec3,glm::vec4,glm::mat4>;
    explicit Material(Shader& shader) : shader_(shader) {}
    [[nodiscard]] Shader& shader() const noexcept { return shader_; }
    void set(const std::string& name, Uniform value) { uniforms_.insert_or_assign(name,std::move(value)); }
    void setTexture(const std::string& name,const Texture& texture,unsigned int unit) {
        textures_.insert_or_assign(name,TextureBinding{&texture,unit});
    }
    void use(const std::string& pass="Default") {
        shader_.usePass(pass);
        for (const auto& [name,value] : uniforms_) std::visit([&](const auto& v) { apply(name,v); },value);
        for (const auto& [name,binding] : textures_) {
            binding.texture->bind(binding.unit); shader_.setInt(name,static_cast<int>(binding.unit));
        }
    }
private:
    struct TextureBinding { const Texture* texture; unsigned int unit; };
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
