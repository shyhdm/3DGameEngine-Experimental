#pragma once
#include "Physics/Player/PlayerController.h"
#include "Physics/RigidBody/RigidBody.h"
#include "Physics/SoftBody/SoftBody.h"
#include "Physics/SoftBody/SurfaceBody.h"
#include "Scene/PrefabAssembly.h"
#include "Scene/Components.h"
#include "Scene/SpecialObjectType.h"
#include "Tools/Camera.h"
#include "Rendering/Lights/DirectionalLight.h"
#include "Rendering/Lights/PunctualLight.h"
#include <cstdint>
#include <chrono>
#include <string>

namespace engine {
// Scene-owned identity and components. IDs survive vector moves and are never reused.
class Object final {
    friend class EditorState;
    friend class Scene;
    friend struct Prefab;
    friend class ObjectDuplicator;
public:
    using Id=std::uint64_t;
    explicit Object(std::string label="Object"):name(std::move(label)),persistentId("instance:"+std::to_string(std::chrono::system_clock::now().time_since_epoch().count())+":"+std::to_string(id_)) {}
    Object(PhysicsWorld& world,const RigidBodyDesc& desc,ModelType type,glm::vec3 tint,std::string label={})
        :Object(label.empty()?"Object":std::move(label)) {
        meshRenderer=std::make_unique<MeshRenderer>();
        meshRenderer->model=type;meshRenderer->color=tint;
        body=std::make_unique<RigidBody>(world,desc);
    }
    // 通过统一入口读取当前姿态；物理和相机继续负责各自的运行时姿态，
    // 避免维护第二份可能过时的位置数据。
    static Transform fromMatrix(const glm::mat4& matrix) {
        Transform result;result.position=glm::vec3(matrix[3]);glm::mat3 basis(matrix);
        for(int i=0;i<3;++i){result.scale[i]=glm::length(basis[i]);if(result.scale[i]<1e-8f)throw std::runtime_error("Invalid child transform.");basis[i]/=result.scale[i];}
        if(glm::determinant(basis)<0){basis[0]=-basis[0];result.scale.x=-result.scale.x;}
        result.rotationDegrees=glm::degrees(glm::eulerAngles(glm::normalize(glm::quat_cast(basis))));return result;
    }
    [[nodiscard]] Id parentId() const noexcept {return parentId_;}
    // A component owner can have children (e.g. a mesh with lights) without
    // becoming a transform-only group. Both group representations share editor rules.
    enum class GroupKind { None, Hierarchy, Assembly };
    [[nodiscard]] bool hasChildren()const noexcept{return childCount_!=0||bool(assembly);}
    [[nodiscard]] GroupKind groupKind()const noexcept{
        if(assembly)return GroupKind::Assembly;
        if(!childCount_||meshRenderer||body||softBody||player||camera||light||pointLight||
           spotLight||batchGenerator||specialBox||hasTypeDefinition())return GroupKind::None;
        return GroupKind::Hierarchy;
    }
    [[nodiscard]] bool isGroup()const noexcept{return groupKind()!=GroupKind::None;}
    physx::PxRigidDynamic* physicsDragActor(std::size_t node=std::size_t(-1))const noexcept {
        if(player)return player->freeRigid()?player->actor():nullptr;
        const RigidBody* target=body.get();
        if(assembly&&node<assembly->parts().size()){const auto& part=assembly->parts()[node];target=part.soft?nullptr:part.body.get();}
        return target?const_cast<physx::PxRigidActor*>(target->simulationActor())->is<physx::PxRigidDynamic>():nullptr;
    }
    bool allowsMultiSelection()const noexcept{
        return isGroup()||(meshRenderer&&!meshRenderer->groundSlab&&!camera&&!light&&!pointLight&&!spotLight);
    }
    bool multiSelectionLocked()const noexcept{return parentId_||!allowsMultiSelection();}
    bool multiSelectionDisabled()const noexcept{return !allowsMultiSelection()||disableMultiSelection_;}
    void setMultiSelectionDisabled(bool value)noexcept{if(!multiSelectionLocked())disableMultiSelection_=value;}
    [[nodiscard]] Transform transform() const {
        if(parent_&&!softBody&&!body&&!player)return fromMatrix(matrix());
        auto value=transform_;
        if(player){value.position=player->position();value.rotationDegrees=player->rotationDegrees();}
        else if(body) {
            const auto p=body->GetProperties();
            value.position=p.position;value.rotationDegrees=p.rotationDegrees;value.scale=p.scale;
        } else if(softBody) {
            value.position=softBody->GetPosition();value.rotationDegrees=softBody->GetRotation();value.scale=softBody->GetScaleXYZ();
        } else if(surfaceBody&&surfaceBody->matches(transform_.matrix(),surfaceBody->sheet())) {
            value.position=surfaceBody->center();
        } else if(camera) {
            value.position=camera->position;value.rotationDegrees={camera->pitch,-camera->yaw-90.f,0};
        } else if(light) value.rotationDegrees={-light->elevation,light->azimuth,0};
        return value;
    }
    void setTransform(const Transform& value) {
        const auto finite=[](glm::vec3 v){return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);};
        if(!finite(value.position)||!finite(value.rotationDegrees)||!finite(value.scale))
            throw std::invalid_argument("Invalid object transform.");
        if(parent_&&!softBody&&!body&&!player) {
            transform_=fromMatrix(glm::inverse(parent_->matrix())*value.matrix());
            return;
        }
        if(player){
            if(value.scale!=transform_.scale)player->configure(player->settings(),value.position,value.scale);else player->setPosition(value.position);
            player->setRotation(value.rotationDegrees);if(!player->freeRigid())player->yaw=-value.rotationDegrees.y-90.f;
        }
        if(body) {
            if(value.scale!=body->GetProperties().scale) {
                if(assembly)assembly->setScale(value.scale);else body->SetScale(value.scale);
            }
            body->SetPose(value.position,value.rotationDegrees);
            if(assembly)assembly->sync();
        }
        if(softBody)softBody->SetTransform(value.position,value.rotationDegrees,value.scale);
        if(camera) {
            camera->position=value.position;camera->pitch=value.rotationDegrees.x;camera->yaw=-value.rotationDegrees.y-90.f;
        }
        if(light) {light->elevation=-value.rotationDegrees.x;light->azimuth=value.rotationDegrees.y;}
        transform_=value;
        if(meshRenderer)meshRenderer->updateRoad(value.scale);
    }
    void setTerrain(std::shared_ptr<const TerrainData> data,bool enabled,std::span<const physx::PxHeightFieldSample> prepared={},std::shared_ptr<const HeightFieldCollision::Prepared> cooked={}) {
        if(!meshRenderer||!meshRenderer->groundSlab||!body)throw std::logic_error("Terrain requires a ground object.");
        if(enabled&&!data)throw std::invalid_argument("Missing terrain data.");
        body->SetTerrainGeometry(enabled?data:nullptr,glm::vec3(0),prepared,std::move(cooked));
        if(enabled&&!meshRenderer->terrainEnabled)meshRenderer->terrainLodEnabled=true;
        meshRenderer->terrain=std::move(data);meshRenderer->terrainEnabled=enabled;
        meshRenderer->terrainGpu.reset();meshRenderer->terrainGpuSource.reset();
    }
    glm::vec2 terrainSize()const {
        if(!meshRenderer||!meshRenderer->terrainEnabled||!body)throw std::logic_error("Terrain is not enabled.");
        if(meshRenderer->terrainOwner==id())return meshRenderer->terrainDimensions;
        const auto size=body->GetProperties().scale;return {size.x,size.z};
    }
    void resizeTerrain(glm::vec2 dimensions,const TerrainData* source=nullptr,glm::vec2 sourceSize=glm::vec2(0)) {
        const auto before=terrainSize();if(before==dimensions)return;
        auto data=std::make_shared<TerrainData>((source?*source:*meshRenderer->terrain).resized(source?sourceSize:before,dimensions));
        const auto scale=body->GetProperties().scale;body->SetTerrainGeometry(data,{dimensions.x,scale.y,dimensions.y});
        meshRenderer->terrain=std::move(data);meshRenderer->terrainGpu.reset();meshRenderer->terrainLodGpu.reset();meshRenderer->terrainGpuSource.reset();
    }
    void syncTerrainCollision() {
        if(meshRenderer&&meshRenderer->terrainEnabled&&meshRenderer->terrain&&body)
            body->SetTerrainGeometry(meshRenderer->terrain);
    }
    [[nodiscard]] glm::mat4 matrix() const {
        if(player)return glm::translate(glm::mat4(1),player->visualPosition())*glm::mat4_cast(player->visualOrientation())*glm::scale(glm::mat4(1),transform_.scale);
        if(parent_&&!softBody&&!body&&!player){
            auto world=parent_->matrix()*transform_.matrix();
            if(surfaceBody&&surfaceBody->matches(world,surfaceBody->sheet()))world[3]=glm::vec4(surfaceBody->center(),1);
            return world;
        }
        return body?body->GetMatrix():transform().matrix();
    }
    [[nodiscard]] glm::mat4 terrainMatrix()const{return body?glm::translate(matrix(),body->GetCollisionOffset()):matrix();}
    ~Object(){if(softSource)softSource->SetRigidReplacement(nullptr);if(softBody)softBody->SetSceneEnabled(false);}
    Object(const Object&)=delete;
    Object& operator=(const Object&)=delete;
    Object(Object&&)=default;
    Object& operator=(Object&&)=default;
    [[nodiscard]] Id id() const noexcept { return id_; }
    static const char* ModelName(ModelType type) {
        switch(type) {
        case ModelType::Box: return "Cube";
        case ModelType::Plane: return "Plane";
        case ModelType::Sphere: return "Sphere";
        case ModelType::Cylinder: return "Cylinder";
        case ModelType::Cone: return "Cone";
        case ModelType::Capsule: return "Capsule";
        case ModelType::Torus: return "Torus";
        case ModelType::TriangularPrism: return "TriangularPrism";
        case ModelType::Imported: return "Imported";
        default: return "Unknown";
        }
    }
private:
    inline static Id nextId_=0;
    Id id_=++nextId_;
    Transform transform_;
    std::size_t childCount_=0;
    bool disableMultiSelection_=false;
    std::shared_ptr<FixedJointGroup> fixedGroup_;
    Id parentId_=0;
    Object* parent_=nullptr;
    std::vector<std::unique_ptr<Object>> pendingChildren_;
public:
    std::string name;
    Id fixedBaseId=0; // Optional direct child to which the other rigid children are fixed.
    std::size_t fixedJointCount()const{return fixedGroup_?fixedGroup_->count():0;}
    std::string persistentId; // Stable scene-instance identity; independent of the runtime actor ID.
    std::unique_ptr<MeshRenderer> meshRenderer;
    std::unique_ptr<RigidBody> body;
    std::shared_ptr<SoftBody> softBody; // Undo snapshots can retain detached actors.
    std::shared_ptr<SoftBody> softSource;
    std::shared_ptr<MeshRenderer> softSourceRenderer;
    Transform softSourceTransform,rigidSourceTransform;
    std::optional<RigidBody::Properties> rigidParameters;
    std::shared_ptr<const RigidBodyDesc> rigidCollision;
    std::shared_ptr<const SoftBody::Snapshot> softRestState;

