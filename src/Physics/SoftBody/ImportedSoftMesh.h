#pragma once
#include "Rendering/Models/ModelImporter.h"
#include <PxPhysicsAPI.h>
#include <extensions/PxTetMakerExt.h>
#include <extensions/PxRemeshingExt.h>
#include <memory>
#include <cfloat>

namespace engine {
// Imported surfaces retain UVs and material seams. A bounded convex volume is
// used for FEM: open, thin and non-manifold render meshes need not be watertight.
struct SoftVertexBinding {glm::uvec4 indices;glm::vec4 weights;glm::vec4 normal{0},tangent{0};};
class ImportedSoftMesh final {
public:
    static physx::PxDeformableVolumeMesh* cook(physx::PxPhysics& physics,const ModelData& model,unsigned resolution) {
        using namespace physx;
        if(model.vertices.empty()||model.indices.empty()||resolution<4||resolution>12)throw std::invalid_argument("Invalid imported soft mesh.");
        glm::vec3 low(FLT_MAX),high(-FLT_MAX);
        for(const auto& v:model.vertices){for(int a=0;a<3;++a)if(!std::isfinite(v.position[a]))throw std::invalid_argument("Non-finite imported vertex.");low=glm::min(low,v.position);high=glm::max(high,v.position);}
        const auto size=high-low;const float extent=std::max({size.x,size.y,size.z});
        if(extent<.0001f)throw std::invalid_argument("Imported soft mesh is too small.");
        // Expand the hull slightly to contain curved surfaces after simplification, including thin glass/trim.
        const glm::vec3 padding(extent*.015f);
        std::vector<PxVec3> input;input.reserve(model.vertices.size()*6);
        for(const auto& v:model.vertices)for(int axis=0;axis<3;++axis)for(float sign:{-1.f,1.f}){auto p=v.position;p[axis]+=sign*padding[axis];input.emplace_back(p.x,p.y,p.z);}
        PxCookingParams params(physics.getTolerancesScale());params.buildGPUData=true;
        PxConvexMeshDesc desc;desc.points.count=static_cast<PxU32>(input.size());desc.points.stride=sizeof(PxVec3);desc.points.data=input.data();desc.flags=PxConvexFlag::eCOMPUTE_CONVEX;desc.vertexLimit=128;
        auto release=[](PxConvexMesh* p){if(p)p->release();};
        std::unique_ptr<PxConvexMesh,decltype(release)> hull(PxCreateConvexMesh(params,desc,physics.getPhysicsInsertionCallback()),release);
        if(!hull)throw std::runtime_error("Cannot build imported soft convex volume.");
        PxArray<PxVec3> points;for(PxU32 i=0;i<hull->getNbVertices();++i)points.pushBack(hull->getVertices()[i]);
        PxArray<PxU32> triangles;const auto* indices=hull->getIndexBuffer();
        for(PxU32 i=0;i<hull->getNbPolygons();++i){PxHullPolygon face;hull->getPolygonData(i,face);for(PxU32 j=1;j+1<face.mNbVerts;++j){triangles.pushBack(indices[face.mIndexBase]);triangles.pushBack(indices[face.mIndexBase+j]);triangles.pushBack(indices[face.mIndexBase+j+1]);}}
        // Collision needs a closed surface, not the FEM solver's full sampling
        // density. Keep the authored convex hull and its silhouette; only
        // reduce subdivisions on its faces. FEM voxel resolution stays intact.
        const unsigned collisionResolution=std::max(3u,(resolution+1)/2);
        PxRemeshingExt::limitMaxEdgeLength(triangles,points,extent/float(collisionResolution));
        PxSimpleTriangleMesh surface;surface.points.count=points.size();surface.points.stride=sizeof(PxVec3);surface.points.data=points.begin();surface.triangles.count=triangles.size()/3;surface.triangles.stride=3*sizeof(PxU32);surface.triangles.data=triangles.begin();
        PxArray<PxVec3> collision,simulation;PxArray<PxU32> collisionTets,simulationTets;
        if(!PxTetMaker::createConformingTetrahedronMesh(surface,collision,collisionTets,true))throw std::runtime_error("Cannot tetrahedralize imported soft volume.");
        PxTetrahedronMeshDesc collisionDesc(collision,collisionTets);PxArray<PxI32> mapping;mapping.resize(collision.size());
        if(!PxTetMaker::createVoxelTetrahedronMesh(collisionDesc,resolution,simulation,simulationTets,mapping.begin()))throw std::runtime_error("Cannot voxelize imported soft volume.");
        PxTetrahedronMeshDesc simulationDesc(simulation,simulationTets,PxTetrahedronMeshDesc::PxMeshFormat::eHEX_MESH);
        PxDeformableVolumeSimulationDataDesc simulationData(mapping);
        auto* result=PxCreateDeformableVolumeMesh(params,simulationDesc,collisionDesc,simulationData,physics.getPhysicsInsertionCallback());
        if(!result)throw std::runtime_error("Cannot cook imported soft volume.");return result;
    }
    static std::vector<SoftVertexBinding> bind(const ModelData& model,const physx::PxTetrahedronMesh& mesh) {
        using namespace physx;
        struct Tet{glm::uvec4 indices;glm::dvec3 origin;glm::dmat3 inverse;};std::vector<Tet> tets;
        const bool shortIndices=mesh.getTetrahedronMeshFlags().isSet(PxTetrahedronMeshFlag::e16_BIT_INDICES);
        const auto read=[&](PxU32 i){return shortIndices?PxU32(static_cast<const PxU16*>(mesh.getTetrahedrons())[i]):static_cast<const PxU32*>(mesh.getTetrahedrons())[i];};
        const auto point=[&](PxU32 i){const auto p=mesh.getVertices()[i];return glm::dvec3(p.x,p.y,p.z);};
        for(PxU32 t=0;t<mesh.getNbTetrahedrons();++t){glm::uvec4 ids(read(t*4),read(t*4+1),read(t*4+2),read(t*4+3));auto p=point(ids.w);glm::dmat3 matrix(point(ids.x)-p,point(ids.y)-p,point(ids.z)-p);if(std::abs(glm::determinant(matrix))>1e-20)tets.push_back({ids,p,glm::inverse(matrix)});}
        if(tets.empty())throw std::runtime_error("Imported volume has no valid tetrahedra.");
        std::vector<SoftVertexBinding> result;result.reserve(model.vertices.size());
        for(const auto& v:model.vertices){double best=DBL_MAX;SoftVertexBinding binding{};
            for(const auto& t:tets){auto xyz=t.inverse*(glm::dvec3(v.position)-t.origin);glm::dvec4 w(xyz,1-xyz.x-xyz.y-xyz.z);double error=0;for(int a=0;a<4;++a)error+=std::max(0.,-w[a]);if(error<best){best=error;binding={t.indices,glm::vec4(w)};if(error<1e-6)break;}}
            if(best>.25)throw std::runtime_error("Render surface lies outside soft proxy; conversion cancelled.");// Covector/vector coordinates preserve authored smoothing and tangent seams.
            const auto origin=point(binding.indices.w);const glm::dmat3 basis(point(binding.indices.x)-origin,point(binding.indices.y)-origin,point(binding.indices.z)-origin);
            binding.normal=glm::vec4(glm::transpose(basis)*glm::dvec3(v.normal),0);
            binding.tangent=glm::vec4(glm::inverse(basis)*glm::dvec3(v.tangent),v.tangent.w*(glm::determinant(basis)<0?-1.f:1.f));
            result.push_back(binding);
        }return result;
    }
};
}
