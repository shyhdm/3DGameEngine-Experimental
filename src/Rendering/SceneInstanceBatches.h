#pragma once
#include "Scene/Object.h"
#include "Rendering/Graphics/Graphics.h"
#include <array>
#include <optional>
#include <unordered_map>
#include <map>
#include <set>
#include <tuple>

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
    ~SceneInstanceBatches(){clear();}
    void clear(){softPlans_={};soft_.clear();sharedGpu_.reset();sharedMesh_.reset();sharedSources_.clear();sharedOffsets_.clear();preparedMaterials_.clear();sharedPrepared_=false;main_.clear();shadow_.clear();ray_.clear();groups_.clear();candidates_.clear();bounds_.clear();order_.clear();}
    // Prepare the scene's full soft vertex storage once before any render pass.
    // Each pass keeps its own index subsets and order/visibility decisions.
    void prepareSoftBodies(std::span<const Object* const> objects){prepareSharedSoft(objects);}
    template<class Submit>
    void draw(Graphics& graphics,std::span<const SceneMeshDraw> draws,bool shadow,Submit&& submit,bool rayInputs=false) {
        draws=mergeSoft(draws,shadow,rayInputs);
        std::vector<SoftBody*> individuals;
        for(const auto& draw:draws)if(draw.object->softBody&&draw.mesh==&draw.object->softBody->GetMesh())individuals.push_back(draw.object->softBody.get());
        SoftBody::SyncBatch(individuals);
        activeGroups_=0;candidates_.clear();bounds_.resize(draws.size());boundsValid_.assign(draws.size(),false);order_.clear();
        for(std::size_t i=0;i<draws.size();++i) {
            const auto& draw=draws[i];
            auto found=activeGroups_;
            if(draw.canInstance) {
                auto& candidates=candidates_[draw.mesh];
                for(const auto index:candidates)if(compatible(draw,draws[groups_[index].first])&&preservesOrder(draws,index,i)){found=index;break;}
                if(found==activeGroups_)candidates.push_back(found);
            } else candidates_.clear(); // Preserve order across special render paths.
            order_.push_back(found);
            if(found==activeGroups_){
                if(activeGroups_==groups_.size())groups_.emplace_back();
                auto& group=groups_[activeGroups_++];group.first=i;group.models.clear();group.objects.clear();group.colors.clear();group.members.clear();
            }
            else {
                auto& group=groups_[found];
                if(group.models.empty()) {
                    const auto& first=draws[group.first];
                    group.models.push_back(first.matrix);group.objects.push_back(first.object);group.members.push_back(group.first);
                    if(rayInputs)group.colors.push_back({1,1,1,float(first.raySurfaceId)});
                }
                group.models.push_back(draw.matrix);group.objects.push_back(draw.object);group.members.push_back(i);
                if(rayInputs)group.colors.push_back({1,1,1,float(draw.raySurfaceId)});
            }
        }
        auto& cache=rayInputs?ray_:shadow?shadow_:main_;
        ++instanceAge_;trimCache(cache);
        for(std::size_t groupIndex=0;groupIndex<activeGroups_;++groupIndex) {
            const auto& group=groups_[groupIndex];
            const auto& first=draws[group.first];
            if(group.models.size()<2){submit(first,nullptr,std::string_view{});continue;}
            instanceKey_.mesh=reinterpret_cast<std::uintptr_t>(first.mesh);instanceKey_.members.clear();
            for(const auto index:group.members)instanceKey_.members.emplace_back(draws[index].object->id(),draws[index].rayPart);
            auto& stored=cache[instanceKey_];stored.last=instanceAge_;
            if(stored.models!=group.models||stored.colors!=group.colors) {
                graphics.UploadInstances(stored.gpu,group.models,group.colors);
                stored.models=group.models;stored.colors=group.colors;
            }
            bool renamed=stored.names.size()!=group.objects.size();
            if(!renamed)for(std::size_t i=0;i<group.objects.size();++i)if(stored.names[i]!=group.objects[i]->name){renamed=true;break;}
            if(renamed){
                stored.names.clear();stored.sources.clear();std::set<Object::Id> named;
                for(const auto* object:group.objects){
                    stored.names.push_back(object->name);if(!named.insert(object->id()).second)continue;
                    if(!stored.sources.empty())stored.sources+=" | ";stored.sources+=object->name;
                }
            }
            submit(first,&stored.gpu,std::string_view(stored.sources));
        }
    }
    struct SoftBatchStats {std::uint64_t draws=0,bodies=0,planBuilds=0,planReuses=0,orderTests=0,sharedUpdates=0,sharedSkips=0;};
    static SoftBatchStats softBatchStats(){return softStats_;}
    static void resetSoftBatchStats(){softStats_={};}
