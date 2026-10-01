#pragma once
#include "Scene/Scene.h"
#include "Scene/Object.h"
#include "Scene/Prefab.h"
#include "Scripting/LuaScript.h"
#include "Tools/Camera.h"
#include "Tools/TranslationGizmo.h"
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
    explicit DemoScene(const std::filesystem::path& shaderPath,const std::filesystem::path& scriptPath)
        : shader_(shaderPath,{"Lit","Shadow","Wireframe"}), cube_(Mesh::cube()), plane_(ground()),
          material_(shader_), cubeMaterial_(shader_), outline_(shaderPath), scriptPath_(scriptPath) {
        camera_.position={9,7,12}; camera_.lookAt({0,2,0});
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
        auto prefabPath=scriptPath.parent_path()/"Prefabs.lua";
        if(!std::filesystem::exists(prefabPath)) prefabPath=shaderPath.parent_path().parent_path()/"Scripts"/"Prefabs.lua";
        Prefab::load(prefabPath,prefabPath.parent_path().parent_path());
        resetPhysics(true);
    }
    void configurePhysics(PhysicsSettings& settings) override {
        if(settings.useGpu!=physics_->UsesGpu()) {
            try { resetPhysics(settings.useGpu); loadScript({}); settings.error.clear(); }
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
    void onEnter() override { loadScript({}); }
    void onExit() noexcept override { cancelPrefabPreview(); finishMove(); script_.stop(); selectedId_=0; picker_.Clear(); leftWasDown_=middleWasDown_=true; firing_=false; }
    void handleInput(const Input& input,bool mouseBlocked) override {
        const auto& options=mouseOptions();
        picker_.Configure(options.dragStrength,options.dragDamping,options.dragForceLimit);
        gizmo_.clearHover();
        if(mouseTool()!=MouseTool::Move || !toolsVisible()) finishMove();
        const auto revision=input.focusRevision();
        const bool middleDown=input.mouseDown(GLFW_MOUSE_BUTTON_MIDDLE);
        const bool leftDown=input.mouseDown(GLFW_MOUSE_BUTTON_LEFT);
        if(paused()!=wasPaused_) { picker_.ReleaseDrag(); wasPaused_=paused(); }
        if(revision!=launchFocusRevision_ || !input.focused()) {
            launchFocusRevision_=revision;
            finishMove(); picker_.ReleaseDrag(); leftWasDown_=middleWasDown_=true; firing_=false;
            return;
        }
        if(mouseBlocked) {
            finishMove();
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
            finishMove(); picker_.ReleaseDrag(); leftWasDown_=true; return;
        }
        int width=0,height=0; glfwGetWindowSize(glfwGetCurrentContext(),&width,&height);
        const auto mouse=input.mousePosition();
        glm::vec3 direction{0};
        const bool valid=MousePicker::MakeRay(camera_,mouse.x,mouse.y,width,height,direction);
        if(mouseTool()==MouseTool::Move && toolsVisible()) {
            picker_.ReleaseDrag();
            handleMoveTool(input,valid,direction,width,height);
            leftWasDown_=leftDown;
            return;
        }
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
        if(prefabPreview_) {
            const auto name=prefabPreview_->name;
            previewPrefab(name,previewMouse_.x,previewMouse_.y,previewSize_.x,previewSize_.y);
        }
        std::erase_if(bodies_,[this](const Object& item) {
            const auto p=item.body->GetPosition();
            const bool remove=!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z);
            if(remove) {
                if(movingId_==item.id()) finishMove();
                picker_.Forget(item.body->GetActor());
                if(selectedId_==item.id()) selectedId_=0;
            }
            return remove;
        });
    }
    void render(float /*time*/,int width,int height) override {
        if (width<=0 || height<=0) return;
        drawMoveGizmo();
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
        const auto direction=-lightObject_.lightDirection();
        material_.set("lightDirection",lightObject_.lightDirection());
        cubeMaterial_.set("lightDirection",lightObject_.lightDirection());
        material_.set("lightColor",lightObject_.color);
        cubeMaterial_.set("lightColor",lightObject_.color);
        const glm::vec3 eye=direction*40.0f;
        const glm::vec3 up=std::abs(direction[1])>0.99f?glm::vec3{0,0,1}:glm::vec3{0,1,0};
        const auto lightSpace=glm::orthoRH_NO(-18.0f,18.0f,-18.0f,18.0f,1.0f,100.0f)*glm::lookAtRH(eye,glm::vec3{0},up);
        const DrawStyle cubeStyle{{1,1},0.4f,48.0f};
        cubeMaterial_.set("lightSpaceMatrix",lightSpace);
        cubeMaterial_.set("cameraPosition",cameraPosition);
        material_.set("lightSpaceMatrix",lightSpace);
        if(!settings.wireframe) {
            auto target=shadow_.bind();
            drawBodies(glm::mat4{1},"Shadow",cubeStyle);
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
            for(const auto& item:bodies_) {
                const auto& mesh=objectMesh(item);
                graphics_.DrawMesh(mesh,shader_,objectMatrix(item),viewProjection);
            }
            return;
        }
        shadow_.bindTexture(1);
        drawBodies(viewProjection,"Lit",cubeStyle);
        if(wireframe()) physicsDebug_.Draw(*physics_,viewProjection);
        for(const auto& item:bodies_) if(selectedId_==item.id()) {
            const auto& mesh=objectMesh(item);
            outline_.Draw(mesh,camera_,width,height,objectMatrix(item));
            break;
        }
    }
    [[nodiscard]] std::size_t objectCount() const noexcept override { return bodies_.size()+2; }
    [[nodiscard]] Object* objectAt(std::size_t index) noexcept override {
        if(index==0) return &cameraObject_;
        if(index==1) return &lightObject_;
        return index-2<bodies_.size()?&bodies_[index-2]:nullptr;
    }
    [[nodiscard]] Object* selectedObject() noexcept override {
        for(std::size_t i=0;i<objectCount();++i) {
            auto* object=objectAt(i);
            if(object && object->id()==selectedId_) return object;
        }
        return nullptr;
    }
    void selectObject(Object* object) noexcept override {
        finishMove();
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
    void cancelPrefabPreview() noexcept override { prefabPreview_.reset(); }
    bool previewPrefab(std::string_view name,float x,float y,int width,int height) override {
        const auto* prefab=Prefab::find(name);
        glm::vec3 ray;
        if(!prefab || !MousePicker::MakeRay(camera_,x,y,width,height,ray)) { cancelPrefabPreview(); return false; }
        const auto origin=camera_.position;
        float distance=camera_.farPlane;
        glm::vec3 normal{0};
        bool found=false;
        for(const auto& object:bodies_)
            found=objectMesh(object).raycast(objectMatrix(object),origin,ray,distance,normal)||found;
        if(!found) {
            // Continue placing over empty space instead of rejecting the drop.
            const float groundDistance=std::abs(ray.y)>1e-6f?-origin.y/ray.y:-1;
            distance=(groundDistance>0 && groundDistance<camera_.farPlane)?groundDistance:std::min(10.0f,camera_.farPlane*.5f);
            normal={0,1,0};
        }
        if(!prefabPreview_ || prefabPreview_->name!=name) {
            cancelPrefabPreview();
            prefabPreview_=std::make_unique<Object>(prefab->instantiate(*physics_,glm::vec3{0},glm::vec3{1}));
            // Keep the preview out of simulation and ray queries, so it cannot hit itself.
            prefabPreview_->body->SetSceneEnabled(false);
        }
        previewMouse_={x,y}; previewSize_={width,height};
        const glm::vec3 position=origin+ray*distance;
        auto& body=*prefabPreview_->body;
        body.SetEditorPosition(position);
        // Use the preview's visible mesh support point, not its collision bounds.
        const auto matrix=objectMatrix(*prefabPreview_);
        float lowest=std::numeric_limits<float>::max();
        for(const auto& vertex:objectMesh(*prefabPreview_).vertices())
            lowest=std::min(lowest,glm::dot(glm::vec3(matrix*glm::vec4(vertex.position,1))-position,normal));
        body.SetEditorPosition(position+normal*(.005f-lowest));
        return true;
    }
    bool dropPrefab(std::string_view name,float x,float y,int width,int height) override {
        if(!previewPrefab(name,x,y,width,height)) return false;
        // Resolve only the detached preview before enabling physical contacts.
        auto& body=*prefabPreview_->body;
        const auto initial=body.GetPosition();
        bool clear=false,needsLift=false;
        for(int attempt=0;attempt<24 && !needsLift;++attempt) {
            clear=true;
            for(const auto& existing:bodies_) {
                glm::vec3 correction{0};
                if(!body.PlacementSeparation(*existing.body,correction)) continue;
                clear=false;
                const auto next=body.GetPosition()+correction;
                if(!std::isfinite(next.x) || !std::isfinite(next.y) || !std::isfinite(next.z) || glm::length(next-initial)>1.0f) { needsLift=true; break; }
                body.SetEditorPosition(next);
            }
            if(clear) break;
        }
        if(!clear) {
            // A crowded corner may not converge. Lift above the overlapping column
            // rather than rejecting placement or moving any existing object.
            body.SetEditorPosition(initial);
            const auto bounds=body.GetActor()->getWorldBounds(1.0f);
            float lift=0;
            for(const auto& existing:bodies_) {
                const auto other=existing.body->GetActor()->getWorldBounds(1.0f);
                if(bounds.maximum.x<other.minimum.x || bounds.minimum.x>other.maximum.x ||
                   bounds.maximum.z<other.minimum.z || bounds.minimum.z>other.maximum.z) continue;
                lift=std::max(lift,other.maximum.y-bounds.minimum.y+.01f);
            }
            body.SetEditorPosition(initial+glm::vec3{0,lift,0});
        }
        body.SetSceneEnabled(true);
        bodies_.push_back(std::move(*prefabPreview_));
        prefabPreview_.reset();
        auto* object=&bodies_.back();
        selectObject(object);
        return true;
    }
    bool destroyObject(Object::Id id) override {
        const auto it=std::find_if(bodies_.begin(),bodies_.end(),[id](const Object& object){ return object.id()==id; });
        if(it==bodies_.end()) return false;
        if(movingId_==id) finishMove();
        picker_.Forget(it->body->GetActor());
        if(selectedId_==id) selectedId_=0;
        bodies_.erase(it); return true;
    }
    bool loadScript(const std::filesystem::path& path) override {
        if(!path.empty()) scriptPath_=path;
        // Reload replaces scene contents instead of duplicating script-created objects.
        clearObjects();
        return script_.load(scriptPath_);
    }
    void stopScript() noexcept override { script_.stop(); }
    const std::string& scriptError() const noexcept override { return script_.error(); }
    bool manipulatingObject() const noexcept override { return gizmo_.active(); }
    [[nodiscard]] SceneCamera* camera() noexcept override { return &camera_; }
    [[nodiscard]] Shader& shader() noexcept { return shader_; }
private:
    std::unique_ptr<Object> prefabPreview_;
    glm::vec2 previewMouse_{0};
    glm::ivec2 previewSize_{0};
    SceneCamera camera_;
    Object cameraObject_{"Camera",camera_};
    Object lightObject_{"Light",-lightDirection()};
    Object::Id selectedId_=0;
    Shader shader_;
    Mesh cube_,plane_;
    MaterialTextures materialTextures_;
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
    std::vector<Object> bodies_;
    TranslationGizmo gizmo_;
    Object::Id movingId_=0;
    MousePicker picker_; // Destroy the joint before its actors/world.
    bool leftWasDown_=false,wasPaused_=false;
    std::filesystem::path scriptPath_;
    LuaScript script_{*this};
    void finishMove(bool cancel=false) noexcept {
        if(!movingId_) { gizmo_.reset(); return; }
        if(auto* object=findObject(movingId_); object && object->body) {
            if(cancel) object->body->SetEditorPosition(gizmo_.original());
            object->body->EndEditorMove();
        }
        movingId_=0; gizmo_.reset();
    }
    glm::mat3 moveBasis(const Object& object) const {
        if(gizmo_.active()) return gizmo_.basis();
        if(!mouseOptions().localSpace) return glm::mat3{1};
        const auto q=object.body->GetActor()->getGlobalPose().q;
        return glm::mat3_cast(glm::quat{q.w,q.x,q.y,q.z});
    }
    void handleMoveTool(const Input& input,bool valid,glm::vec3 ray,int width,int height) {
        const bool down=input.mouseDown(GLFW_MOUSE_BUTTON_LEFT);
        if(input.keyPressed(GLFW_KEY_ESCAPE)) { finishMove(true); return; }
        if(gizmo_.active()) {
            if(!down || !valid) { finishMove(); return; }
            auto* object=findObject(movingId_);
            if(!object || !object->body) { finishMove(); return; }
            glm::vec3 position;
            if(gizmo_.move(camera_.position,ray,position)) object->body->SetEditorPosition(position);
            return;
        }
        auto* object=selectedObject();
        const auto mouse=input.mousePosition();
        const float dpi=ImGui::GetStyle().FontScaleDpi;
        auto handle=TranslationGizmo::None;
        if(object && object->body && valid) {
            const auto shape=TranslationGizmo::layout(camera_,object->body->GetPosition(),{width,height},dpi,moveBasis(*object));
            handle=gizmo_.hover(shape,{static_cast<float>(mouse.x),static_cast<float>(mouse.y)},dpi);
        }
        if(!down || leftWasDown_ || !valid) return;
        if(object && object->body && handle!=TranslationGizmo::None &&
           gizmo_.begin(handle,object->body->GetPosition(),camera_.position,ray,moveBasis(*object))) {
            movingId_=object->id(); object->body->BeginEditorMove(); return;
        }
        // Move mode selects both static and dynamic objects, without creating a physics joint.
        physx::PxRaycastBuffer hit;
        const auto origin=camera_.position;
        selectedId_=0;
        if(physics_->GetScene().raycast({origin.x,origin.y,origin.z},{ray.x,ray.y,ray.z},camera_.farPlane,hit) && hit.hasBlock)
            for(const auto& item:bodies_) if(item.body->GetActor()==hit.block.actor) { selectedId_=item.id(); break; }
    }
    void drawMoveGizmo() {
        if(mouseTool()!=MouseTool::Move || !toolsVisible()) return;
        auto* object=selectedObject();
        if(!object || !object->body) return;
        int width=0,height=0; glfwGetWindowSize(glfwGetCurrentContext(),&width,&height);
        const float dpi=ImGui::GetStyle().FontScaleDpi;
        const auto shape=TranslationGizmo::layout(camera_,object->body->GetPosition(),{width,height},dpi,moveBasis(*object));
        gizmo_.draw(shape,ImGui::GetMainViewport()->Pos,dpi);
    }
    const Mesh& objectMesh(const Object& object) {
        if(object.groundSlab) return plane_;
        if(object.importedModel) return models_.Get(object.importedModel);
        return object.model==ModelType::Box?cube_:models_.Get(object.model);
    }
    static glm::mat4 objectMatrix(const Object& object) {
        auto matrix=object.body->GetMatrix();
        if(object.groundSlab) {
            // The reusable plane is 200 units wide; the collider is a one-unit-thick box.
            matrix=glm::translate(matrix,glm::vec3{0,0.5f,0});
            matrix=glm::scale(matrix,glm::vec3{0.005f,1,0.005f});
        }
        return matrix;
    }
    void drawBodies(const glm::mat4& viewProjection,const std::string& pass,const DrawStyle& style) {
        const auto drawObject=[&](const Object& item) {
            auto objectStyle=style;
            objectStyle.textureTiling=item.material.tiling;
            objectStyle.specularStrength=item.surface.x;objectStyle.shininess=item.surface.y;
            auto& material=item.material.texture.empty()?cubeMaterial_:material_;
            if(!item.material.texture.empty()) material.setTexture("baseTexture",materialTextures_.get(item.material.texture),0);
            material.set("materialColor",item.color);
            material.set("metallic",item.material.metallic);material.set("roughness",item.material.roughness);
            material.set("ambientStrength",item.material.ambient);material.set("diffuseStrength",item.material.diffuse);
            graphics_.DrawMesh(objectMesh(item),material,objectMatrix(item),viewProjection,pass,objectStyle);
        };
        for(const auto& item:bodies_) drawObject(item);
        if(prefabPreview_) drawObject(*prefabPreview_);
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
    void clearObjects() {
        cancelPrefabPreview();
        finishMove();
        script_.stop();
        picker_.Clear(); selectedId_=0; leftWasDown_=true;
        bodies_.clear();
        firing_=false; middleWasDown_=true;
    }
    void resetPhysics(bool useGpu) {
        // Only initialize the physics world. Lua owns scene population.
        auto world=std::make_unique<PhysicsWorld>(useGpu);
        clearObjects();
        physics_=std::move(world);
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
