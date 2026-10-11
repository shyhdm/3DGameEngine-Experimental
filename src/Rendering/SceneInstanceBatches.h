#pragma once
#include "Scene/Object.h"
#include "Rendering/Graphics/Graphics.h"
#include <unordered_map>

namespace engine {
struct SceneMeshDraw {
    const Object* object=nullptr;
    const Mesh* mesh=nullptr;
    glm::mat4 matrix{1};
    const MaterialSettings* settings=nullptr;
    glm::vec3 color{1};
    DrawStyle style;
    std::string_view meshName;
    bool canInstance=false;
    int raySurfaceId=0;std::size_t rayPart=0;
};

// Build pass-local groups after individual visibility tests. Keep stable GPU
// transform storage independently for main and shadow submissions.
class SceneInstanceBatches final {
public:
    void clear(){main_.clear();shadow_.clear();ray_.clear();groups_.clear();candidates_.clear();bounds_.clear();order_.clear();}
    template<class Submit>
    void draw(Graphics& graphics,std::span<const SceneMeshDraw> draws,bool shadow,Submit&& submit,bool rayInputs=false) {
        groups_.clear();candidates_.clear();bounds_.clear();order_.clear();
        for(const auto& draw:draws)bounds_.push_back(draw.mesh->worldBounds(draw.matrix));
        for(std::size_t i=0;i<draws.size();++i) {
            const auto& draw=draws[i];
            auto found=groups_.size();
            if(draw.canInstance) {
                auto& candidates=candidates_[draw.mesh];
                for(const auto index:candidates)if(compatible(draw,draws[groups_[index].first])&&preservesOrder(draws,index,i)){found=index;break;}
                if(found==groups_.size())candidates.push_back(found);
            } else candidates_.clear(); // Preserve order across special render paths.
            order_.push_back(found);
            if(found==groups_.size())groups_.push_back({i,{},{},{}});
            else {
                auto& group=groups_[found];
                if(group.models.empty()) {
                    const auto& first=draws[group.first];
                    group.models.push_back(first.matrix);group.objects.push_back(first.object);
                    if(rayInputs)group.colors.push_back({1,1,1,float(first.raySurfaceId)});
                }
                group.models.push_back(draw.matrix);group.objects.push_back(draw.object);
                if(rayInputs)group.colors.push_back({1,1,1,float(draw.raySurfaceId)});
            }
        }
        auto& cache=rayInputs?ray_:shadow?shadow_:main_;
        std::size_t used=0;
        for(const auto& group:groups_) {
            const auto& first=draws[group.first];
            if(group.models.size()<2){submit(first,nullptr,std::string_view{});continue;}
            if(used==cache.size())cache.emplace_back();
            auto& stored=cache[used++];
            if(stored.models!=group.models||stored.colors!=group.colors) {
                graphics.UploadInstances(stored.gpu,group.models,group.colors);
                stored.models=group.models;stored.colors=group.colors;
            }
            std::string sources;
            std::vector<const Object*> named;
            for(const auto* object:group.objects)if(std::find(named.begin(),named.end(),object)==named.end()) {
                if(!sources.empty())sources+=" | ";
                sources+=object->name;
                named.push_back(object);
            }
            submit(first,&stored.gpu,std::string_view(sources));
        }
        cache.resize(used);
    }
private:
    bool preservesOrder(std::span<const SceneMeshDraw> draws,std::size_t group,std::size_t next)const {
        // Moving a later instance ahead of intersecting, incompatible geometry
        // can change which coplanar surface wins the depth test.
        const auto& bounds=bounds_[next];
        for(std::size_t i=groups_[group].first+1;i<next;++i) {
            if(order_[i]<=group)continue;
            const auto& other=bounds_[i];
            if(glm::all(glm::lessThanEqual(bounds.first,other.second+glm::vec3(.00001f)))&&
               glm::all(glm::lessThanEqual(other.first,bounds.second+glm::vec3(.00001f)))&&
               !compatible(draws[next],draws[i]))return false;
        }
        return true;
    }
    static bool compatible(const SceneMeshDraw& a,const SceneMeshDraw& b) {
        return a.mesh==b.mesh&&a.settings->renderEquivalent(*b.settings)&&a.color==b.color&&
            a.style.textureTiling==b.style.textureTiling&&a.style.specularStrength==b.style.specularStrength&&
            a.style.shininess==b.style.shininess&&a.style.instanceRotation==b.style.instanceRotation&&
            a.style.uniformScaleInstances==b.style.uniformScaleInstances&&
            (glm::determinant(glm::mat3(a.matrix))<0)==(glm::determinant(glm::mat3(b.matrix))<0);
    }
    struct Group {std::size_t first;std::vector<glm::mat4> models;std::vector<const Object*> objects;std::vector<glm::vec4> colors;};
    struct Cached {std::vector<glm::mat4> models;std::vector<glm::vec4> colors;GpuDrawBatch gpu;};
    std::vector<std::pair<glm::vec3,glm::vec3>> bounds_;
    std::vector<std::size_t> order_;
    std::vector<Group> groups_;
    std::unordered_map<const Mesh*,std::vector<std::size_t>> candidates_;
    std::vector<Cached> main_,shadow_,ray_;
};
}
