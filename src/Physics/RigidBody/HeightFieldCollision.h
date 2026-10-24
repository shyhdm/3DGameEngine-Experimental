#pragma once
#include "Scene/TerrainData.h"
#include "Physics/PhysicsWorld/WakeOverlaps.h"
#include <PxPhysicsAPI.h>
#include <memory>
#include <span>
#include <cstring>

namespace engine {
class HeightFieldCollision final {
public:
    struct Prepared {
        const TerrainData* source=nullptr;
        glm::vec4 bounds{};glm::vec2 encoding{};
        float scale=1;bool tiled=false;
        std::vector<std::vector<physx::PxU8>> patches;
    };
private:
    struct CookOutput final:physx::PxOutputStream {
        std::vector<physx::PxU8> bytes;
        uint64_t write(const void* data,uint64_t size)override{
            const auto* first=static_cast<const physx::PxU8*>(data);
            bytes.insert(bytes.end(),first,first+size);return size;
        }
    };
    struct CookInput final:physx::PxInputData {
        std::span<const physx::PxU8> bytes;uint64_t position=0;
        explicit CookInput(std::span<const physx::PxU8> value):bytes(value){}
        uint64_t read(void* destination,uint64_t count)override{
            count=std::min(count,uint64_t(bytes.size())-position);
            if(count)std::memcpy(destination,bytes.data()+position,count);
            position+=count;return count;
        }
        uint64_t getLength()const override{return uint64_t(bytes.size());}
        void seek(uint64_t offset)override{position=std::min(offset,getLength());}
        uint64_t tell()const override{return position;}
    };
    static std::vector<physx::PxHeightFieldSample> makeSamples(const TerrainData& terrain,glm::ivec4 region,glm::vec2 encoding){
        using namespace physx;
        const int rows=region.z-region.x+1,columns=region.w-region.y+1;
        std::vector<PxHeightFieldSample> samples(std::size_t(rows)*columns);
        for(int x=region.x;x<=region.z;++x)for(int z=region.y;z<=region.w;++z){
            auto& sample=samples[std::size_t(x-region.x)*columns+z-region.y];
            const auto p=glm::mix(glm::vec2(terrain.visibleBounds),glm::vec2(terrain.visibleBounds.z,terrain.visibleBounds.w),glm::vec2(x,z)/float(terrain.resolution-1));
            sample.height=static_cast<PxI16>(std::clamp(std::round(((terrain.visibleBounds==glm::vec4(-.5f,-.5f,.5f,.5f)?terrain.heights[terrain.index(x,z)]:terrain.sample(p.x,p.y))-encoding.x)/encoding.y),-32767.f,32767.f));
            sample.materialIndex0=0;sample.materialIndex1=0;sample.clearTessFlag();
        }
        return samples;
    }
public:
    // Pure cooking: the worker never touches a live actor, shape, scene or physics factory.
    static std::shared_ptr<const Prepared> prepare(const TerrainData& terrain,float scale,bool tiled){
        using namespace physx;
        auto result=std::make_shared<Prepared>();result->source=&terrain;result->bounds=terrain.visibleBounds;
        result->scale=scale;result->tiled=tiled;result->encoding=quantization(terrain,scale);
        const int patch=tiled?128:terrain.resolution-1;
        for(int x=0;x<terrain.resolution-1;x+=patch)for(int z=0;z<terrain.resolution-1;z+=patch){
            const glm::ivec4 region{x,z,std::min(x+patch,terrain.resolution-1),std::min(z+patch,terrain.resolution-1)};
            const auto samples=makeSamples(terrain,region,result->encoding);
            PxHeightFieldDesc desc;desc.nbRows=region.z-region.x+1;desc.nbColumns=region.w-region.y+1;
            desc.format=PxHeightFieldFormat::eS16_TM;desc.samples.data=samples.data();desc.samples.stride=sizeof(PxHeightFieldSample);
            CookOutput output;if(!PxCookHeightField(desc,output))throw std::runtime_error("Cannot cook streamed terrain heightfield.");
            result->patches.push_back(std::move(output.bytes));
        }
        return result;
    }
    static constexpr physx::PxU32 filterTag=0x54455252u;
    static glm::vec2 quantization(const TerrainData& terrain,float verticalScale) {
        using namespace physx;
        if(terrain.resolution<TerrainMinimumResolution||terrain.resolution>TerrainMaximumResolution||terrain.heights.size()!=std::size_t(terrain.resolution)*terrain.resolution||!std::isfinite(verticalScale)||verticalScale<=0)throw std::invalid_argument("Invalid terrain heightfield.");
        float low=terrain.heights.front(),high=low;
        for(float h:terrain.heights){if(!std::isfinite(h)||std::abs(h)>10000)throw std::invalid_argument("Invalid terrain height.");low=std::min(low,h);high=std::max(high,h);}
        return {(low+high)*.5f,std::max({(high-low)/32766.f,.001f/verticalScale,2*PX_MIN_HEIGHTFIELD_Y_SCALE/verticalScale})};
    }
    HeightFieldCollision(physx::PxPhysics& physics,const TerrainData& terrain,float verticalScale,glm::ivec4 region=glm::ivec4(-1),glm::vec2 encoding=glm::vec2(0),std::span<const physx::PxU8> cooked={}) {
        using namespace physx;
        const auto count=std::size_t(terrain.resolution)*terrain.resolution;
        if(terrain.resolution<TerrainMinimumResolution||terrain.resolution>TerrainMaximumResolution||terrain.heights.size()!=count||!std::isfinite(verticalScale)||verticalScale<=0)
            throw std::invalid_argument("Invalid terrain heightfield.");
        if(region.x<0)region={0,0,terrain.resolution-1,terrain.resolution-1};
        if(region.x<0||region.y<0||region.z>=terrain.resolution||region.w>=terrain.resolution||region.z<=region.x||region.w<=region.y)throw std::invalid_argument("Invalid terrain collision region.");
        if(encoding.y<=0)encoding=quantization(terrain,verticalScale);offset_=encoding.x;step_=encoding.y;
        const int rows=region.z-region.x+1,columns=region.w-region.y+1;
        if(!cooked.empty()){
            CookInput input(cooked);field_=physics.createHeightField(input);
            if(!field_)throw std::runtime_error("Cannot load streamed terrain heightfield.");
            return;
        }
        const auto samples=makeSamples(terrain,region,encoding);
        PxHeightFieldDesc desc;desc.nbRows=PxU32(rows);desc.nbColumns=PxU32(columns);
        desc.format=PxHeightFieldFormat::eS16_TM;desc.samples.data=samples.data();desc.samples.stride=sizeof(PxHeightFieldSample);
        field_=PxCreateHeightField(desc,physics.getPhysicsInsertionCallback());
        if(!field_)throw std::runtime_error("Cannot create terrain heightfield.");
    }
    static bool resample(const TerrainData& terrain,float step,float offset,std::vector<physx::PxHeightFieldSample>& samples,glm::ivec4 region={0,0,TerrainMaximumIntervals,TerrainMaximumIntervals}) {
        using namespace physx;const int n=terrain.resolution;
        region=glm::clamp(region,glm::ivec4(0),glm::ivec4(n-1));const int columns=region.w-region.y+1;
        samples.resize(std::size_t(region.z-region.x+1)*columns);
        struct Coordinate {int cell;float fraction;};
        std::vector<Coordinate> xs(n),zs(n);
        const auto coordinate=[n](float low,float high,int i) {
            const float p=glm::mix(low,high,float(i)/float(n-1));
            const float f=std::clamp(p+.5f,0.f,1.f)*float(n-1);
            const int cell=std::min(int(f),n-2);return Coordinate{cell,f-cell};
        };
        for(int i=0;i<n;++i){xs[i]=coordinate(terrain.visibleBounds.x,terrain.visibleBounds.z,i);zs[i]=coordinate(terrain.visibleBounds.y,terrain.visibleBounds.w,i);}
        for(int x=region.x;x<=region.z;++x) {
            const auto [ix,u]=xs[x];auto* destination=samples.data()+std::size_t(x-region.x)*columns;
            for(int z=region.y;z<=region.w;++z) {
                const auto [iz,v]=zs[z];const auto i=std::size_t(iz)*n+ix;
                const float a=terrain.heights[i],b=terrain.heights[i+1],c=terrain.heights[i+n],d=terrain.heights[i+n+1];
                const float value=u+v<=1?a+(b-a)*u+(c-a)*v:d+(c-d)*(1-u)+(b-d)*(1-v);
                const float h=(value-offset)/step;if(h < -32767.f||h > 32767.f)return false;
                auto& sample=destination[z-region.y];sample.height=PxI16(int(double(h)+(h<0?-.5:.5)));sample.materialIndex0=0;sample.materialIndex1=0;sample.clearTessFlag();
            }
        }
        return true;
    }
    static bool update(physx::PxShape& shape,const TerrainData& terrain,const TerrainData& previous,glm::vec3 scale,glm::vec3 collisionOffset=glm::vec3(0),std::span<const physx::PxHeightFieldSample> prepared={}) {
        using namespace physx;
        if(terrain.visibleBounds!=glm::vec4(-.5f,-.5f,.5f,.5f))return false;
        const int n=terrain.resolution;
        if(n!=previous.resolution||shape.getGeometry().getType()!=PxGeometryType::eHEIGHTFIELD)return false;
        if(n<TerrainMinimumResolution||n>TerrainMaximumResolution||terrain.heights.size()!=std::size_t(n)*n)throw std::invalid_argument("Invalid terrain heightfield.");
        auto geometry=static_cast<const PxHeightFieldGeometry&>(shape.getGeometry());
        auto* field=geometry.heightField;
        if(field->getNbRows()!=PxU32(n)||field->getNbColumns()!=PxU32(n))return false;
        const float step=geometry.heightScale/scale.y,offset=shape.getLocalPose().p.y/scale.y-.5f-collisionOffset.y;
        const bool sameHeights=terrain.heights.sharesStorage(previous.heights);
        if(sameHeights&&terrain.visibleBounds==previous.visibleBounds)return true;
        int minX=n,minZ=n,maxX=-1,maxZ=-1;bool outside=false;
        terrain.heights.forEachDifference(previous.heights,[&](std::size_t i) {
            const int x=int(i%n),z=int(i/n);const float h=terrain.heights[i];
            if(!std::isfinite(h)||std::abs(h)>10000)throw std::invalid_argument("Invalid terrain height.");
            minX=std::min(minX,x);maxX=std::max(maxX,x);minZ=std::min(minZ,z);maxZ=std::max(maxZ,z);
            const float sample=(h-offset)/step;outside|=sample < -32767.f||sample > 32767.f;
        });
        if(outside)return false;
        const bool sameBounds=terrain.visibleBounds==previous.visibleBounds;
        if(maxX<0&&sameBounds)return true;
        if(terrain.visibleBounds!=glm::vec4(-.5f,-.5f,.5f,.5f)||terrain.visibleBounds!=previous.visibleBounds) {
            geometry.rowScale=scale.x*(terrain.visibleBounds.z-terrain.visibleBounds.x)/(n-1);geometry.columnScale=scale.z*(terrain.visibleBounds.w-terrain.visibleBounds.y)/(n-1);
            if(!geometry.isValid())return false;
            glm::ivec4 region{0,0,n-1,n-1};
            if(sameBounds) {
                const auto low=glm::vec2(terrain.visibleBounds),width=glm::vec2(terrain.visibleBounds.z,terrain.visibleBounds.w)-low;
                const auto first=((glm::vec2(minX-1,minZ-1)/float(n-1)-.5f-low)/width)*float(n-1);
                const auto last=((glm::vec2(maxX+1,maxZ+1)/float(n-1)-.5f-low)/width)*float(n-1);
                if(last.x<0||last.y<0||first.x>n-1||first.y>n-1)return true;
                region={glm::ivec2(glm::floor(glm::clamp(first,glm::vec2(0),glm::vec2(n-1)))),glm::ivec2(glm::ceil(glm::clamp(last,glm::vec2(0),glm::vec2(n-1))))};
            }
            std::vector<PxHeightFieldSample> samples;
            if(prepared.empty()){if(!resample(terrain,step,offset,samples,region))return false;prepared=samples;}
            const int rows=region.z-region.x+1,columns=region.w-region.y+1;
            if(prepared.size()!=std::size_t(rows)*columns)return false;
            auto* actor=shape.getActor();auto* scene=actor?actor->getScene():nullptr;
            const auto before=actor?actor->getWorldBounds(1.f):PxBounds3::empty();
            PxHeightFieldDesc desc;desc.nbRows=PxU32(rows);desc.nbColumns=PxU32(columns);desc.format=PxHeightFieldFormat::eS16_TM;desc.samples.data=prepared.data();desc.samples.stride=sizeof(PxHeightFieldSample);
            if(!field->modifySamples(region.y,region.x,desc,false))throw std::runtime_error("Cannot resize terrain heightfield.");
            auto local=shape.getLocalPose();local.p.x=(terrain.visibleBounds.x+collisionOffset.x)*scale.x;local.p.z=(terrain.visibleBounds.y+collisionOffset.z)*scale.z;
            shape.setLocalPose(local);shape.setGeometry(geometry);
            if(scene) {
                if(!sameBounds){wakeDynamicOverlaps(scene,before);wakeDynamicOverlaps(scene,actor->getWorldBounds(1.f));}
                else {
                    auto bounds=PxBounds3::empty();const auto pose=actor->getGlobalPose();
                    for(int x=region.x;x<=region.z;++x)for(int z=region.y;z<=region.w;++z) {
                        const auto p=glm::mix(glm::vec2(terrain.visibleBounds),glm::vec2(terrain.visibleBounds.z,terrain.visibleBounds.w),glm::vec2(x,z)/float(n-1));
                        for(float h:{previous.sample(p.x,p.y),terrain.sample(p.x,p.y)})bounds.include(pose.transform(PxVec3((p.x+collisionOffset.x)*scale.x,(.5f+h+collisionOffset.y)*scale.y,(p.y+collisionOffset.z)*scale.z)));
                    }
                    wakeDynamicOverlaps(scene,bounds);
                }
            }
            return true;
        }
        if(maxX<0)return true;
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
                for(float h:{previous.heights[i],terrain.heights[i]})bounds.include(pose.transform(PxVec3((float(x)/(n-1)-.5f+collisionOffset.x)*scale.x,(.5f+h+collisionOffset.y)*scale.y,(float(z)/(n-1)-.5f+collisionOffset.z)*scale.z)));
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

    static bool updateTiled(physx::PxRigidActor& actor,const TerrainData& terrain,const TerrainData& previous,glm::vec3 scale,glm::vec3 collisionOffset=glm::vec3(0)) {
        using namespace physx;const int n=terrain.resolution;
        if(terrain.visibleBounds!=glm::vec4(-.5f,-.5f,.5f,.5f))return false;
        if(n!=previous.resolution||n<TerrainMinimumResolution||n>TerrainMaximumResolution||terrain.heights.size()!=std::size_t(n)*n)return false;
        const bool sameBounds=terrain.visibleBounds==previous.visibleBounds;
        if(sameBounds&&terrain.heights.sharesStorage(previous.heights))return true;
        glm::ivec4 dirty(n,n,-1,-1);bool invalid=false;
        terrain.heights.forEachDifference(previous.heights,[&](std::size_t index){const int x=int(index%n),z=int(index/n);const float h=terrain.heights[index];invalid|=!std::isfinite(h)||std::abs(h)>10000;dirty.x=std::min(dirty.x,x);dirty.y=std::min(dirty.y,z);dirty.z=std::max(dirty.z,x);dirty.w=std::max(dirty.w,z);});
        if(invalid)throw std::invalid_argument("Invalid terrain height.");
        if(dirty.z<dirty.x&&sameBounds)return true;
        const auto oldLow=glm::vec2(previous.visibleBounds),oldWidth=glm::vec2(previous.visibleBounds.z,previous.visibleBounds.w)-oldLow;
        const auto low=glm::vec2(terrain.visibleBounds),width=glm::vec2(terrain.visibleBounds.z,terrain.visibleBounds.w)-low;
        if(glm::any(glm::lessThanEqual(oldWidth,glm::vec2(0)))||glm::any(glm::lessThanEqual(width,glm::vec2(0))))return false;
        if(!sameBounds)dirty={0,0,n-1,n-1};
        else if(terrain.visibleBounds!=glm::vec4(-.5f,-.5f,.5f,.5f)){
            const auto first=((glm::vec2(dirty)-1.f)/float(n-1)-.5f-low)/width*float(n-1),last=((glm::vec2(dirty.z,dirty.w)+1.f)/float(n-1)-.5f-low)/width*float(n-1);
            if(last.x<0||last.y<0||first.x>n-1||first.y>n-1)return true;
            dirty={glm::ivec2(glm::floor(glm::clamp(first,glm::vec2(0),glm::vec2(n-1)))),glm::ivec2(glm::ceil(glm::clamp(last,glm::vec2(0),glm::vec2(n-1))))};
        }
        struct Change {PxShape* shape=nullptr;PxHeightFieldGeometry geometry;glm::ivec2 origin{0};glm::ivec4 region{0};float offset=0,step=0;std::vector<PxHeightFieldSample> samples;};
        std::vector<PxShape*> shapes(actor.getNbShapes());actor.getShapes(shapes.data(),PxU32(shapes.size()));std::vector<Change> changes;
        auto wakeBounds=PxBounds3::empty();const auto pose=actor.getGlobalPose();const auto actorBounds=actor.getWorldBounds(1.f);
        for(auto* shape:shapes){
            if(shape->getGeometry().getType()!=PxGeometryType::eHEIGHTFIELD)return false;
            const auto geometry=static_cast<const PxHeightFieldGeometry&>(shape->getGeometry());const auto local=shape->getLocalPose();
            const glm::ivec2 origin=glm::ivec2(glm::round((glm::vec2(local.p.x/scale.x-collisionOffset.x,local.p.z/scale.z-collisionOffset.z)-oldLow)/oldWidth*float(n-1)));
            const glm::ivec2 end=origin+glm::ivec2(geometry.heightField->getNbRows()-1,geometry.heightField->getNbColumns()-1);
            if(glm::any(glm::lessThan(origin,glm::ivec2(0)))||glm::any(glm::greaterThan(end,glm::ivec2(n-1))))return false;
            const auto first=glm::max(origin,glm::ivec2(dirty)),last=glm::min(end,glm::ivec2(dirty.z,dirty.w));if(glm::any(glm::greaterThan(first,last)))continue;
            Change change;change.shape=shape;change.geometry=geometry;change.origin=origin;change.region={first,last};change.step=geometry.heightScale/scale.y;change.offset=local.p.y/scale.y-.5f-collisionOffset.y;
            change.geometry.rowScale=scale.x*width.x/(n-1);change.geometry.columnScale=scale.z*width.y/(n-1);if(!change.geometry.isValid())return false;
            const int rows=last.x-first.x+1,columns=last.y-first.y+1;change.samples.resize(std::size_t(rows)*columns);
            for(int x=first.x;x<=last.x;++x)for(int z=first.y;z<=last.y;++z){
                const auto p=low+width*glm::vec2(x,z)/float(n-1);const float h=terrain.visibleBounds==glm::vec4(-.5f,-.5f,.5f,.5f)?terrain.heights[terrain.index(x,z)]:terrain.sample(p.x,p.y);
                const float value=(h-change.offset)/change.step;if(!std::isfinite(value)||value < -32767.f||value > 32767.f)return false;
                auto& sample=change.samples[std::size_t(x-first.x)*columns+z-first.y];sample.height=PxI16(std::round(value));sample.materialIndex0=sample.materialIndex1=0;sample.clearTessFlag();
                const float before=previous.visibleBounds==glm::vec4(-.5f,-.5f,.5f,.5f)?previous.heights[previous.index(x,z)]:previous.sample(p.x,p.y);
                for(float height:{before,h})wakeBounds.include(pose.transform(PxVec3((p.x+collisionOffset.x)*scale.x,(.5f+height+collisionOffset.y)*scale.y,(p.y+collisionOffset.z)*scale.z)));
            }
            if(sameBounds)for(int x=std::max(0,first.x-1);x<=std::min(n-1,last.x+1);++x)for(int z=std::max(0,first.y-1);z<=std::min(n-1,last.y+1);++z){
                if(x>=first.x&&x<=last.x&&z>=first.y&&z<=last.y)continue;
                const auto p=low+width*glm::vec2(x,z)/float(n-1);
                for(float height:{previous.sample(p.x,p.y),terrain.sample(p.x,p.y)})wakeBounds.include(pose.transform(PxVec3((p.x+collisionOffset.x)*scale.x,(.5f+height+collisionOffset.y)*scale.y,(p.y+collisionOffset.z)*scale.z)));
            }
            changes.push_back(std::move(change));
        }
        for(auto& change:changes){
            const auto first=glm::ivec2(change.region),last=glm::ivec2(change.region.z,change.region.w);PxHeightFieldDesc desc;desc.nbRows=PxU32(last.x-first.x+1);desc.nbColumns=PxU32(last.y-first.y+1);desc.format=PxHeightFieldFormat::eS16_TM;desc.samples.data=change.samples.data();desc.samples.stride=sizeof(PxHeightFieldSample);
            if(!change.geometry.heightField->modifySamples(first.y-change.origin.y,first.x-change.origin.x,desc,false))throw std::runtime_error("Cannot update terrain collision patch.");
            if(!sameBounds){auto local=change.shape->getLocalPose();const auto p=low+width*glm::vec2(change.origin)/float(n-1);local.p.x=(p.x+collisionOffset.x)*scale.x;local.p.z=(p.y+collisionOffset.z)*scale.z;change.shape->setLocalPose(local);}
            change.shape->setGeometry(change.geometry);
        }
        if(auto* scene=actor.getScene()){
            if(!sameBounds){wakeDynamicOverlaps(scene,actorBounds);wakeDynamicOverlaps(scene,actor.getWorldBounds(1.f));}
            else if(!changes.empty()){wakeBounds.fattenFast(.1f);wakeDynamicOverlaps(scene,wakeBounds);}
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
