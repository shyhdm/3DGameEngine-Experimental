#pragma once
#include "Scene/Prefab.h"
#include <array>
#include <cstdint>
#include <limits>

namespace engine {
// Conservative regular packing in the generator's local axes, using complete visual bounds.
class BatchGenerator final {
    struct Bounds {glm::vec3 center{0},extent{0};bool valid=false;};
public:
    struct Layout {
        glm::vec3 size{0},center{0},extent{0};
        std::array<int,3> maximum{},grid{};
        int capacity=0,count=0;
        glm::vec3 offset(int index) const {
            const std::int64_t cells=std::int64_t(grid[0])*grid[1]*grid[2];
            // Spread a partially occupied grid over its whole volume.
            auto cell=(std::int64_t(index)*cells+cells/2)/count;
            glm::vec3 point;
            for(int axis=0;axis<3;++axis){point[axis]=(-.5f+(float(cell%grid[axis])+.5f)/grid[axis])*size[axis]-center[axis];cell/=grid[axis];}
            return point;
        }
    };
    static Layout layout(const Prefab& prefab,glm::vec3 size,int requested) {prefab.validateScale();return packing(prefabBounds(prefab),size,requested);}
    static Layout layout(std::span<const Prefab* const> prefabs,glm::vec3 size,int requested) {
        glm::vec3 low(std::numeric_limits<float>::max()),high(-std::numeric_limits<float>::max());
        for(const auto* prefab:prefabs){if(!prefab)throw std::invalid_argument("Missing generation source");prefab->validateScale();const auto bounds=prefabBounds(*prefab);if(!bounds.valid)return {};low=glm::min(low,bounds.center-bounds.extent*.5f);high=glm::max(high,bounds.center+bounds.extent*.5f);}
        return packing({(low+high)*.5f,high-low,!prefabs.empty()},size,requested);
    }
private:
    static Layout packing(const Bounds& bounds,glm::vec3 size,int requested) {
        Layout result;result.size=size;if(!bounds.valid)return result;
        result.center=bounds.center;result.extent=bounds.extent;
        std::int64_t capacity=1;
        for(int axis=0;axis<3;++axis){
            if(!std::isfinite(size[axis])||size[axis]<=0)return result;
            const double fit=std::floor(double(size[axis])/result.extent[axis]+1e-6);
            result.maximum[axis]=int(std::min(fit,double(std::numeric_limits<int>::max())));
            if(!result.maximum[axis])return result;
            capacity=std::min<std::int64_t>(std::numeric_limits<int>::max(),capacity*result.maximum[axis]);
        }
        result.capacity=int(capacity);result.count=std::clamp(requested,0,result.capacity);result.grid={1,1,1};
        const auto cells=[&]{return std::int64_t(result.grid[0])*result.grid[1]*result.grid[2];};
        while(cells()<result.count){
            int best=-1;double width=-1,next=0;
            for(int a=0;a<3;++a)if(result.grid[a]<result.maximum[a]){const double w=double(size[a])/result.grid[a];if(w>width){next=width;width=w;best=a;}else next=std::max(next,w);}
            if(best<0)break;
            const auto others=cells()/result.grid[best];const auto needed=(result.count+others-1)/others;
            const auto balanced=next>0?std::int64_t(std::ceil(size[best]/next)):needed;
            result.grid[best]=int(std::min<std::int64_t>(result.maximum[best],std::min(needed,std::max<std::int64_t>(result.grid[best]+1,balanced))));
        }
        return result;
    }
private:
    static Bounds prefabBounds(const Prefab& prefab) {
        struct Cache {std::shared_ptr<const ModelData> source;ModelType model=ModelType::Imported;glm::vec3 scale{0};bool ground=false;Bounds bounds;};
        static thread_local Cache cache;
        if(cache.source==prefab.imported&&cache.model==prefab.model&&cache.scale==prefab.initialScale&&cache.ground==prefab.groundSlab)return cache.bounds;
        glm::vec3 low(std::numeric_limits<float>::max()),high(-std::numeric_limits<float>::max());bool any=false;
        const auto mesh=[&](const ModelData& data,const glm::mat4& transform){for(const auto& vertex:data.vertices){const auto p=prefab.initialScale*glm::vec3(transform*glm::vec4(vertex.position,1));for(int a=0;a<3;++a)if(!std::isfinite(p[a]))throw std::runtime_error("Invalid prefab bounds");low=glm::min(low,p);high=glm::max(high,p);any=true;}};
        if(prefab.imported){
            if(prefab.imported->parts.empty())mesh(*prefab.imported,glm::mat4(1));
            else for(const auto& part:prefab.imported->parts)if(part.mesh)mesh(*part.mesh,part.transform);
        } else {auto data=ModelBuilder::Create(prefab.groundSlab?ModelType::Box:prefab.model);mesh(data,glm::mat4(1));}
        Bounds result;if(any){result.center=(low+high)*.5f;result.extent=glm::max(high-low,glm::vec3(.001f));result.valid=true;}
        cache={prefab.imported,prefab.model,prefab.initialScale,prefab.groundSlab,result};return result;
    }
public:
    static int generate(Scene& scene,Object& generator) {
        if(!generator.batchGenerator)throw std::runtime_error("Not a batch generator");
        const auto* prefab=Prefab::find(generator.batchGenerator->prefab);if(!prefab)throw std::runtime_error("预制件不存在");
        const std::array<const Prefab*,1> sources{prefab};return generatePrefabs(scene,generator.transform(),generator.batchGenerator->count,sources);
    }
    static int generatePrefabs(Scene& scene,const Transform& transform,int count,std::span<const Prefab* const> prefabs,const std::function<void(Object&,int)>& onSpawn={}) {
        if(prefabs.empty())throw std::invalid_argument("No generation sources");
        auto* world=scene.editorPhysicsWorld();if(!world)throw std::runtime_error("Scene physics unavailable");
        const auto packing=layout(prefabs,transform.scale,count);if(!packing.count)throw std::runtime_error("生成尺寸不足以容纳预制件");
        std::vector<glm::vec3> centers;for(const auto* prefab:prefabs)centers.push_back(prefabBounds(*prefab).center);
        const auto rotation=glm::quat(glm::radians(transform.rotationDegrees));const auto first=scene.objectCount();
        try {
            for(int i=0;i<packing.count;++i){
                const auto source=std::size_t(i)%prefabs.size();const auto* prefab=prefabs[source];const auto offset=packing.offset(i)+packing.center-centers[source];
                auto& object=scene.addObject(std::make_unique<Object>(prefab->instantiate(*world,transform.position+rotation*offset,glm::vec3(1))));
                auto pose=object.transform();pose.rotationDegrees=transform.rotationDegrees;object.setTransform(pose);prefab->applyPhysics(scene,object);if(onSpawn)onSpawn(object,i);
            }
        }catch(...){while(scene.objectCount()>first)scene.destroyObject(scene.objectAt(scene.objectCount()-1)->id());throw;}
        return packing.count;
    }
};
}
