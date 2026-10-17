#pragma once
#include "Rendering/Models/ModelLibrary.h"
#include <PxPhysicsAPI.h>
#include <extensions/PxDeformableVolumeExt.h>
#include <extensions/PxRemeshingExt.h>
#include <extensions/PxTetMakerExt.h>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>
#include <array>
#include <map>
#include <tuple>
#include <cmath>

namespace engine {
class SoftMeshLibrary
{
public:
    explicit SoftMeshLibrary(physx::PxPhysics& physics) : physics(physics) {}
    ~SoftMeshLibrary() = default;
    SoftMeshLibrary(const SoftMeshLibrary&) = delete;
    SoftMeshLibrary& operator=(const SoftMeshLibrary&) = delete;

    // The caller owns this instance; only immutable cooked bytes are shared.
    physx::PxDeformableVolumeMesh* CreateInstance(ModelType type, unsigned int resolution = 4, float scale = 1.0f)
    {
        using namespace physx;
        auto index = static_cast<std::size_t>(type);
        if (index >= static_cast<std::size_t>(ModelType::Imported) || resolution < 4 || resolution > 12 || !std::isfinite(scale) || scale <= 0.0f) throw std::invalid_argument("Invalid soft model.");
        int scaleKey = static_cast<int>(std::lround(scale * 1000.0f));
        float cookedScale = static_cast<float>(scaleKey) * 0.001f;
        auto key = std::make_tuple(index, resolution, scaleKey);
        auto found = meshes.find(key);
        if (found != meshes.end()) return instantiate(found->second);
        ModelData data = ModelBuilder::Create(type == ModelType::Plane ? ModelType::Box : type, 20, 10);
        PxArray<PxVec3> vertices;
        PxArray<PxU32> triangles;
        std::map<std::tuple<int, int, int>, PxU32> unique;
        std::vector<PxU32> remap;
        for (const auto& vertex : data.vertices)
        {
            PxVec3 p(vertex.position.x, vertex.position.y, vertex.position.z);
            if (type == ModelType::Plane) p.y = p.y * 0.12f - 0.06f;
            p *= cookedScale;
            auto vertexKey = std::make_tuple(int(std::round(p.x * 100000)), int(std::round(p.y * 100000)), int(std::round(p.z * 100000)));
            auto result = unique.emplace(vertexKey, vertices.size());
            if (result.second) vertices.pushBack(p);
            remap.push_back(result.first->second);
        }
        for (auto i : data.indices) triangles.pushBack(remap[i]);
        PxRemeshingExt::limitMaxEdgeLength(triangles, vertices, 0.2f * cookedScale);
        PxSimpleTriangleMesh surface;
        surface.points.count = vertices.size(); surface.points.stride = sizeof(PxVec3); surface.points.data = vertices.begin();
        surface.triangles.count = triangles.size() / 3; surface.triangles.stride = 3 * sizeof(PxU32); surface.triangles.data = triangles.begin();
        PxCookingParams params(physics.getTolerancesScale());
        params.buildGPUData = true;
        params.meshWeldTolerance = 0.00001f;
        params.meshPreprocessParams = PxMeshPreprocessingFlag::eWELD_VERTICES;
        // Cache immutable cooked bytes, never the mutable FEM rest matrices.
        // Each actor owns a separately loaded mesh so editor transforms cannot
        // alter existing bodies or corrupt bodies launched later.
        PxArray<PxVec3> collisionPoints,simulationPoints;
        PxArray<PxU32> collisionTets,simulationTets;
        if(!PxTetMaker::createConformingTetrahedronMesh(surface,collisionPoints,collisionTets,true))
            throw std::runtime_error("Cannot tetrahedralize soft-body mesh.");
        PxTetrahedronMeshDesc collisionDesc(collisionPoints,collisionTets);
        PxArray<PxI32> mapping;mapping.resize(collisionPoints.size());
        PxTetMaker::createVoxelTetrahedronMesh(collisionDesc,resolution,simulationPoints,simulationTets,mapping.begin());
        PxTetrahedronMeshDesc simulationDesc(simulationPoints,simulationTets,PxTetrahedronMeshDesc::PxMeshFormat::eHEX_MESH);
        PxDeformableVolumeSimulationDataDesc simulationData(mapping);
        CookedOutput output;
        if(!PxCookDeformableVolumeMesh(params,simulationDesc,collisionDesc,simulationData,output))
            throw std::runtime_error("Cannot cook PhysX soft-body mesh.");
        auto& bytes=meshes[key];bytes=std::move(output.bytes);
        return instantiate(bytes);
    }
private:
    struct CookedOutput final : physx::PxOutputStream {
        std::vector<physx::PxU8> bytes;
        uint64_t write(const void* data,uint64_t count) override {
            const auto* begin=static_cast<const physx::PxU8*>(data);bytes.insert(bytes.end(),begin,begin+count);return count;
        }
    };
    struct CookedInput final : physx::PxInputStream {
        const std::vector<physx::PxU8>& bytes;std::size_t position=0;
        explicit CookedInput(const std::vector<physx::PxU8>& value):bytes(value){}
        uint64_t read(void* data,uint64_t count) override {
            count=std::min<std::size_t>(count,bytes.size()-position);
            if(count)std::memcpy(data,bytes.data()+position,count);position+=count;return count;
        }
    };
    physx::PxPhysics& physics;
    std::map<std::tuple<std::size_t, unsigned int, int>, std::vector<physx::PxU8>> meshes;
    physx::PxDeformableVolumeMesh* instantiate(const std::vector<physx::PxU8>& bytes) {
        CookedInput input(bytes);
        auto* mesh=physics.createDeformableVolumeMesh(input);
        if(!mesh)throw std::runtime_error("Cannot load PhysX soft-body mesh.");
        return mesh;
    }
};


} // namespace engine
