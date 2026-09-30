#pragma once
#include "Scene/Scene.h"
#include "Scene/Object.h"
#include "Scene/Prefab.h"
#include "Scripting/LuaScript.h"
#include "Tools/Camera.h"
#include "Rendering/Mesh.h"
#include "Rendering/Material.h"
#include "Rendering/ShadowMap.h"
#include "Rendering/Graphics/Graphics.h"
#include "Rendering/Models/ModelLibrary.h"
#include "Physics/RigidBody.h"
#include "Physics/PhysicsDebugRenderer.h"
#include "Physics/MousePicker.h"
#include "Rendering/Effects/OutlineEffect.h"
#include <cmath>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

namespace engine {
class DemoScene final : public Scene {
public:
    explicit DemoScene(const std::filesystem::path& shaderPath)
        : shader_(shaderPath,{"Lit","Shadow","Wireframe"}), cube_(Mesh::cube()), plane_(ground()),
          texture_(shaderPath.parent_path().parent_path()/"textures"/"checker.png"), material_(shader_), cubeMaterial_(shader_), outline_(shaderPath) {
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
        resetPhysics(true);
    }
    void configurePhysics(PhysicsSettings& settings) override {
        if(settings.useGpu!=physics_->UsesGpu()) {
            try { resetPhysics(settings.useGpu); settings.error.clear(); }
            catch(const std::exception& error) {
                settings.useGpu=physics_->UsesGpu();
                settings.error=std::string("切换失败，保留原场景：")+error.what();
            }
        }
        const auto valid=[](float value,float previous,float low,float high) {
            return std::isfinite(value)?std::clamp(value,low,high):previous;
        };
        settings.launchSpeed=valid(settings.launchSpeed,launchSettings_.launchSpeed,0.0f,100.0f);
        settings.launchSize=valid(settings.launchSize,launchSettings_.launchSize,0.1f,10.0f);
        settings.launchMass=valid(settings.launchMass,launchSettings_.launchMass,0.01f,10000.0f);
        launchSettings_=settings;
    }
    void onExit() noexcept override { script_.stop(); selectedId_=0; picker_.Clear(); leftWasDown_=middleWasDown_=true; firing_=false; }
    void handleInput(const Input& input,bool mouseBlocked) override {
        const auto revision=input.focusRevision();
        const bool middleDown=input.mouseDown(GLFW_MOUSE_BUTTON_MIDDLE);
        const bool leftDown=input.mouseDown(GLFW_MOUSE_BUTTON_LEFT);
        if(paused()!=wasPaused_) { picker_.ReleaseDrag(); wasPaused_=paused(); }
        if(revision!=launchFocusRevision_ || !input.focused()) {
            launchFocusRevision_=revision;
            picker_.ReleaseDrag(); leftWasDown_=middleWasDown_=true; firing_=false;
            return;
        }
        if(mouseBlocked) {
            picker_.ReleaseDrag(); leftWasDown_=middleWasDown_=true; firing_=false;
            return;
        }
        const double now=glfwGetTime();
        if(!launchSettings_.middleLaunch) { firing_=false; middleWasDown_=true; }
        else if(middleDown) {
            if(now>=nextShot_ && (!middleWasDown_ || firing_)) {
                const auto direction=camera_.forward();
                const float radius=launchRadius();
                auto projectile=makeBody(*physics_,static_cast<ModelType>(launchSettings_.projectile),
                    camera_.position+direction*(radius+0.25f),glm::vec3{launchSettings_.launchSize});
                projectile.body->SetMass(launchSettings_.launchMass);
                projectile.body->SetVelocity(direction*launchSettings_.launchSpeed);
                bodies_.push_back(std::move(projectile));
                firing_=true;
                nextShot_=now+std::clamp((radius*2.0f+0.25f)/std::max(launchSettings_.launchSpeed,1.0f),0.15f,0.2f);
            }
        } else firing_=false;
        if(launchSettings_.middleLaunch) middleWasDown_=middleDown;

        if(input.mouseDown(GLFW_MOUSE_BUTTON_RIGHT)) {
            picker_.ReleaseDrag(); leftWasDown_=true; return;
        }
        int width=0,height=0; glfwGetWindowSize(glfwGetCurrentContext(),&width,&height);
        const auto mouse=input.mousePosition();
        glm::vec3 direction{0};
        const bool valid=MousePicker::MakeRay(camera_,mouse.x,mouse.y,width,height,direction);
        if(!leftDown || !valid) picker_.ReleaseDrag();
        if(leftDown && !leftWasDown_ && valid) {
            picker_.Begin(*physics_,camera_.position,direction);
            selectedId_=0;
            for(const auto& item:bodies_) if(picker_.GetSelected()==item.body->GetActor()) { selectedId_=item.id(); break; }
            if(paused()) picker_.ReleaseDrag();
        }
        if(leftDown && valid) picker_.Move(camera_.position,direction);
        leftWasDown_=leftDown;
    }
    void update(float deltaTime) override {
        if(!paused()) script_.update(deltaTime);
        physics_->Update(paused()?0.0f:deltaTime);
        std::erase_if(bodies_,[this](const Object& item) {
            const auto p=item.body->GetPosition();
            const bool remove=!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z) || p.y<-30.0f || glm::dot(p,p)>100.0f*100.0f;
            if(remove) {
                picker_.Forget(item.body->GetActor());
                if(selectedId_==item.id()) selectedId_=0;
            }
            return remove;
        });
    }
    void render(float /*time*/,int width,int height) override {
        if (width<=0 || height<=0) return;
        struct RenderStateGuard {
            GLint mode[2]{},depthFunc=GL_LESS,cullMode=GL_BACK,frontFace=GL_CCW;
            GLboolean depth=glIsEnabled(GL_DEPTH_TEST),cull=glIsEnabled(GL_CULL_FACE),write=GL_TRUE;
            GLfloat width=1;
            RenderStateGuard() {
                glGetIntegerv(GL_POLYGON_MODE,mode); glGetIntegerv(GL_DEPTH_FUNC,&depthFunc);
                glGetIntegerv(GL_CULL_FACE_MODE,&cullMode); glGetIntegerv(GL_FRONT_FACE,&frontFace);
                glGetBooleanv(GL_DEPTH_WRITEMASK,&write); glGetFloatv(GL_LINE_WIDTH,&width);
            }
            ~RenderStateGuard() {
                glPolygonMode(GL_FRONT_AND_BACK,static_cast<GLenum>(mode[0]));
                if(depth) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
                if(cull) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
                glDepthFunc(depthFunc); glDepthMask(write); glCullFace(cullMode); glFrontFace(frontFace); glLineWidth(width);
            }
        } renderStateGuard;
        const auto& settings=renderSettings();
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
        if(!settings.wireframe) {
            auto target=shadow_.bind();
            drawBodies(glm::mat4{1},"Shadow",cubeStyle);
            graphics_.DrawMesh(plane_,material_,glm::mat4{1},glm::mat4{1},"Shadow",groundStyle);
        }
        glViewport(0,0,width,height);
        glClearColor(settings.background.x,settings.background.y,settings.background.z,1);
        glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
        const auto viewProjection=camera_.projection(static_cast<float>(width)/static_cast<float>(height))*camera_.view();
        material_.set("lightSpaceMatrix",lightSpace); material_.set("cameraPosition",cameraPosition);
        if(settings.depthTest) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
        glDepthMask(settings.depthWrite?GL_TRUE:GL_FALSE);
        if(settings.cullBackFaces) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
        glCullFace(GL_BACK); glFrontFace(GL_CCW);
        if(settings.wireframe) {
            GLfloat range[2]={1,1}; glGetFloatv(0x846E /* GL_ALIASED_LINE_WIDTH_RANGE */,range);
            glLineWidth(std::clamp(settings.lineWidth,range[0],range[1]));
            glPolygonMode(GL_FRONT_AND_BACK,GL_LINE);
            shader_.usePass("Wireframe");
            graphics_.DrawMesh(plane_,shader_,glm::mat4{1},viewProjection);
            for(const auto& item:bodies_) {
                const auto& mesh=item.model==ModelType::Box?cube_:models_.Get(item.model);
                graphics_.DrawMesh(mesh,shader_,item.body->GetMatrix(),viewProjection);
            }
            return;
        }
        shadow_.bindTexture(1);
        graphics_.DrawMesh(plane_,material_,glm::mat4{1},viewProjection,"Lit",groundStyle);
        drawBodies(viewProjection,"Lit",cubeStyle);
        if(wireframe()) physicsDebug_.Draw(*physics_,viewProjection);
        if(groundObject_ && selectedId_==groundObject_->id())
            outline_.Draw(plane_,camera_,width,height,glm::mat4{1});
        for(const auto& item:bodies_) if(selectedId_==item.id()) {
            const auto& mesh=item.model==ModelType::Box?cube_:models_.Get(item.model);
            outline_.Draw(mesh,camera_,width,height,item.body->GetMatrix());
            break;
        }
    }
    [[nodiscard]] std::size_t objectCount() const noexcept override { return bodies_.size()+3; }
    [[nodiscard]] Object* objectAt(std::size_t index) noexcept override {
        if(index==0) return &cameraObject_;
        if(index==1) return &lightObject_;
        if(index==2) return groundObject_.get();
        return index-3<bodies_.size()?&bodies_[index-3]:nullptr;
    }
    [[nodiscard]] Object* selectedObject() noexcept override {
        for(std::size_t i=0;i<objectCount();++i) {
            auto* object=objectAt(i);
            if(object && object->id()==selectedId_) return object;
        }
        return nullptr;
    }
    void selectObject(Object* object) noexcept override {
        picker_.Clear(); selectedId_=0;
        for(std::size_t i=0;i<objectCount();++i) if(object && objectAt(i)==object) {
            selectedId_=object->id(); break;
        }
    }
    Object* spawnPrefab(std::string_view name,glm::vec3 position,float size) override {
        const auto* prefab=Prefab::find(name);
        if(!prefab) return nullptr;
        bodies_.push_back(prefab->instantiate(*physics_,position,glm::vec3{size}));
        return &bodies_.back();
    }
    bool destroyObject(Object::Id id) override {
        const auto it=std::find_if(bodies_.begin(),bodies_.end(),[id](const Object& object){ return object.id()==id; });
        if(it==bodies_.end()) return false;
        picker_.Forget(it->body->GetActor());
        if(selectedId_==id) selectedId_=0;
        bodies_.erase(it); return true;
    }
    bool loadScript(const std::filesystem::path& path) override { return script_.load(path); }
    void stopScript() noexcept override { script_.stop(); }
    const std::string& scriptError() const noexcept override { return script_.error(); }
    [[nodiscard]] SceneCamera* camera() noexcept override { return &camera_; }
    [[nodiscard]] Shader& shader() noexcept { return shader_; }
private:
    SceneCamera camera_;
    Object cameraObject_{"Camera",camera_};
    Object lightObject_{"Light",-lightDirection()};
    Object::Id selectedId_=0;
    Shader shader_;
    Mesh cube_,plane_;
    Texture texture_;
    ShadowMap shadow_;
    Material material_,cubeMaterial_;
    Graphics graphics_;
    OutlineEffect outline_;
    ModelLibrary models_;
    std::unique_ptr<PhysicsWorld> physics_;
    PhysicsSettings launchSettings_;
    bool firing_=false,middleWasDown_=false;
    double nextShot_=0;
    unsigned launchFocusRevision_=0;
    PhysicsDebugRenderer physicsDebug_;
    std::unique_ptr<Object> groundObject_;
    std::vector<Object> bodies_;
    MousePicker picker_; // Destroy the joint before its actors/world.
    bool leftWasDown_=false,wasPaused_=false;
    LuaScript script_{*this};
    void drawBodies(const glm::mat4& viewProjection,const std::string& pass,const DrawStyle& style) {
        for(const auto& item:bodies_) {
            cubeMaterial_.set("materialColor",item.color);
            const auto& mesh=item.model==ModelType::Box?cube_:models_.Get(item.model);
            auto objectStyle=style;
            const auto surface=bodySurface(item.model);
            objectStyle.specularStrength=surface.x; objectStyle.shininess=surface.y;
            graphics_.DrawMesh(mesh,cubeMaterial_,item.body->GetMatrix(),viewProjection,pass,objectStyle);
        }
    }
    static Object makeBody(PhysicsWorld& world,ModelType type,glm::vec3 position,glm::vec3 scale) {
        for(const auto& prefab:Prefab::all()) if(prefab.model==type) return prefab.instantiate(world,position,scale);
        throw std::invalid_argument("Unknown prefab model.");
    }

