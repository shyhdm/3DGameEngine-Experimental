#pragma once
#include "Scene/TerrainData.h"
#include <PxPhysicsAPI.h>
#include <memory>

namespace engine {
class HeightFieldCollision final {
public:
    static constexpr physx::PxU32 filterTag=0x54455252u;
    HeightFieldCollision(physx::PxPhysics& physics,const TerrainData& terrain,float verticalScale) {
        using namespace physx;
        const auto count=std::size_t(terrain.resolution)*terrain.resolution;
        if(terrain.resolution<17||terrain.resolution>257||terrain.heights.size()!=count||!std::isfinite(verticalScale)||verticalScale<=0)
            throw std::invalid_argument("Invalid terrain heightfield.");
        float low=terrain.heights.front(),high=low;
        for(float h:terrain.heights){if(!std::isfinite(h)||std::abs(h)>10000)throw std::invalid_argument("Invalid terrain height.");low=std::min(low,h);high=std::max(high,h);}
        offset_=(low+high)*.5f;
        step_=std::max({(high-low)/32766.f,.001f/verticalScale,2*PX_MIN_HEIGHTFIELD_Y_SCALE/verticalScale});
        std::vector<PxHeightFieldSample> samples(count);
        for(int x=0;x<terrain.resolution;++x)for(int z=0;z<terrain.resolution;++z) {
            auto& sample=samples[std::size_t(x)*terrain.resolution+z];
            sample.height=static_cast<PxI16>(std::clamp(std::round((terrain.heights[terrain.index(x,z)]-offset_)/step_),-32767.f,32767.f));
            sample.materialIndex0=0;sample.materialIndex1=0;
            sample.clearTessFlag();
        }
        PxHeightFieldDesc desc;desc.nbRows=static_cast<PxU32>(terrain.resolution);desc.nbColumns=desc.nbRows;
        desc.format=PxHeightFieldFormat::eS16_TM;desc.samples.data=samples.data();desc.samples.stride=sizeof(PxHeightFieldSample);
        field_=PxCreateHeightField(desc,physics.getPhysicsInsertionCallback());
        if(!field_)throw std::runtime_error("Cannot create terrain heightfield.");
    }
    static bool update(physx::PxShape& shape,const TerrainData& terrain,const TerrainData& previous,glm::vec3 scale) {
        using namespace physx;
        const int n=terrain.resolution;
        if(n!=previous.resolution||shape.getGeometry().getType()!=PxGeometryType::eHEIGHTFIELD)return false;
        if(n<17||n>257||terrain.heights.size()!=std::size_t(n)*n)throw std::invalid_argument("Invalid terrain heightfield.");
        const auto geometry=static_cast<const PxHeightFieldGeometry&>(shape.getGeometry());
        auto* field=geometry.heightField;
        if(field->getNbRows()!=PxU32(n)||field->getNbColumns()!=PxU32(n))return false;
        const float step=geometry.heightScale/scale.y,offset=shape.getLocalPose().p.y/scale.y-.5f;
        int minX=n,minZ=n,maxX=-1,maxZ=-1;bool outside=false;
        for(int z=0;z<n;++z)for(int x=0;x<n;++x) {
            const auto i=terrain.index(x,z);const float h=terrain.heights[i];
            if(!std::isfinite(h)||std::abs(h)>10000)throw std::invalid_argument("Invalid terrain height.");
            if(h==previous.heights[i])continue;
            minX=std::min(minX,x);maxX=std::max(maxX,x);minZ=std::min(minZ,z);maxZ=std::max(maxZ,z);
            const float sample=(h-offset)/step;outside|=sample < -32767.f||sample > 32767.f;
        }
        if(maxX<0)return true;
        if(outside)return false;
        const int columns=maxZ-minZ+1,rows=maxX-minX+1;
        std::vector<PxHeightFieldSample> samples(std::size_t(rows)*columns);
        for(int x=minX;x<=maxX;++x)for(int z=minZ;z<=maxZ;++z) {
            auto& sample=samples[std::size_t(x-minX)*columns+z-minZ];
            sample.height=static_cast<PxI16>(std::clamp(std::round((terrain.heights[terrain.index(x,z)]-offset)/step),-32767.f,32767.f));
            sample.materialIndex0=0;sample.materialIndex1=0;sample.clearTessFlag();
        }
        PxHeightFieldDesc desc;desc.nbRows=PxU32(rows);desc.nbColumns=PxU32(columns);
        desc.format=PxHeightFieldFormat::eS16_TM;desc.samples.data=samples.data();desc.samples.stride=sizeof(PxHeightFieldSample);
        if(!field->modifySamples(minZ,minX,desc,false))throw std::runtime_error("Cannot update terrain heightfield.");
        shape.setGeometry(geometry);
        auto* actor=shape.getActor();auto* scene=actor?actor->getScene():nullptr;
        if(scene) {
            auto bounds=PxBounds3::empty();const auto pose=actor->getGlobalPose();
            for(int x=std::max(0,minX-1);x<=std::min(n-1,maxX+1);++x)for(int z=std::max(0,minZ-1);z<=std::min(n-1,maxZ+1);++z) {
                const auto i=terrain.index(x,z);
                for(float h:{previous.heights[i],terrain.heights[i]})bounds.include(pose.transform(PxVec3((float(x)/(n-1)-.5f)*scale.x,(.5f+h)*scale.y,(float(z)/(n-1)-.5f)*scale.z)));
            }
            bounds.fattenFast(.1f);
            struct Wake final:PxOverlapCallback {
                PxOverlapHit buffer[64];
                Wake():PxOverlapCallback(buffer,64){}
                PxAgain processTouches(const PxOverlapHit* hits,PxU32 count)override {
                    for(PxU32 i=0;i<count;++i)if(auto* body=hits[i].actor->is<PxRigidDynamic>();body&&!(body->getRigidBodyFlags()&PxRigidBodyFlag::eKINEMATIC))body->wakeUp();
                    return true;
                }
                void finalizeQuery()override{processTouches(touches,nbTouches);}
            } wake;
            scene->overlap(PxBoxGeometry(bounds.getExtents()),PxTransform(bounds.getCenter()),wake,PxQueryFilterData(PxQueryFlag::eDYNAMIC|PxQueryFlag::eNO_BLOCK));
        }
        return true;
    }

    ~HeightFieldCollision(){if(field_)field_->release();}
    HeightFieldCollision(const HeightFieldCollision&)=delete;
    HeightFieldCollision& operator=(const HeightFieldCollision&)=delete;
    physx::PxHeightField* get()const noexcept{return field_;}
    float step()const noexcept{return step_;}
    float offset()const noexcept{return offset_;}
private:
    physx::PxHeightField* field_=nullptr;
    float step_=1e-6f,offset_=0;
};
}
