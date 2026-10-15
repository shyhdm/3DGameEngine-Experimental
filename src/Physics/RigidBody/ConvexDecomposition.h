#pragma once
#include <VHACD.h>
#include <glm/glm.hpp>
#include <algorithm>
#include <cmath>
#include <future>
#include <memory>
#include <mutex>
#include <span>
#include <stdexcept>
#include <vector>

namespace engine {
enum class CollisionMode { None,SingleConvex,Decomposition,Primitive,Authored };
struct CollisionSettings {
    CollisionMode mode=CollisionMode::SingleConvex;
    int maxHulls=32,quality=1,maxVertices=64;
    bool operator==(const CollisionSettings&) const=default;
    void validate() const {
        if(static_cast<unsigned>(mode)>4||maxHulls<1||maxHulls>128||quality<0||quality>2||maxVertices<4||maxVertices>255)
            throw std::invalid_argument("Invalid collision generation settings.");
    }
};
// CPU-only decomposition and cache. No PhysX/OpenGL calls from worker threads.
class ConvexDecomposition final {
public:
    using Hulls=std::vector<std::vector<glm::vec3>>;
    using Result=std::shared_ptr<const Hulls>;
    using Job=std::shared_future<Result>;
    static Job request(std::span<const glm::vec3> vertices,std::span<const std::uint32_t> indices,CollisionSettings settings) {
        settings.validate();
        if(vertices.size()<4||indices.empty()||indices.size()%3)throw std::invalid_argument("Collision decomposition requires triangle geometry.");
        for(auto p:vertices)if(!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z))throw std::invalid_argument("Non-finite collision vertex.");
        for(auto i:indices)if(i>=vertices.size())throw std::invalid_argument("Invalid collision index.");
        auto& cache=storage();std::lock_guard lock(cache.mutex);
        for(const auto& entry:cache.entries)if(entry.settings==settings&&entry.vertices.size()==vertices.size()&&entry.indices.size()==indices.size()&&
            std::equal(vertices.begin(),vertices.end(),entry.vertices.begin())&&std::equal(indices.begin(),indices.end(),entry.indices.begin()))return entry.job;
        Entry entry{{vertices.begin(),vertices.end()},{indices.begin(),indices.end()},settings,{}};
        // Serialize CPU workers to prevent rapid edits from saturating every core.
        entry.job=std::async(std::launch::async,[points=entry.vertices,triangles=entry.indices,settings,&cache] {
            std::lock_guard worker(cache.worker);
            struct Release {void operator()(VHACD::IVHACD* value)const{if(value)value->Release();}};
            std::unique_ptr<VHACD::IVHACD,Release> engine(VHACD::CreateVHACD());
            if(!engine)throw std::runtime_error("Cannot create convex decomposer.");
            std::vector<float> positions;positions.reserve(points.size()*3);
            for(auto p:points){positions.push_back(p.x);positions.push_back(p.y);positions.push_back(p.z);}
            VHACD::IVHACD::Parameters parameters;
            const unsigned resolutions[]={100000,300000,1000000};
            const double errors[]={.01,.003,.001};
            parameters.m_resolution=resolutions[settings.quality];parameters.m_concavity=errors[settings.quality];
            parameters.m_maxConvexHulls=settings.maxHulls;parameters.m_maxNumVerticesPerCH=settings.maxVertices;
            parameters.m_oclAcceleration=false;
            if(!engine->Compute(positions.data(),static_cast<uint32_t>(points.size()),triangles.data(),static_cast<uint32_t>(triangles.size()/3),parameters))
                throw std::runtime_error("Convex decomposition failed.");
            auto result=std::make_shared<Hulls>();
            for(uint32_t i=0;i<engine->GetNConvexHulls();++i){
                VHACD::IVHACD::ConvexHull hull;engine->GetConvexHull(i,hull);
                if(hull.m_nPoints<4)continue;
                auto& output=result->emplace_back();output.reserve(hull.m_nPoints);
                for(uint32_t j=0;j<hull.m_nPoints;++j)output.emplace_back(static_cast<float>(hull.m_points[j*3]),static_cast<float>(hull.m_points[j*3+1]),static_cast<float>(hull.m_points[j*3+2]));
            }
            if(result->empty())throw std::runtime_error("Convex decomposition produced no hulls.");
            return Result(result);
        }).share();
        cache.entries.push_back(std::move(entry));return cache.entries.back().job;
    }
    // Instantiation consumes a ready cached result after prefab editing finishes.
    static Result generate(std::span<const glm::vec3> vertices,std::span<const std::uint32_t> indices,CollisionSettings settings) {
        return request(vertices,indices,settings).get();
    }
    static bool ready(const Job& job){return job.valid()&&job.wait_for(std::chrono::seconds(0))==std::future_status::ready;}
private:
    struct Entry {std::vector<glm::vec3> vertices;std::vector<std::uint32_t> indices;CollisionSettings settings;Job job;};
    // Futures finish before the mutexes are destroyed; cache lifetime is independent of physics worlds.
    struct Cache {std::mutex mutex,worker;std::vector<Entry> entries;};
    static Cache& storage(){static Cache cache;return cache;}
};
} // namespace engine