    std::shared_ptr<SurfaceBody> surfaceBody;
    std::string surfaceError;
    bool hasSurface()const{return !hasTypeDefinition()&&specialData.contains("surfaceBody")&&meshRenderer&&!body&&!softBody;}
    void prepareSurface(PhysicsWorld& world){
        if(!hasSurface())return;
        if(!world.UsesGpu()){surfaceError="表面软体需要 GPU 物理";return;}
        const bool sheet=specialData.at("surfaceBody").value("sheet",false);
        const auto* cloth=sheet?clothPreset(specialData.at("surfaceBody").value("cloth",std::string{})):nullptr;
        const auto fabric=cloth?cloth->parameters(specialData.at("surfaceBody")):ClothProperties{};
        // PhysX caches vertex friction when registering the surface on the GPU.
        const bool compatible=surfaceBody&&surfaceBody->cloth()==cloth&&(!cloth||surfaceBody->fabric()==fabric);
        // Runtime motion must never invalidate the authored rest pose.
        const auto pose=parent_?parent_->matrix()*transform_.matrix():transform_.matrix();
        const bool fixed=specialData.at("surfaceBody").value("static",false);
        if(compatible&&surfaceBody->matches(pose,sheet)&&surfaceBody->fixed()==fixed)return;
        if(!surfaceError.empty())return;
        try{
            if(std::abs(glm::determinant(glm::mat3(pose)))<1.e-7f)throw std::runtime_error("Invalid surface scale");
            if(compatible&&surfaceBody->matches(pose,sheet)){
                surfaceBody->setFixed(fixed);return;
            }
            if(compatible&&surfaceBody->sheet()==sheet&&surfaceBody->sameSize(pose)){
                surfaceBody->transferFrom(*surfaceBody,pose);
            }else{
                auto next=std::make_shared<SurfaceBody>(world,pose,sheet,cloth,&fabric);
                if(surfaceBody&&surfaceBody->sheet()==sheet&&bool(surfaceBody->cloth())==bool(cloth))next->transferFrom(*surfaceBody,pose);
                surfaceBody=std::move(next);
            }
            surfaceBody->setFixed(fixed);
        }
        catch(const std::exception& e){surfaceError=e.what();}
    }
    std::string particleGenerator;
    std::string specialType;
    bool hasTypeDefinition()const noexcept{return !particleGenerator.empty()||!specialType.empty();}
    Id fractureOrigin=0;
    bool separatingFromParent=false;
    nlohmann::json specialData=nlohmann::json::object();
    bool specialBox=false;
    std::shared_ptr<SpecialObjectRuntime> specialRuntime;
    bool boxDebugGizmo()const noexcept{return batchGenerator.has_value()||specialBox;}
    std::optional<BatchGeneratorSettings> batchGenerator;
    std::unique_ptr<PlayerController> player;
    std::unique_ptr<SceneCamera> camera;
    std::unique_ptr<DirectionalLight> light;
    std::unique_ptr<PointLight> pointLight;
    std::unique_ptr<SpotLight> spotLight;
    std::unique_ptr<PrefabAssembly> assembly; // Destroy joints before the root body.
    template<class Visitor> void forEachCollisionBody(Visitor&& visitor) const {
        if(assembly){for(const auto& part:assembly->parts())if(!part.soft)visitor(*part.body);}
        else if(body)visitor(*body);
    }
    template<class Visitor> void forEachSoftBody(Visitor&& visitor)const{if(softBody)visitor(*softBody);if(assembly)assembly->forEachSoftBody(visitor);}
    bool ownsActor(const physx::PxRigidActor* actor)const { return (player&&player->actor()==actor)||(body&&(body->GetActor()==actor||(assembly&&assembly->owns(actor)))); }
    void setSceneEnabled(bool enabled) {
        if(!enabled&&assembly)assembly->setEnabled(false);
        if(player)player->setEnabled(enabled);
        if(body)body->SetSceneEnabled(enabled);
        if(softBody)softBody->SetSceneEnabled(enabled);
        if(enabled&&assembly)assembly->setEnabled(true);
    }
};
} // namespace engine
