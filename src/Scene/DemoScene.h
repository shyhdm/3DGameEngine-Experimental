#pragma once
#include "Scene/Scene.h"
#include "Tools/Camera.h"
#include "Rendering/Mesh.h"
#include "Rendering/Material.h"
#include "Rendering/ShadowMap.h"
#include "Rendering/Graphics/Graphics.h"
#include "Rendering/Models/ModelLibrary.h"
#include "Physics/RigidBody.h"
#include <cmath>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

namespace engine {
class DemoScene final : public Scene {
public:
    explicit DemoScene(const std::filesystem::path& shaderPath)
        : shader_(shaderPath,{"Lit","Shadow"}), cube_(Mesh::cube()), plane_(ground()),
          texture_(shaderPath.parent_path().parent_path()/"textures"/"checker.png"), material_(shader_), cubeMaterial_(shader_) {
        camera_.position={9,7,12}; camera_.lookAt({0,2,0});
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
        RigidBodyDesc groundBody;
        groundBody.isStatic=true;
        groundBody.position={0,-0.5f,0}; groundBody.size={200,1,200};
        groundBody_=std::make_unique<RigidBody>(physics_,groundBody);
        // Match Opengl_Physx Scene 1's default object list and placement.
        bodies_.reserve(14);
        for(int row=0;row<3;++row) for(int column=0;column<3-row;++column)
            addBody(ModelType::Box,{(column-(2-row)*0.5f)*1.05f,0.5f+row*1.02f,0},glm::vec3{1});
        addBody(ModelType::Box,{3,5,0},glm::vec3{1});
        for(int i=0;i<static_cast<int>(ModelType::Count);++i)
            addBody(static_cast<ModelType>(i),{-6.0f+2.0f*i,3,-4},glm::vec3{1.3f});

    }
    void update(float deltaTime) override { physics_.Update(paused()?0.0f:deltaTime); }
    void render(float /*time*/,int width,int height) override {
        if (width<=0 || height<=0) return;
        struct PolygonModeGuard {
            GLint mode[2]{};
            PolygonModeGuard() { glGetIntegerv(GL_POLYGON_MODE,mode); }
            ~PolygonModeGuard() { glPolygonMode(GL_FRONT_AND_BACK,static_cast<GLenum>(mode[0])); }
        } polygonModeGuard;
        glPolygonMode(GL_FRONT_AND_BACK,GL_FILL);
        glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LESS); glDepthMask(GL_TRUE);
        const auto& cameraPosition=camera_.position;
        const auto direction=lightDirection();
        const glm::vec3 eye=direction*40.0f;
        const glm::vec3 up=std::abs(direction[1])>0.99f?glm::vec3{0,0,1}:glm::vec3{0,1,0};
        const auto lightSpace=glm::orthoRH_NO(-18.0f,18.0f,-18.0f,18.0f,1.0f,100.0f)*glm::lookAtRH(eye,glm::vec3{0},up);
        const DrawStyle cubeStyle{{1,1},0.4f,48.0f};
        const DrawStyle groundStyle{{150,150},0.03f,8.0f};
        cubeMaterial_.set("lightSpaceMatrix",lightSpace);
        cubeMaterial_.set("cameraPosition",cameraPosition);
        material_.set("lightSpaceMatrix",lightSpace);
        {
            auto target=shadow_.bind();
            drawBodies(glm::mat4{1},"Shadow",cubeStyle);
            graphics_.DrawMesh(plane_,material_,glm::mat4{1},glm::mat4{1},"Shadow",groundStyle);
        }
        glViewport(0,0,width,height);
        glClearColor(0.10f,0.16f,0.24f,1);
        glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
        const auto viewProjection=camera_.projection(static_cast<float>(width)/static_cast<float>(height))*camera_.view();
        material_.set("lightSpaceMatrix",lightSpace); material_.set("cameraPosition",cameraPosition);
        shadow_.bindTexture(1);
        glPolygonMode(GL_FRONT_AND_BACK,wireframe()?GL_LINE:GL_FILL);
        graphics_.DrawMesh(plane_,material_,glm::mat4{1},viewProjection,"Lit",groundStyle);
        drawBodies(viewProjection,"Lit",cubeStyle);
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
    ModelLibrary models_;
    PhysicsWorld physics_;
    std::unique_ptr<RigidBody> groundBody_;
    struct BodyVisual { RigidBody body; ModelType model; glm::vec3 color; };
    std::vector<BodyVisual> bodies_;
    void drawBodies(const glm::mat4& viewProjection,const std::string& pass,const DrawStyle& style) {
        for(const auto& item:bodies_) {
            cubeMaterial_.set("materialColor",item.color);
            const auto& mesh=item.model==ModelType::Box?cube_:models_.Get(item.model);
            auto objectStyle=style;
            const auto surface=bodySurface(item.model);
            objectStyle.specularStrength=surface.x; objectStyle.shininess=surface.y;
            graphics_.DrawMesh(mesh,cubeMaterial_,item.body.GetMatrix(),viewProjection,pass,objectStyle);
        }
    }
    void addBody(ModelType type,glm::vec3 position,glm::vec3 scale) {
        RigidBodyDesc desc;
        desc.position=position; desc.size=scale;
        glm::vec3 color;
        switch(type) {
        case ModelType::Box: desc.shape=BodyShape::Box; color={0.75f,0.18f,0.10f}; break;
        case ModelType::Plane: desc.shape=BodyShape::Plane; color={0.55f,0.60f,0.65f}; break;
        case ModelType::Sphere: desc.shape=BodyShape::Sphere; color={0.12f,0.35f,0.85f}; break;
        case ModelType::Cylinder: desc.shape=BodyShape::Cylinder; color={0.16f,0.60f,0.28f}; break;
        case ModelType::Cone: desc.shape=BodyShape::Cone; color={0.85f,0.55f,0.12f}; break;
        case ModelType::Capsule: desc.shape=BodyShape::Capsule; color={0.55f,0.22f,0.75f}; break;
        case ModelType::Torus: desc.shape=BodyShape::Torus; color={0.12f,0.65f,0.65f}; break;
        default: throw std::invalid_argument("Unknown default scene model.");
        }
        bodies_.push_back({RigidBody(physics_,desc),type,color});
    }
    static glm::vec2 bodySurface(ModelType type) {
        switch(type) {
        case ModelType::Box: return {0.25f,32};
        case ModelType::Plane: return {0.05f,8};
        case ModelType::Sphere: return {0.65f,96};
        case ModelType::Cylinder: return {0.20f,24};
        case ModelType::Cone: return {0.15f,16};
        case ModelType::Capsule: return {0.45f,64};
        case ModelType::Torus: return {0.50f,64};
        default: throw std::invalid_argument("Unknown default scene model.");
        }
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
