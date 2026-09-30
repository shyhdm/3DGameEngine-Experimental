#pragma once
#include <PxPhysicsAPI.h>
#include <glm/glm.hpp>
#include <span>
#include <vector>
#include <limits>
#include <stdexcept>
#include <utility>

namespace engine {
// 从模型顶点生成凸包，持有一份 PhysX 网格引用；必须在 PxPhysics 销毁前释放。
class CollisionMesh final {
public:
    CollisionMesh(physx::PxPhysics& physics,std::span<const glm::vec3> vertices,
        physx::PxU16 maxVertices=64,bool buildGPUData=true) {
        using namespace physx;
        if(vertices.size()<4 || vertices.size()>std::numeric_limits<PxU32>::max() || maxVertices<4 || maxVertices>255)
            throw std::invalid_argument("Invalid convex collision mesh input or vertex limit.");
        std::vector<PxVec3> points;
        points.reserve(vertices.size());
        for(const auto& v:vertices) {
            const PxVec3 point(v.x,v.y,v.z);
            if(!point.isFinite()) throw std::invalid_argument("Collision mesh contains non-finite vertices.");
            points.push_back(point);
        }
        PxConvexMeshDesc description;
        description.points.count=static_cast<PxU32>(points.size());
        description.points.stride=sizeof(PxVec3);
        description.points.data=points.data();
        description.flags=PxConvexFlag::eCOMPUTE_CONVEX;
        description.vertexLimit=maxVertices;
        PxCookingParams params(physics.getTolerancesScale());
        params.buildGPUData=buildGPUData;
        mesh_=PxCreateConvexMesh(params,description,physics.getPhysicsInsertionCallback());
        if(!mesh_) throw std::runtime_error("Cannot cook convex collision mesh.");
    }
    ~CollisionMesh() { if(mesh_) mesh_->release(); }
    CollisionMesh(const CollisionMesh&)=delete;
    CollisionMesh& operator=(const CollisionMesh&)=delete;
    CollisionMesh(CollisionMesh&& other) noexcept : mesh_(std::exchange(other.mesh_,nullptr)) {}
    CollisionMesh& operator=(CollisionMesh&& other) noexcept {
        if(this!=&other) { if(mesh_) mesh_->release(); mesh_=std::exchange(other.mesh_,nullptr); }
        return *this;
    }
    physx::PxConvexMesh* Get() const noexcept { return mesh_; }
private:
    physx::PxConvexMesh* mesh_=nullptr;
};
} // namespace engine
