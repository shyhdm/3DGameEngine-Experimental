#pragma once
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions
// are met:
//  * Redistributions of source code must retain the above copyright
//    notice, this list of conditions and the following disclaimer.
//  * Redistributions in binary form must reproduce the above copyright
//    notice, this list of conditions and the following disclaimer in the
//    documentation and/or other materials provided with the distribution.
//  * Neither the name of NVIDIA CORPORATION nor the names of its
//    contributors may be used to endorse or promote products derived
//    from this software without specific prior written permission.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS ''AS IS'' AND ANY
// EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
// IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
// PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL THE COPYRIGHT OWNER OR
// CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
// EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
// PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
// PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
// OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
// (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
// OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
//
// Copyright (c) 2008-2026 NVIDIA Corporation. All rights reserved.
// Copyright (c) 2004-2008 AGEIA Technologies, Inc. All rights reserved.
// Copyright (c) 2001-2004 NovodeX AG. All rights reserved.


#include <PxPhysicsAPI.h>
#include "Physics/RigidBody/CollisionMesh.h"
#include "Physics/RigidBody/HeightFieldCollision.h"
#include <memory>
#include <algorithm>
#include <glm/glm.hpp>
#include <extensions/PxMassProperties.h>
#include <vector>
#include <cmath>
#include <array>
#include <stdexcept>

// 缓存单位尺寸的凸包。同一个物理世界内共享，不能比 PxPhysics 活得更久。
namespace engine {
enum class BodyShape { Box, Sphere, Plane, Cylinder, Cone, Capsule, Torus, TriangularPrism, ConvexMesh };
class CollisionLibrary
{
public:
    explicit CollisionLibrary(physx::PxPhysics& physics) : physics(physics) {}
    ~CollisionLibrary()=default;
    CollisionLibrary(const CollisionLibrary&) = delete;
    CollisionLibrary& operator=(const CollisionLibrary&) = delete;

    void Attach(physx::PxRigidActor& actor, BodyShape type, glm::vec3 scale, physx::PxMaterial& material,
        std::span<const glm::vec3> vertices={},physx::PxU16 maxVertices=64,bool buildGPUData=true)
    {
        using namespace physx;
        switch (type)
        {
        case BodyShape::Box:
            Add(actor, PxBoxGeometry(scale.x * 0.5f, scale.y * 0.5f, scale.z * 0.5f), material); break;
        case BodyShape::Plane:
            // 有限平面用薄盒子碰撞，顶面位于模型的局部 y=0。
            Add(actor, PxBoxGeometry(scale.x * 0.5f, 0.02f, scale.z * 0.5f), material, PxTransform(PxVec3(0, -0.02f, 0))); break;
        case BodyShape::Sphere:
            if(scale.x==scale.y&&scale.x==scale.z)Add(actor, PxSphereGeometry(0.5f * scale.x), material);
            else for(const auto& mesh:GetRounded(type))Add(actor,PxConvexMeshGeometry(mesh->Get(),PxMeshScale(PxVec3(scale.x,scale.y,scale.z))),material);
            break;
        case BodyShape::Capsule:
            // PhysX 原生胶囊沿 X 轴，模型沿 Y 轴，形状局部旋转 90 度。
            if(scale.x==scale.y&&scale.x==scale.z)
                Add(actor, PxCapsuleGeometry(0.5f * scale.x, 0.5f * scale.y), material, PxTransform(PxQuat(PxHalfPi, PxVec3(0, 0, 1))));
            else for(const auto& mesh:GetRounded(type))Add(actor,PxConvexMeshGeometry(mesh->Get(),PxMeshScale(PxVec3(scale.x,scale.y,scale.z))),material);
            break;
        case BodyShape::Cylinder:
        case BodyShape::Cone:
        case BodyShape::TriangularPrism:
            Add(actor, PxConvexMeshGeometry(Get(type), PxMeshScale(PxVec3(scale.x, scale.y, scale.z))), material); break;
        case BodyShape::ConvexMesh:
            Add(actor,PxConvexMeshGeometry(GetImported(vertices,maxVertices,buildGPUData),PxMeshScale(PxVec3(scale.x,scale.y,scale.z))),material); break;
        case BodyShape::Torus:
            for (unsigned int i = 0; i < 16; ++i) {
                const PxQuat rotation(PxTwoPi * static_cast<float>(i) / 16.0f,PxVec3(0,1,0));
                Add(actor,PxConvexMeshGeometry(Get(type),PxMeshScale(PxVec3(scale.x,scale.y,scale.z),rotation)),material,PxTransform(rotation));
            }
            break;
        default: throw std::invalid_argument("Unknown collision model.");
        }
    }