private:
    struct SoftSource {
        const SoftBody* body=nullptr;const Mesh* mesh=nullptr;const physx::PxVec4* positions=nullptr;
        std::size_t vertices=0,indices=0;
        bool operator==(const SoftSource&)const=default;
    };
    struct SoftCached {
        std::unique_ptr<Mesh> mesh;std::unique_ptr<SoftGpuBuffer> gpu;
        std::vector<SoftSource> sources;
        std::vector<std::uint64_t> versions;std::string label;std::uint64_t last=0,sharedRevision=0;
    };
    struct SoftInput {
        Object::Id id=0;const Mesh* mesh=nullptr;bool eligible=false;SoftSource source;
        MaterialSettings material;glm::vec3 color{1};DrawStyle style;
        std::uint64_t materialRevision=0;
    };
    struct SoftGroup {
        std::vector<std::size_t> members;
        std::vector<Object::Id> key;
        std::vector<SoftSource> sources;
        std::vector<SoftGpuBuffer::Region> regions;
    };
    struct SoftOrderTest {std::size_t first,second;bool overlaps;};
    struct SoftPlan {
        bool valid=false;
        std::vector<SoftInput> inputs;
        std::vector<SoftGroup> groups;
        std::vector<int> owner;
        // Revalidate only the spatial decisions that crossed another draw.
        // Both successful crossings and blockers matter when objects move.
        std::vector<SoftOrderTest> orderTests;
    };
    std::array<SoftPlan,2> softPlans_;
    std::map<std::vector<Object::Id>,SoftCached> soft_;
    std::vector<SceneMeshDraw> softDraws_;std::uint64_t softAge_=0;
    inline static SoftBatchStats softStats_{0,0,0,0,0,0,0};
    std::unique_ptr<Mesh> sharedMesh_;
    std::unique_ptr<SoftGpuBuffer> sharedGpu_;
    std::vector<SoftSource> sharedSources_,sourceScratch_;
    std::unordered_map<const SoftBody*,std::size_t> sharedOffsets_;
    std::uint64_t sharedRevision_=0;
    bool sharedPrepared_=false;
    struct PreparedMaterial {MaterialSettings settings;std::uint64_t revision=0,frame=0;};
    std::unordered_map<const Object*,PreparedMaterial> preparedMaterials_;
    std::uint64_t preparedFrame_=0,nextMaterialRevision_=0;
    std::uint64_t preparedMaterialRevision(const SceneMeshDraw& draw)const{
        if(!sharedPrepared_||!draw.object->meshRenderer||draw.settings!=&draw.object->meshRenderer->material)return 0;
        const auto found=preparedMaterials_.find(draw.object);
        return found==preparedMaterials_.end()?0:found->second.revision;
    }
    void prepareSharedSoft(std::span<const Object* const> objects){
        ++preparedFrame_;
        auto& sources=sourceScratch_;sources.clear();sources.reserve(objects.size());
        for(const auto* object:objects)if(object->softBody&&object->meshRenderer){
            auto& material=preparedMaterials_[object];material.frame=preparedFrame_;
            if(!material.revision||!material.settings.renderEquivalent(object->meshRenderer->material)){
                material.settings=object->meshRenderer->material;material.revision=++nextMaterialRevision_;
            }
            auto& body=*object->softBody;body.PrepareFrame();
            sources.push_back({&body,&body.GetMesh(),body.GetGpuRenderPositions(),body.GetRenderVertices().size(),body.GetRenderIndices().size()});
        }
        std::erase_if(preparedMaterials_,[&](const auto& entry){return entry.second.frame!=preparedFrame_;});
        const bool changed=sources!=sharedSources_;
        if(changed){
            // Views borrow the source buffers: destroy every view first.
            soft_.clear();sharedGpu_.reset();sharedMesh_.reset();sharedOffsets_.clear();sharedSources_.swap(sources);
            std::vector<Vertex> vertices;std::vector<std::uint32_t> indices;
            for(const auto& source:sharedSources_){
                const auto base=static_cast<std::uint32_t>(vertices.size());sharedOffsets_.emplace(source.body,base);
                const auto& input=source.body->GetRenderVertices();vertices.insert(vertices.end(),input.begin(),input.end());
                for(auto index:source.body->GetRenderIndices())indices.push_back(base+index);
            }
            if(!vertices.empty()){
                sharedMesh_=std::make_unique<Mesh>(vertices,indices);
                sharedGpu_=std::make_unique<SoftGpuBuffer>(sharedSources_.front().body->GetCuda(),*sharedMesh_,vertices,indices);
            }
        }
        sharedPrepared_=true;const auto revision=SoftBody::GlobalRenderRevision();
        if(!changed&&sharedRevision_==revision){++softStats_.sharedSkips;return;}
        if(sharedGpu_){
            std::vector<SoftGpuBuffer::Region> regions;regions.reserve(sharedSources_.size());std::size_t offset=0;
            glm::vec3 low(std::numeric_limits<float>::max()),high=-low;
            for(const auto& source:sharedSources_){
                const auto bytes=source.vertices*sizeof(physx::PxVec4);
                regions.push_back({const_cast<physx::PxVec4*>(source.positions),offset,bytes});offset+=bytes;
                const auto bound=source.body->GetBounds();low=glm::min(low,bound.first);high=glm::max(high,bound.second);
            }
            SoftGpuBuffer::Update update{sharedGpu_.get(),std::move(regions)};SoftGpuBuffer::UpdateBatch(std::span(&update,1));
            sharedMesh_->markGpuGeometry(low,high);++softStats_.sharedUpdates;
        }
        sharedRevision_=revision;
    }
    static bool sameSoftMaterial(const SceneMeshDraw& a,const SceneMeshDraw& b){
        return a.settings->renderEquivalent(*b.settings)&&a.color==b.color&&a.style.textureTiling==b.style.textureTiling&&
            a.style.specularStrength==b.style.specularStrength&&a.style.shininess==b.style.shininess&&a.style.instanceRotation==b.style.instanceRotation;
    }
    static SoftSource softSource(const SceneMeshDraw& draw){
        const auto* body=draw.object->softBody.get();
        return {body,draw.mesh,body->GetGpuRenderPositions(),body->GetRenderVertices().size(),body->GetRenderIndices().size()};
    }
    bool sameSoftInput(const SoftInput& cached,const SceneMeshDraw& draw)const{
        const bool eligible=draw.object->softBody&&draw.canInstance;
        if(cached.id!=draw.object->id()||cached.mesh!=draw.mesh||cached.eligible!=eligible)return false;
        if(!eligible)return true;
        // Keep a value snapshot: editor material settings are mutable in place.
        const auto revision=preparedMaterialRevision(draw);
        const bool sameMaterial=revision&&cached.materialRevision?revision==cached.materialRevision:cached.material.renderEquivalent(*draw.settings);
        return cached.source==softSource(draw)&&sameMaterial&&cached.color==draw.color&&
            cached.style.textureTiling==draw.style.textureTiling&&cached.style.specularStrength==draw.style.specularStrength&&
            cached.style.shininess==draw.style.shininess&&cached.style.instanceRotation==draw.style.instanceRotation;
    }
    using Bounds=std::pair<glm::vec3,glm::vec3>;
    static bool overlaps(const Bounds& a,const Bounds& b){
        return glm::all(glm::lessThanEqual(a.first,b.second+glm::vec3(.00001f)))&&glm::all(glm::lessThanEqual(b.first,a.second+glm::vec3(.00001f)));
    }
    SoftPlan& softPlan(std::span<const SceneMeshDraw> draws,bool shadow){
        auto& plan=softPlans_[shadow?1:0];
        bool valid=plan.valid&&plan.inputs.size()==draws.size();
        if(valid)for(std::size_t i=0;i<draws.size();++i)if(!sameSoftInput(plan.inputs[i],draws[i])){valid=false;break;}
        // Bounds are irrelevant to contiguous compatible soft batches. Compute
        // them lazily only when crossing another draw could change depth order.
        std::vector<std::optional<Bounds>> bounds;
        const auto getBounds=[&](std::size_t index)->const Bounds& {
            if(bounds.empty())bounds.resize(draws.size());
            if(!bounds[index])bounds[index]=draws[index].mesh->worldBounds(draws[index].matrix);
            return *bounds[index];
        };
        if(valid)for(const auto& test:plan.orderTests){
            ++softStats_.orderTests;
            if(overlaps(getBounds(test.first),getBounds(test.second))!=test.overlaps){valid=false;break;}
        }
        if(valid){++softStats_.planReuses;return plan;}
        ++softStats_.planBuilds;plan.valid=false;plan.inputs.clear();plan.groups.clear();plan.orderTests.clear();plan.owner.assign(draws.size(),-1);
        plan.inputs.reserve(draws.size());
        for(const auto& draw:draws){
            SoftInput input;input.id=draw.object->id();input.mesh=draw.mesh;input.eligible=draw.object->softBody&&draw.canInstance;
            if(input.eligible){input.source=softSource(draw);input.material=*draw.settings;input.materialRevision=preparedMaterialRevision(draw);input.color=draw.color;input.style=draw.style;}
            plan.inputs.push_back(std::move(input));
        }
        for(std::size_t i=0;i<draws.size();++i){
            if(!plan.inputs[i].eligible)continue;
            int found=-1;
            for(std::size_t g=0;g<plan.groups.size();++g){
                if(!sameSoftMaterial(draws[i],draws[plan.groups[g].members.front()]))continue;
                bool safe=true;
                for(std::size_t j=plan.groups[g].members.front()+1;j<i;++j)if(plan.owner[j]!=static_cast<int>(g)){
                    const bool hit=overlaps(getBounds(i),getBounds(j));++softStats_.orderTests;
                    plan.orderTests.push_back({i,j,hit});if(hit){safe=false;break;}
                }
                if(safe){found=static_cast<int>(g);break;}
            }
            if(found<0){found=static_cast<int>(plan.groups.size());plan.groups.emplace_back();}
            plan.owner[i]=found;plan.groups[found].members.push_back(i);
        }
        for(auto& group:plan.groups){
            std::size_t offset=0;
            for(const auto index:group.members){
                const auto& source=plan.inputs[index].source;
                group.key.push_back(draws[index].object->id());group.sources.push_back(source);
                const auto bytes=source.vertices*sizeof(physx::PxVec4);
                group.regions.push_back({draws[index].object->softBody->GetGpuRenderPositions(),offset,bytes});offset+=bytes;
            }
        }
        plan.valid=true;return plan;
    }
    std::span<const SceneMeshDraw> mergeSoft(std::span<const SceneMeshDraw> draws,bool shadow,bool rayInputs){
        ++softAge_;trimCache(soft_);
        if(rayInputs)return draws; // Per-object motion/material IDs remain distinct.
        // Rigid-only passes do not need soft plan validation or a draw-list copy.
        if(std::none_of(draws.begin(),draws.end(),[](const auto& draw){return draw.object->softBody&&draw.canInstance;}))return draws;
        const auto& plan=softPlan(draws,shadow);
        softDraws_.clear();softDraws_.reserve(draws.size());std::vector<SoftGpuBuffer::Update> updates;
        for(std::size_t i=0;i<draws.size();++i){
            const int groupIndex=plan.owner[i];
            if(groupIndex<0||(!sharedPrepared_&&plan.groups[groupIndex].members.size()<2)){softDraws_.push_back(draws[i]);continue;}
            const auto& group=plan.groups[groupIndex];if(i!=group.members.front())continue;
            auto& cached=soft_[group.key];cached.last=softAge_;
            // Precision/model changes can preserve object IDs while replacing
            // the surface topology. Never reuse the old adjacency allocation.
            if(cached.sources!=group.sources){cached=SoftCached{};cached.sources=group.sources;cached.last=softAge_;}
            if(sharedPrepared_){
                if(!cached.mesh){
                    std::vector<std::uint32_t> indices;
                    for(auto index:group.members){const auto* body=draws[index].object->softBody.get();const auto base=sharedOffsets_.at(body);for(auto vertex:body->GetRenderIndices())indices.push_back(static_cast<std::uint32_t>(base)+vertex);}
                    cached.mesh=std::make_unique<Mesh>();cached.mesh->setGpuIndexView(*sharedMesh_,indices);cached.label="SoftBatch ("+std::to_string(group.members.size())+")";
                }
                if(cached.sharedRevision!=sharedRevision_){const auto bound=sharedMesh_->worldBounds(glm::mat4(1));cached.mesh->markGpuGeometry(bound.first,bound.second);cached.sharedRevision=sharedRevision_;}
                auto draw=draws[i];draw.mesh=cached.mesh.get();draw.matrix=glm::mat4(1);draw.meshName=cached.label;draw.canInstance=false;softDraws_.push_back(draw);++softStats_.draws;softStats_.bodies+=group.members.size();
                continue;
            }
            if(!cached.mesh){std::vector<Vertex> vertices;std::vector<std::uint32_t> indices;
                for(auto index:group.members){auto& body=*draws[index].object->softBody;const auto base=static_cast<std::uint32_t>(vertices.size());const auto& source=body.GetRenderVertices();vertices.insert(vertices.end(),source.begin(),source.end());for(auto v:body.GetRenderIndices())indices.push_back(base+v);}
                cached.mesh=std::make_unique<Mesh>(vertices,indices);cached.gpu=std::make_unique<SoftGpuBuffer>(draws[i].object->softBody->GetCuda(),*cached.mesh,vertices,indices);cached.label="SoftBatch ("+std::to_string(group.members.size())+")";
            }
            bool changed=cached.versions.size()!=group.members.size();
            if(!changed)for(std::size_t member=0;member<group.members.size();++member)if(cached.versions[member]!=draws[group.members[member]].object->softBody->RenderRevision()){changed=true;break;}
            if(changed){
                glm::vec3 low(std::numeric_limits<float>::max()),high=-low;cached.versions.resize(group.members.size());
                for(std::size_t member=0;member<group.members.size();++member){
                    const auto& draw=draws[group.members[member]];cached.versions[member]=draw.object->softBody->RenderRevision();
                    const auto bound=draw.mesh->worldBounds(draw.matrix);low=glm::min(low,bound.first);high=glm::max(high,bound.second);
                }
                updates.push_back({cached.gpu.get(),group.regions});cached.mesh->markGpuGeometry(low,high);
            }
            auto draw=draws[i];draw.mesh=cached.mesh.get();draw.matrix=glm::mat4(1);draw.meshName=cached.label;draw.canInstance=false;softDraws_.push_back(draw);++softStats_.draws;softStats_.bodies+=group.members.size();
        }
        SoftGpuBuffer::UpdateBatch(updates);return softDraws_;
    }
    const Bounds& drawBounds(std::span<const SceneMeshDraw> draws,std::size_t index){
        if(!boundsValid_[index]){bounds_[index]=draws[index].mesh->worldBounds(draws[index].matrix);boundsValid_[index]=true;}
        return bounds_[index];
    }
    bool preservesOrder(std::span<const SceneMeshDraw> draws,std::size_t group,std::size_t next) {
        // Moving a later instance ahead of intersecting, incompatible geometry
        // can change which coplanar surface wins the depth test.
        const auto& stored=groups_[group];
        const auto count=stored.models.empty()?1:stored.models.size();
        if(next-stored.first==count)return true; // Nothing is crossed in a contiguous run.
        const auto& bounds=drawBounds(draws,next);
        for(std::size_t i=groups_[group].first+1;i<next;++i) {
            if(order_[i]<=group)continue;
            const auto& other=drawBounds(draws,i);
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
    struct Group {std::size_t first=0;std::vector<glm::mat4> models;std::vector<const Object*> objects;std::vector<glm::vec4> colors;std::vector<std::size_t> members;};
    struct Cached {std::vector<glm::mat4> models;std::vector<glm::vec4> colors;GpuDrawBatch gpu;std::vector<std::string> names;std::string sources;std::uint64_t last=0;};
    struct InstanceKey {
        std::uintptr_t mesh=0;std::vector<std::pair<Object::Id,std::size_t>> members;
        bool operator<(const InstanceKey& other)const{return std::tie(mesh,members)<std::tie(other.mesh,other.members);}
    };
    // Visibility changes reuse cached storage. Bound accumulated visibility
    // combinations without evicting a batch after a few off-screen passes.
    template<class Cache>static void trimCache(Cache& cache){
        while(cache.size()>128){auto oldest=std::min_element(cache.begin(),cache.end(),[](const auto& a,const auto& b){return a.second.last<b.second.last;});cache.erase(oldest);}
    }
    InstanceKey instanceKey_;std::size_t activeGroups_=0;std::uint64_t instanceAge_=0;
    std::vector<bool> boundsValid_;
    std::vector<std::pair<glm::vec3,glm::vec3>> bounds_;
    std::vector<std::size_t> order_;
    std::vector<Group> groups_;
    std::unordered_map<const Mesh*,std::vector<std::size_t>> candidates_;
    std::map<InstanceKey,Cached> main_,shadow_,ray_;
};
}
