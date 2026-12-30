#pragma once
#include "Rendering/Material.h"
#include "Scene/RoadModel.h"
#include "Rendering/TerrainMesh.h"
#include "Rendering/TerrainLod.h"
#include "Animation/SkeletalAnimation.h"
#include "Rendering/Models/ModelLibrary.h"
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/matrix_transform.hpp>

namespace engine {
namespace fracture { struct Fragment; }
// 可选的可视网格组件；不要求对象同时拥有刚体。
struct MaterialSlot {
    bool operator==(const MaterialSlot&)const=default;
    bool renderEquivalent(const MaterialSlot& other)const{return material.renderEquivalent(other.material)&&color==other.color&&surface==other.surface;}
    MaterialSettings material;
    glm::vec3 color{1};
    glm::vec2 surface{.25f,32};
};
struct MeshRenderer {
    std::shared_ptr<const struct TerrainDefinition> terrainDefinition;
    ModelType model=ModelType::Box;
    glm::vec3 color{1};
    glm::vec2 surface{.25f,32};
    MaterialSettings material;
    std::string modelLabel;
    std::filesystem::path terrainSourceFile;
    std::shared_ptr<const ModelData> importedModel;
    // Stored with the local mesh so editor copies and rigid/soft round trips
    // can recover the source topology without sharing a mutable actor.
    std::shared_ptr<const fracture::Fragment> fractureSource;
    std::vector<MaterialSlot> materialSlots; // Instance-owned; imported resources remain shared and immutable.
    // Derived geometry is per instance, never written back to the shared imported resource.
    std::shared_ptr<const ModelData> roadSource,roadDerived;
    glm::vec3 roadScale{0};
    void updateRoad(glm::vec3 scale) {
        if(importedModel!=roadDerived){roadSource.reset();roadDerived.reset();roadScale=glm::vec3(0);}
        const auto source=roadSource?roadSource:importedModel;
        const auto road=RoadModel::read(source.get());if(!road)return;
        if(roadDerived&&roadScale==scale)return;
        auto derived=road->scaled(*source,scale);
        roadSource=source;roadDerived=std::move(derived);importedModel=roadDerived;roadScale=scale;
    }
    bool groundSlab=false;
    bool terrainEnabled=false,terrainLodEnabled=true,terrainResizeHidden=false;
    float terrainLodStrength=1;
    std::uint64_t terrainOwner=0;
    glm::vec2 terrainDimensions{0};
    std::shared_ptr<const TerrainData> terrain;
    mutable std::shared_ptr<Mesh> groundGpu;
    mutable float groundGpuRepeat=-1;
    mutable glm::mat4 groundGpuMatrix{1};
    mutable std::shared_ptr<Mesh> terrainGpu;
    mutable std::shared_ptr<TerrainLodMesh> terrainLodGpu;
    mutable std::weak_ptr<const TerrainData> terrainGpuSource;
    const Mesh& terrainMesh()const {
        if(!terrainGpu||terrainGpuSource.lock()!=terrain){terrainGpu=buildTerrainMesh(*terrain);terrainGpuSource=terrain;}
        return *terrainGpu;
    }
    AnimatorSettings animator;
    mutable std::shared_ptr<AnimationPose> animationPose;
    AnimationPose* pose(float dt=0)const {
        if(!importedModel||!importedModel->animation)return nullptr;
        if(!animationPose||animationPose->source!=importedModel)animationPose=std::make_shared<AnimationPose>(importedModel);
        animationPose->update(animator,dt);return animationPose.get();
    }
};
struct BatchGeneratorSettings {
    static constexpr glm::vec3 defaultScale{5.9f,2.9f,4.2f};
    std::string prefab;
    int count=1;
};

struct Transform {
    glm::vec3 position{0},rotationDegrees{0},scale{1};
    [[nodiscard]] glm::mat4 matrix() const {
        return glm::scale(glm::translate(glm::mat4{1},position)*
            glm::mat4_cast(glm::quat(glm::radians(rotationDegrees))),scale);
    }
};
} // namespace engine