    void AttachHeightField(physx::PxRigidActor& actor,glm::vec3 scale,physx::PxMaterial& material,const TerrainData& terrain,bool tiled=false,const HeightFieldCollision::Prepared* prepared=nullptr) {
        using namespace physx;
        if(!actor.is<PxRigidStatic>())throw std::invalid_argument("Terrain heightfield requires a static actor.");
        if(terrain.visibleBounds!=glm::vec4(-.5f,-.5f,.5f,.5f)) {
            if(tiled){AttachCroppedHeightFields(actor,scale,material,terrain);return;}
            // Cropped edge cells are not uniformly spaced. A heightfield would
            // squeeze the entire tile resolution into the cropped area.
            HeightFieldCollision::quantization(terrain,scale.y); // retain input validation
            const auto grid=terrain.baseGrid();
            AttachTriangles(actor,scale,material,grid.vertices,grid.indices,tiled);
            PxShape* shape=nullptr;actor.getShapes(&shape,1,actor.getNbShapes()-1);
            shape->setSimulationFilterData(PxFilterData(0,0,0,HeightFieldCollision::filterTag));
            return;
        }
        const float cells=static_cast<float>(terrain.resolution-1);
        const auto bounds=terrain.visibleBounds;
        const int patch=tiled?128:terrain.resolution-1;
        if(prepared&&(prepared->source!=&terrain||prepared->bounds!=terrain.visibleBounds||prepared->scale!=scale.y||prepared->tiled!=tiled))prepared=nullptr;
        const auto encoding=prepared?prepared->encoding:HeightFieldCollision::quantization(terrain,scale.y);
        std::size_t patchIndex=0;
        for(int x=0;x<terrain.resolution-1;x+=patch)for(int z=0;z<terrain.resolution-1;z+=patch){
        HeightFieldCollision field(physics,terrain,scale.y,{x,z,std::min(x+patch,terrain.resolution-1),std::min(z+patch,terrain.resolution-1)},encoding,prepared?std::span<const PxU8>(prepared->patches.at(patchIndex++)):std::span<const PxU8>{});
        const PxHeightFieldGeometry geometry(field.get(),PxMeshGeometryFlag::eDOUBLE_SIDED,field.step()*scale.y,scale.x*(bounds.z-bounds.x)/cells,scale.z*(bounds.w-bounds.y)/cells);
        if(!geometry.isValid())throw std::invalid_argument("Terrain scale is below PhysX heightfield limits.");
        const auto origin=glm::mix(glm::vec2(bounds),glm::vec2(bounds.z,bounds.w),glm::vec2(x,z)/cells);
        Add(actor,geometry,material,PxTransform(PxVec3(origin.x*scale.x,(.5f+field.offset())*scale.y,origin.y*scale.z)));
        PxShape* shape=nullptr;actor.getShapes(&shape,1,actor.getNbShapes()-1);
        shape->setSimulationFilterData(PxFilterData(0,0,0,HeightFieldCollision::filterTag));
        }
    }
    // A clipped grid has short boundary cells and uniformly spaced interior cells.
    // Split at those boundaries instead of stretching a single heightfield or using
    // a thin GPU triangle mesh, which fast deformable volumes can pass through.
    void AttachCroppedHeightFields(physx::PxRigidActor& actor,glm::vec3 scale,physx::PxMaterial& material,const TerrainData& terrain){
        using namespace physx;
        const auto encoding=HeightFieldCollision::quantization(terrain,scale.y);const auto region=terrain.baseGridRegion();
        const auto cuts=[](int first,int last){std::vector<int> result{first};if(first+1<last)result.push_back(first+1);for(int i=first+129;i<last-1;i+=128)result.push_back(i);if(last-1>first)result.push_back(last-1);result.push_back(last);std::sort(result.begin(),result.end());result.erase(std::unique(result.begin(),result.end()),result.end());return result;};
        const auto xs=cuts(region.x,region.z),zs=cuts(region.y,region.w);
        for(std::size_t xi=1;xi<xs.size();++xi)for(std::size_t zi=1;zi<zs.size();++zi){
            const int x0=xs[xi-1],x1=xs[xi],z0=zs[zi-1],z1=zs[zi],rows=x1-x0+1,columns=z1-z0+1;
            const auto origin=terrain.position(x0,z0),end=terrain.position(x1,z1);
            const float dx=(end.x-origin.x)*scale.x/(rows-1),dz=(end.z-origin.z)*scale.z/(columns-1);
            if(dx<=0||dz<=0)continue;
            std::vector<PxHeightFieldSample> samples(std::size_t(rows)*columns);
            for(int x=x0;x<=x1;++x)for(int z=z0;z<=z1;++z){auto& sample=samples[std::size_t(x-x0)*columns+z-z0];sample.height=PxI16(std::clamp(std::round((terrain.position(x,z).y-.5f-encoding.x)/encoding.y),-32767.f,32767.f));sample.materialIndex0=sample.materialIndex1=0;sample.clearTessFlag();}
            PxHeightFieldDesc desc;desc.nbRows=rows;desc.nbColumns=columns;desc.format=PxHeightFieldFormat::eS16_TM;desc.samples.data=samples.data();desc.samples.stride=sizeof(PxHeightFieldSample);
            auto* field=PxCreateHeightField(desc,physics.getPhysicsInsertionCallback());if(!field)throw std::runtime_error("Cannot create clipped terrain heightfield.");
            const PxHeightFieldGeometry geometry(field,PxMeshGeometryFlag::eDOUBLE_SIDED,encoding.y*scale.y,dx,dz);
            try{if(!geometry.isValid())throw std::invalid_argument("Terrain scale is below PhysX heightfield limits.");Add(actor,geometry,material,PxTransform(PxVec3(origin.x*scale.x,(.5f+encoding.x)*scale.y,origin.z*scale.z)));}catch(...){field->release();throw;}field->release();
            PxShape* shape=nullptr;actor.getShapes(&shape,1,actor.getNbShapes()-1);shape->setSimulationFilterData(PxFilterData(0,0,0,HeightFieldCollision::filterTag));
        }
    }
    void AttachTriangles(physx::PxRigidActor& actor,glm::vec3 scale,physx::PxMaterial& material,
                         std::span<const glm::vec3> vertices,std::span<const std::uint32_t> indices,bool buildGPUData=true) {
        using namespace physx;
        if(!actor.is<PxRigidStatic>())throw std::invalid_argument("Triangle collision requires a static actor.");
        TriangleCollisionMesh mesh(physics,vertices,indices,buildGPUData);
        Add(actor,PxTriangleMeshGeometry(mesh.Get(),PxMeshScale(PxVec3(scale.x,scale.y,scale.z)),PxMeshGeometryFlag::eDOUBLE_SIDED),material);
    }