    float launchRadius() const {
        const auto model=ModelBuilder::Create(static_cast<ModelType>(launchSettings_.projectile));
        float radiusSquared=0;
        for(const auto& vertex:model.vertices) radiusSquared=std::max(radiusSquared,glm::dot(vertex.position,vertex.position));
        return std::sqrt(radiusSquared)*launchSettings_.launchSize;
    }
    void resetPhysics(bool useGpu) {
        // Build a complete replacement first; initialization failure leaves the active scene intact.
        auto world=std::make_unique<PhysicsWorld>(useGpu);
        RigidBodyDesc ground;
        ground.isStatic=true; ground.position={0,-0.5f,0}; ground.size={200,1,200};
        auto groundObject=std::make_unique<Object>(*world,ground,ModelType::Plane,glm::vec3{1},"Ground");
        std::vector<Object> bodies;
        bodies.reserve(14);
        for(int row=0;row<3;++row) for(int column=0;column<3-row;++column)
            bodies.push_back(makeBody(*world,ModelType::Box,{(column-(2-row)*0.5f)*1.05f,0.5f+row*1.02f,0},glm::vec3{1}));
        bodies.push_back(makeBody(*world,ModelType::Box,{3,5,0},glm::vec3{1}));
        for(int i=0;i<static_cast<int>(ModelType::Count);++i)
            bodies.push_back(makeBody(*world,static_cast<ModelType>(i),{-6.0f+2.0f*i,3,-4},glm::vec3{1.3f}));
        picker_.Clear(); selectedId_=0; leftWasDown_=true;
        script_.stop();
        bodies_.swap(bodies); groundObject_.swap(groundObject); physics_.swap(world);
        firing_=false; middleWasDown_=true;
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
