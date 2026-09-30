#pragma once
#include "Scene/Scene.h"
#include "Tools/Camera.h"
#include "Rendering/Mesh.h"
#include "Rendering/Material.h"
#include "Rendering/ShadowMap.h"
#include "Rendering/Graphics/Graphics.h"
#include <cmath>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

namespace engine {
class DemoScene final : public Scene {
public:
    explicit DemoScene(const std::filesystem::path& shaderPath)
        : shader_(shaderPath,{"Lit","Shadow"}), cube_(Mesh::cube()), plane_(ground()),
          texture_(shaderPath.parent_path().parent_path()/"textures"/"checker.png"), material_(shader_), cubeMaterial_(shader_) {
        camera_.position={4,3,5}; camera_.lookAt({0,1.8f,0});
        material_.setTexture("baseTexture",texture_,0);
        material_.set("hasBaseTexture",true);
        material_.set("materialColor",glm::vec3{1,1,1});
        material_.set("lightDirection",-lightDirection());
        material_.set("lightColor",glm::vec3{1,1,1});
        material_.set("ambientStrength",0.2f); material_.set("diffuseStrength",0.8f);
        material_.set("metallic",0.0f); material_.set("roughness",0.3f);
        material_.set("hasShadowMap",true); material_.set("shadowMap",1);
        material_.set("shadowBias",0.0002f); material_.set("shadowStrength",0.85f);
        material_.set("shadowFilterRadius",2);
        material_.set("texturePatternCells",glm::vec2{2,2});
        cubeMaterial_.set("hasBaseTexture",false);
        cubeMaterial_.set("materialColor",glm::vec3{1});
        cubeMaterial_.set("lightDirection",-lightDirection());
        cubeMaterial_.set("lightColor",glm::vec3{1});
        cubeMaterial_.set("ambientStrength",0.2f); cubeMaterial_.set("diffuseStrength",0.8f);
        cubeMaterial_.set("metallic",0.0f); cubeMaterial_.set("roughness",0.3f);
        cubeMaterial_.set("hasShadowMap",true); cubeMaterial_.set("shadowMap",1);
        cubeMaterial_.set("shadowBias",0.0002f); cubeMaterial_.set("shadowStrength",0.85f);
        cubeMaterial_.set("shadowFilterRadius",2);
        std::vector<glm::mat4> models;
        std::vector<glm::vec4> colors;
        models.reserve(5000); colors.reserve(5000);
        const auto axis=glm::normalize(glm::vec3{1,0.7f,0.3f});
        // 18^3 lattice, retain the complete exterior and omit 832 dispersed interior
        // cells: exactly 5000 instances with an equal-sized, intact cubic outline.
        for (int z=0;z<18;++z) for (int y=0;y<18;++y) for (int x=0;x<18;++x) {
            const bool interior=x>0 && x<17 && y>0 && y<17 && z>0 && z<17;
            if (interior) {
                const int cell=(z-1)*256+(y-1)*16+(x-1);
                if ((cell*3011)%4096<832) continue;
            }
            const auto index=static_cast<int>(models.size());
            const auto translation=glm::translate(glm::mat4{1},glm::vec3{(x-8.5f)*0.16f,0.5f+y*0.16f,(z-8.5f)*0.16f});
            models.push_back(glm::scale(glm::rotate(translation,index*0.017f,axis),glm::vec3{0.09f}));
            colors.emplace_back(hsv(static_cast<float>((index*3011)%5000)/5000.0f),1.0f);
        }
        graphics_.UploadInstances(instances_,models,colors);
    }
    void render(float time,int width,int height) override {
        if (width<=0 || height<=0) return;
        glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LESS); glDepthMask(GL_TRUE);
        const auto& cameraPosition=camera_.position;
        const auto direction=lightDirection();
        const glm::vec3 eye=direction*40.0f;
        const glm::vec3 up=std::abs(direction[1])>0.99f?glm::vec3{0,0,1}:glm::vec3{0,1,0};
        const auto lightSpace=glm::orthoRH_NO(-18.0f,18.0f,-18.0f,18.0f,1.0f,100.0f)*glm::lookAtRH(eye,glm::vec3{0},up);
        DrawStyle cubeStyle{{1,1},0.4f,48.0f};
        cubeStyle.instanceRotation=glm::rotate(glm::mat4{1},std::remainder(time*0.7f,6.283185307f),
                                              glm::normalize(glm::vec3{0.4f,1,0.2f}));
        cubeStyle.uniformScaleInstances=true;
        const DrawStyle groundStyle{{150,150},0.03f,8.0f};
        cubeMaterial_.set("lightSpaceMatrix",lightSpace);
        cubeMaterial_.set("cameraPosition",cameraPosition);
        material_.set("lightSpaceMatrix",lightSpace);
        {
            auto target=shadow_.bind();
            graphics_.DrawMeshInstanced(cube_,cubeMaterial_,instances_,glm::mat4{1},"Shadow",cubeStyle);
            graphics_.DrawMesh(plane_,material_,glm::mat4{1},glm::mat4{1},"Shadow",groundStyle);
        }
        glViewport(0,0,width,height);
        glClearColor(0.10f,0.16f,0.24f,1);
        glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
        const auto viewProjection=camera_.projection(static_cast<float>(width)/static_cast<float>(height))*camera_.view();
        material_.set("lightSpaceMatrix",lightSpace); material_.set("cameraPosition",cameraPosition);
        shadow_.bindTexture(1);
        graphics_.DrawMesh(plane_,material_,glm::mat4{1},viewProjection,"Lit",groundStyle);
        graphics_.DrawMeshInstanced(cube_,cubeMaterial_,instances_,viewProjection,"Lit",cubeStyle);
    }
    [[nodiscard]] SceneCamera* camera() noexcept override { return &camera_; }
    [[nodiscard]] Shader& shader() noexcept { return shader_; }
private:
    SceneCamera camera_;
    Shader shader_;
    Mesh cube_,plane_;
    Texture texture_;
    ShadowMap shadow_;
    Material material_,cubeMaterial_;
    Graphics graphics_;
    GpuDrawBatch instances_;
    static glm::vec3 hsv(float hue) {
        const auto p=glm::abs(glm::fract(glm::vec3{hue}+glm::vec3{0,2.0f/3,1.0f/3})*6.0f-3.0f);
        return glm::mix(glm::vec3{1},glm::clamp(p-1.0f,0.0f,1.0f),0.8f);
    }
    static glm::vec3 lightDirection() {
        constexpr float radians=3.14159265358979323846f/180.0f;
        constexpr float azimuth=21*radians,elevation=59*radians;
        return {std::sin(azimuth)*std::cos(elevation),std::sin(elevation),std::cos(azimuth)*std::cos(elevation)};
    }
    static Mesh ground() {
        const std::array<Vertex,4> vertices{{
            {{-100,0,100},{0,1,0},{0,0}}, {{100,0,100},{0,1,0},{1,0}},
            {{100,0,-100},{0,1,0},{1,1}}, {{-100,0,-100},{0,1,0},{0,1}} }};
        const std::array<std::uint32_t,6> indices{0,1,2,0,2,3};
        return Mesh(vertices,indices);
    }
};
} // namespace engine