    // Use the SDK's header-only mass helpers, avoiding /MD static extensions.
    static physx::PxMassProperties MassProperties(const physx::PxRigidDynamic& actor,float density) {
        using namespace physx;
        const PxU32 count=actor.getNbShapes();
        std::vector<PxShape*> shapes(count);
        actor.getShapes(shapes.data(),count);
        std::vector<PxMassProperties> properties;
        std::vector<PxTransform> poses;
        properties.reserve(count); poses.reserve(count);
        for(const auto* shape:shapes) {
            properties.push_back(Properties(shape->getGeometry()));
            poses.push_back(shape->getLocalPose());
        }
        auto total=PxMassProperties::sum(properties.data(),poses.data(),count);
        total.mass*=density; total.inertiaTensor*=density;
        return total;
    }
    static void UpdateMass(physx::PxRigidDynamic& actor,float density) {
        using namespace physx;
        const auto total=MassProperties(actor,density);
        PxQuat axes(PxIdentity);
        const PxVec3 inertia=PxMassProperties::getMassSpaceInertia(total.inertiaTensor,axes);
        if(!PxIsFinite(total.mass) || total.mass<=0 || !inertia.isFinite() ||
           inertia.x<=0 || inertia.y<=0 || inertia.z<=0 || !total.centerOfMass.isFinite())
            throw std::invalid_argument("Rigid body mass or inertia is out of range.");
        actor.setMass(total.mass);
        actor.setMassSpaceInertiaTensor(inertia);
        actor.setCMassLocalPose(PxTransform(total.centerOfMass,axes));
    }
private:
    static physx::PxMassProperties Properties(const physx::PxGeometry& geometry) {
        using namespace physx;
        PxMassProperties result;
        auto& mass=result.mass;
        auto& inertiaTensor=result.inertiaTensor;
        auto& centerOfMass=result.centerOfMass;
        // Geometry calculations from the local SDK PxMassProperties.h.
        // Select only the supported shapes so no static convex-core extension is linked.
        switch(geometry.getType()) {
			case PxGeometryType::eSPHERE:
			{
				const PxSphereGeometry& s = static_cast<const PxSphereGeometry&>(geometry);
				mass = (4.0f / 3.0f) * PxPi * s.radius * s.radius * s.radius;
				inertiaTensor = PxMat33::createDiagonal(PxVec3(2.0f / 5.0f * mass * s.radius * s.radius));
				centerOfMass = PxVec3(0.0f);
			}
			break;

			case PxGeometryType::eBOX:
			{
				const PxBoxGeometry& b = static_cast<const PxBoxGeometry&>(geometry);
				mass = b.halfExtents.x * b.halfExtents.y * b.halfExtents.z * 8.0f;
				PxVec3 d2 = b.halfExtents.multiply(b.halfExtents);
				inertiaTensor = PxMat33::createDiagonal(PxVec3(d2.y + d2.z, d2.x + d2.z, d2.x + d2.y)) * (mass * 1.0f / 3.0f);
				centerOfMass = PxVec3(0.0f);
			}
			break;

			case PxGeometryType::eCAPSULE:
			{
				const PxCapsuleGeometry& c = static_cast<const PxCapsuleGeometry&>(geometry);
				PxReal r = c.radius, h = c.halfHeight;
				mass = ((4.0f / 3.0f) * r + 2 * c.halfHeight) * PxPi * r * r;

				PxReal a = r*r*r * (8.0f / 15.0f) + h*r*r * (3.0f / 2.0f) + h*h*r * (4.0f / 3.0f) + h*h*h * (2.0f / 3.0f);
				PxReal b = r*r*r * (8.0f / 15.0f) + h*r*r;
				inertiaTensor = PxMat33::createDiagonal(PxVec3(b, a, a) * PxPi * r * r);
				centerOfMass = PxVec3(0.0f);
			}
			break;

			case PxGeometryType::eCONVEXMESH:
			{
				const PxConvexMeshGeometry& c = static_cast<const PxConvexMeshGeometry&>(geometry);
				PxVec3 unscaledCoM;
				PxMat33 unscaledInertiaTensorNonCOM; // inertia tensor of convex mesh in mesh local space
				PxMat33 unscaledInertiaTensorCOM;
				PxReal unscaledMass;
				c.convexMesh->getMassInformation(unscaledMass, unscaledInertiaTensorNonCOM, unscaledCoM);

				// inertia tensor relative to center of mass
				unscaledInertiaTensorCOM[0][0] = unscaledInertiaTensorNonCOM[0][0] - unscaledMass*PxReal((unscaledCoM.y*unscaledCoM.y+unscaledCoM.z*unscaledCoM.z));
				unscaledInertiaTensorCOM[1][1] = unscaledInertiaTensorNonCOM[1][1] - unscaledMass*PxReal((unscaledCoM.z*unscaledCoM.z+unscaledCoM.x*unscaledCoM.x));
				unscaledInertiaTensorCOM[2][2] = unscaledInertiaTensorNonCOM[2][2] - unscaledMass*PxReal((unscaledCoM.x*unscaledCoM.x+unscaledCoM.y*unscaledCoM.y));
				unscaledInertiaTensorCOM[0][1] = unscaledInertiaTensorCOM[1][0] = (unscaledInertiaTensorNonCOM[0][1] + unscaledMass*PxReal(unscaledCoM.x*unscaledCoM.y));
				unscaledInertiaTensorCOM[1][2] = unscaledInertiaTensorCOM[2][1] = (unscaledInertiaTensorNonCOM[1][2] + unscaledMass*PxReal(unscaledCoM.y*unscaledCoM.z));
				unscaledInertiaTensorCOM[0][2] = unscaledInertiaTensorCOM[2][0] = (unscaledInertiaTensorNonCOM[0][2] + unscaledMass*PxReal(unscaledCoM.z*unscaledCoM.x));

				const PxMeshScale& s = c.scale;
				mass = unscaledMass * s.scale.x * s.scale.y * s.scale.z;
				centerOfMass = s.transform(unscaledCoM);
				inertiaTensor = PxMassProperties::scaleInertia(unscaledInertiaTensorCOM, s.rotation, s.scale);
			}
			break;


        default: throw std::invalid_argument("Unsupported rigid collision geometry.");
        }
        return result;
    }

    physx::PxPhysics& physics;
    std::array<std::unique_ptr<CollisionMesh>,4> meshes;
    struct ImportedMesh {
        std::vector<glm::vec3> vertices;
        physx::PxU16 maxVertices;
        bool buildGPUData;
        std::unique_ptr<CollisionMesh> mesh;
    };
    std::vector<ImportedMesh> importedMeshes_;
    physx::PxConvexMesh* GetImported(std::span<const glm::vec3> vertices,physx::PxU16 maxVertices,bool buildGPUData) {
        // 比较完整顶点数据与生成参数，避免同名模型或哈希碰撞复用错误网格。
        for(const auto& entry:importedMeshes_)
            if(entry.maxVertices==maxVertices && entry.buildGPUData==buildGPUData && entry.vertices.size()==vertices.size() &&
               std::equal(entry.vertices.begin(),entry.vertices.end(),vertices.begin())) return entry.mesh->Get();
        auto mesh=std::make_unique<CollisionMesh>(physics,vertices,maxVertices,buildGPUData);
        if(importedMeshes_.size()>=128)importedMeshes_.erase(importedMeshes_.begin());
        importedMeshes_.push_back({std::vector<glm::vec3>(vertices.begin(),vertices.end()),maxVertices,buildGPUData,std::move(mesh)});
        return importedMeshes_.back().mesh->Get();
    }

    std::array<std::vector<std::unique_ptr<CollisionMesh>>,2> roundedMeshes_;
    const std::vector<std::unique_ptr<CollisionMesh>>& GetRounded(BodyShape type) {
        const auto index=type==BodyShape::Sphere?0:1;
        if(roundedMeshes_[index].empty()) {
            std::vector<std::unique_ptr<CollisionMesh>> roundedParts;
            for(int sign:{-1,1})for(int quadrant=0;quadrant<4;++quadrant) {
                std::vector<glm::vec3> points{{0,0,0}};
                for(int ring=0;ring<=4;++ring)for(int segment=0;segment<=4;++segment) {
                    const float latitude=physx::PxHalfPi*float(ring)/4;
                    const float angle=physx::PxHalfPi*(float(quadrant)+float(segment)/4);
                    const float radius=ring==0?0.f:.5f*std::sin(latitude);
                    const float y=sign*(.5f*std::cos(latitude)+(index==1?.5f:0.f));
                    points.emplace_back(radius*std::cos(angle),y,radius*std::sin(angle));
                    if(index==1&&ring==4)points.emplace_back(radius*std::cos(angle),0,radius*std::sin(angle));
                }
                roundedParts.push_back(std::make_unique<CollisionMesh>(physics,points,64,true));
            }
            roundedMeshes_[index]=std::move(roundedParts);
        }
        return roundedMeshes_[index];
    }

    void Add(physx::PxRigidActor& actor, const physx::PxGeometry& geometry, physx::PxMaterial& material, physx::PxTransform pose = physx::PxTransform(physx::PxIdentity))
    {
        auto* shape = physics.createShape(geometry, material, true);
        if (!shape) throw std::runtime_error("Cannot create collision shape.");
        shape->setLocalPose(pose);
        bool attached = actor.attachShape(*shape);
        shape->release();
        if (!attached) throw std::runtime_error("Cannot attach collision shape.");
    }

    physx::PxConvexMesh* Get(BodyShape type)
    {
        using namespace physx;
        std::size_t index = type == BodyShape::Cylinder ? 0 : type == BodyShape::Cone ? 1 : type == BodyShape::TriangularPrism ? 3 : 2;
        if (meshes[index]) return meshes[index]->Get();
        std::vector<glm::vec3> points;
        if (type == BodyShape::TriangularPrism)
        {
            constexpr float baseDepth=.8660254037844386f;
            for (float y : {-.5f,.5f}) {
                points.emplace_back(-.5f,y,-baseDepth*.5f);
                points.emplace_back(0,y,baseDepth*.5f);
                points.emplace_back(.5f,y,-baseDepth*.5f);
            }
        }
        else if (type == BodyShape::Torus)
        {
            // 一段环管的凸包，两端各 16 点；16 段共享同一个网格。
            for (int end : {-1, 1})
                for (unsigned int j = 0; j < 16; ++j)
                {
                    float a = end * PxPi / 16.0f, b = PxTwoPi * static_cast<float>(j) / 16.0f;
                    float r = 0.65f + 0.2f * std::cos(b);
                    points.emplace_back(r * std::cos(a), 0.2f * std::sin(b), r * std::sin(a));
                }
        }
        else
        {
            for (unsigned int i = 0; i < 32; ++i)
            {
                float angle = PxTwoPi * static_cast<float>(i) / 32.0f;
                points.emplace_back(0.5f * std::cos(angle), -0.5f, 0.5f * std::sin(angle));
                if (type == BodyShape::Cylinder) points.emplace_back(points.back().x, 0.5f, points.back().z);
            }
            if (type == BodyShape::Cone) points.emplace_back(0.0f, 0.5f, 0.0f);
        }
        meshes[index]=std::make_unique<CollisionMesh>(physics,points,255,true);
        return meshes[index]->Get();
    }
};

} // namespace engine
