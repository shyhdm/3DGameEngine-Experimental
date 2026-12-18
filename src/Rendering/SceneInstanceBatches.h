#pragma once
#include "Scene/Object.h"
#include "Diagnostics/RasterDiagnostics.h"
#include "Rendering/Graphics/Graphics.h"
#include <array>
#include <optional>
#include <unordered_map>
#include <map>
#include <set>
#include <tuple>
#include <nlohmann/json.hpp>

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
    InstanceLayout layout=InstanceLayout::Uniform;
};

// Cache pass-local membership after visibility tests. Share transform storage
// between main and shadow submissions with identical ordered membership.
class SceneInstanceBatches final {
    friend class SceneInstanceBatchPlanTest;
public:
    ~SceneInstanceBatches(){clear();}
    void clear(){softPlans_={};soft_.clear();sharedGpu_.reset();sharedMesh_.reset();sharedSources_.clear();sharedOffsets_.clear();preparedMaterials_.clear();sharedPrepared_=false;main_.clear();ray_.clear();instancePlans_={};latestPlans_={};materialRecords_.clear();candidates_.clear();bounds_.clear();order_.clear();}
    // Prepare the scene's full soft vertex storage once before any render pass.
    // Each pass keeps its own index subsets and order/visibility decisions.
    void prepareSoftBodies(std::span<const Object* const> objects){prepareSharedSoft(objects);}
    nlohmann::json softDiagnostics()const {
        using Json=nlohmann::json;Json result;result["revision"]=sharedRevision_;result["sources"]=Json::array();
        std::size_t count=0;
        for(const auto& source:sharedSources_){result["sources"].push_back({{"body",reinterpret_cast<std::uintptr_t>(source.body)},{"offset",count},{"vertices",source.vertices}});count+=source.vertices;}
        result["views"]=Json::array();
        for(const auto& [ids,cache]:soft_)if(cache.mesh)result["views"].push_back({{"objects",ids},{"positionInput",cache.mesh->positionInputState()}});
        if(!sharedMesh_)return result;
        result["expectedPositionBuffer"]=sharedMesh_->gpuPositions();result["positionInput"]=sharedMesh_->positionInputState();
        using Read=void(APIENTRY*)(GLenum,std::ptrdiff_t,std::ptrdiff_t,void*);
        const auto read=reinterpret_cast<Read>(glfwGetProcAddress("glGetBufferSubData"));
        if(read&&count){
            GLint previous=0;glGetIntegerv(0x8F36,&previous);gl::BindBuffer(0x8F36,sharedMesh_->gpuPositions());
            struct Restore{GLint buffer;~Restore(){gl::BindBuffer(0x8F36,buffer);}} restore{previous};
            std::vector<physx::PxVec4> points(count);read(0x8F36,0,static_cast<std::ptrdiff_t>(points.size()*sizeof(points[0])),points.data());
            result["positions"]=Json::array();for(auto v:points)result["positions"].push_back({v.x,v.y,v.z,v.w});
            result["indices"]=Json::array();for(auto index:sharedMesh_->indices())result["indices"].push_back(index);
        }
        return result;
    }

    template<class Submit>
    void draw(Graphics& graphics,std::span<const SceneMeshDraw> draws,bool shadow,Submit&& submit,bool rayInputs=false,bool depthOnly=false) {
        draws=mergeSoft(draws,shadow,rayInputs);
        std::vector<SoftBody*> individuals;
        for(const auto& draw:draws)if(draw.object->softBody&&draw.mesh==&draw.object->softBody->GetMesh())individuals.push_back(draw.object->softBody.get());
        SoftBody::SyncBatch(individuals);
        auto& plan=instancePlan(draws,shadow,rayInputs);
        auto& cache=rayInputs?ray_:main_;
        ++instanceAge_;trimCache(cache);
        for(const auto& group:plan.groups) {
            const auto& first=draws[group.first];
            if(group.members.size()<2){submit(first,nullptr,std::string_view{});continue;}
            auto& stored=cache[group.key];stored.last=instanceAge_;
            modelsScratch_.resize(group.members.size());objectsScratch_.resize(group.members.size());colorsScratch_.clear();
            paramsScratch_.clear();
            for(std::size_t i=0;i<group.members.size();++i){
                const auto& draw=draws[group.members[i]];modelsScratch_[i]=draw.matrix;objectsScratch_[i]=draw.object;
                if(draw.layout!=InstanceLayout::Uniform&&!depthOnly)
                    paramsScratch_.push_back(packInstanceMaterial(draw.layout,*draw.settings,draw.color,draw.style,1.f,rayInputs?draw.raySurfaceId:0));
                else if(rayInputs)colorsScratch_.push_back({1,1,1,float(draw.raySurfaceId)});
            }
            if(stored.models!=modelsScratch_||stored.colors!=colorsScratch_) {
                RasterDiagnostics::Scope diagnosticUpload(RasterDiagnostics::InstanceUpload);
                graphics.UploadInstances(stored.gpu,modelsScratch_,colorsScratch_);++instanceStats_.uploads;
                stored.models=modelsScratch_;stored.colors=colorsScratch_;
            }
            bool renamed=stored.names.size()!=objectsScratch_.size();
            if(!renamed)for(std::size_t i=0;i<objectsScratch_.size();++i)if(stored.names[i]!=objectsScratch_[i]->name){renamed=true;break;}
            if(renamed){
                stored.names.clear();stored.sources.clear();std::set<Object::Id> named;
                for(const auto* object:objectsScratch_){
                    stored.names.push_back(object->name);if(!named.insert(object->id()).second)continue;
                    if(!stored.sources.empty())stored.sources+=" | ";stored.sources+=object->name;
                }
            }
            auto representative=first;
            representative.style.instanceMaterialBuffer=stored.parameters.update(paramsScratch_);
            submit(representative,&stored.gpu,std::string_view(stored.sources));
        }
    }
    // Explicit frame boundary permits one material validation across all passes.
    // Callers without a frame boundary still validate on every draw.
    void beginFrame(){++instanceFrame_;if(materialRecords_.size()>8192)std::erase_if(materialRecords_,[&](const auto& p){return p.second.frame+120<instanceFrame_;});}
    struct InstanceBatchStats {std::uint64_t planBuilds=0,planReuses=0,materialChecks=0,orderTests=0,uploads=0,compatibilityChecks=0;};
    static InstanceBatchStats instanceBatchStats(){return instanceStats_;}
    static void resetInstanceBatchStats(){instanceStats_={};}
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
        SoftGpuBuffer::SyncScope sync;
        ++preparedFrame_;
        auto& sources=sourceScratch_;sources.clear();sources.reserve(objects.size());
        for(const auto* object:objects)if(object->softBody&&object->meshRenderer&&!object->softBody->IsImported()){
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
        const bool eligible=draw.object->softBody&&!draw.object->softBody->IsImported()&&draw.canInstance;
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
            SoftInput input;input.id=draw.object->id();input.mesh=draw.mesh;input.eligible=draw.object->softBody&&!draw.object->softBody->IsImported()&&draw.canInstance;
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
        if(std::none_of(draws.begin(),draws.end(),[](const auto& draw){return draw.object->softBody&&!draw.object->softBody->IsImported()&&draw.canInstance;}))return draws;
        SoftGpuBuffer::SyncScope sync;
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
    static bool compatible(const SceneMeshDraw& a,const SceneMeshDraw& b) {
        ++instanceStats_.compatibilityChecks;
        return sameInstanceState(a,b);
    }
public:
    static bool sameInstanceState(const SceneMeshDraw& a,const SceneMeshDraw& b) {
        if(a.mesh!=b.mesh||a.layout!=b.layout)return false;
        switch(a.layout){
        case InstanceLayout::Surface:
            if(a.settings->surfaceSharedKey()!=b.settings->surfaceSharedKey())return false;
            break;
        case InstanceLayout::Diamond:
            if(a.settings->diamondSharedKey()!=b.settings->diamondSharedKey())return false;
            break;
        default:
            if(a.color!=b.color||!a.settings->renderEquivalent(*b.settings))return false;
        }
        return a.style.textureTiling==b.style.textureTiling&&
            (a.layout==InstanceLayout::Surface||(a.style.specularStrength==b.style.specularStrength&&a.style.shininess==b.style.shininess))&&
            a.style.instanceRotation==b.style.instanceRotation&&a.style.uniformScaleInstances==b.style.uniformScaleInstances&&
            (glm::determinant(glm::mat3(a.matrix))<0)==(glm::determinant(glm::mat3(b.matrix))<0);
    }
private:
    struct InstanceKey {
        std::uintptr_t mesh=0;std::vector<std::pair<Object::Id,std::size_t>> members;
        bool operator<(const InstanceKey& other)const{return std::tie(mesh,members)<std::tie(other.mesh,other.members);}
    };
    struct InstanceInput {
        Object::Id id=0;const Mesh* mesh=nullptr;std::size_t part=0;std::uint64_t material=0;
        glm::vec3 color{1};DrawStyle style;bool eligible=false,negative=false;InstanceLayout layout=InstanceLayout::Uniform;
        bool operator==(const InstanceInput& b)const{
            return id==b.id&&mesh==b.mesh&&part==b.part&&material==b.material&&layout==b.layout&&(layout!=InstanceLayout::Uniform||color==b.color)&&eligible==b.eligible&&negative==b.negative&&
                style.textureTiling==b.style.textureTiling&&(layout==InstanceLayout::Surface||(style.specularStrength==b.style.specularStrength&&style.shininess==b.style.shininess))&&
                style.instanceRotation==b.style.instanceRotation&&style.uniformScaleInstances==b.style.uniformScaleInstances;
        }
    };
    struct InstanceGroup {std::size_t first=0;std::vector<std::size_t> members;InstanceKey key;};
    struct InstanceOrderTest {std::size_t first=0,second=0;bool hit=false;};
    struct InstancePlan {std::vector<InstanceInput> inputs;std::vector<InstanceGroup> groups;std::vector<InstanceOrderTest> tests;std::vector<std::size_t> orderMembers;std::vector<glm::mat4> orderMatrices;std::vector<std::uint64_t> orderGeometry;std::uint64_t last=0;};
    struct MaterialRecord {MaterialSettings value;std::uint64_t token=0,surfaceToken=0,frame=0;};
    std::uint64_t materialToken(const MaterialSettings& settings,InstanceLayout layout){
        auto& record=materialRecords_[&settings];
        if(!instanceFrame_||record.frame!=instanceFrame_||!record.token){
            ++instanceStats_.materialChecks;
            if(!record.token||!record.value.renderEquivalent(settings)){
                if(!record.token||record.value.surfaceSharedKey()!=settings.surfaceSharedKey())record.surfaceToken=++materialToken_;
                record.value=settings;record.token=++materialToken_;
            }
            record.frame=instanceFrame_;
        }
        return layout==InstanceLayout::Surface?record.surfaceToken:record.token;
    }
    bool validOrder(InstancePlan& plan,std::span<const SceneMeshDraw> draws){
        if(plan.tests.empty())return true;
        orderChanged_.assign(draws.size(),false);bool changed=false;
        for(auto index:plan.orderMembers){const bool value=plan.orderMatrices[index]!=draws[index].matrix||plan.orderGeometry[index]!=draws[index].mesh->geometryRevision();orderChanged_[index]=value;changed|=value;}
        if(!changed)return true;
        for(const auto& test:plan.tests)if(orderChanged_[test.first]||orderChanged_[test.second]){++instanceStats_.orderTests;if(overlaps(drawBounds(draws,test.first),drawBounds(draws,test.second))!=test.hit)return false;}
        // Commit only after every affected relation passes; rejected plans keep their own baseline.
        for(auto index:plan.orderMembers)if(orderChanged_[index]){plan.orderMatrices[index]=draws[index].matrix;plan.orderGeometry[index]=draws[index].mesh->geometryRevision();}
        return true;
    }
    bool preservesOrder(InstancePlan& plan,std::span<const SceneMeshDraw> draws,std::size_t group,std::size_t next){
        const auto& stored=plan.groups[group];
        if(next-stored.first==stored.members.size())return true;
        for(std::size_t i=stored.first+1;i<next;++i){
            const auto other=order_[i];if(other<=group)continue;
            // Members of one group already share the full rendering equivalence relation.
            auto& match=compatibilityScratch_[other];
            if(match<0)match=compatible(draws[next],draws[plan.groups[other].first])?1:0;
            if(match)continue;
            const bool hit=overlaps(drawBounds(draws,next),drawBounds(draws,i));
            plan.tests.push_back({next,i,hit});++instanceStats_.orderTests;if(hit)return false;
        }
        return true;
    }
    InstancePlan& instancePlan(std::span<const SceneMeshDraw> draws,bool shadow,bool ray){
        RasterDiagnostics::Scope diagnosticPlan(RasterDiagnostics::InstancePlan);
        inputsScratch_.clear();inputsScratch_.reserve(draws.size());
        bounds_.resize(draws.size());boundsValid_.assign(draws.size(),false);
        for(const auto& draw:draws)inputsScratch_.push_back({draw.object->id(),draw.mesh,draw.rayPart,materialToken(*draw.settings,draw.layout),draw.color,draw.style,draw.canInstance,glm::determinant(glm::mat3(draw.matrix))<0,draw.layout});
        const std::size_t channel=ray?2:shadow?1:0;auto& plans=instancePlans_[channel];
        const auto valid=[&](InstancePlan& plan){return plan.inputs==inputsScratch_&&validOrder(plan,draws);};
        auto* latest=latestPlans_[channel];
        if(latest&&valid(*latest)){latest->last=++planAge_;++instanceStats_.planReuses;return *latest;}
        for(auto& stored:plans)if(stored.get()!=latest&&valid(*stored)){
            latestPlans_[channel]=stored.get();stored->last=++planAge_;++instanceStats_.planReuses;return *stored;
        }
        ++instanceStats_.planBuilds;
        // Different views retain independent plans; bound accumulated combinations.
        if(plans.size()>=16){auto oldest=std::min_element(plans.begin(),plans.end(),[](const auto& a,const auto& b){return a->last<b->last;});plans.erase(oldest);}
        plans.push_back(std::make_unique<InstancePlan>());auto& plan=*plans.back();latestPlans_[channel]=&plan;
        plan.inputs=inputsScratch_;plan.last=++planAge_;candidates_.clear();order_.clear();
        for(std::size_t i=0;i<draws.size();++i){
            compatibilityScratch_.assign(plan.groups.size(),-1);
            const auto& draw=draws[i];auto found=plan.groups.size();
            if(draw.canInstance){
                auto& candidates=candidates_[draw.mesh];
                for(auto index:candidates)if(compatible(draw,draws[plan.groups[index].first])&&preservesOrder(plan,draws,index,i)){found=index;break;}
                if(found==plan.groups.size())candidates.push_back(found);
            }else candidates_.clear();
            order_.push_back(found);
            if(found==plan.groups.size()){plan.groups.emplace_back();plan.groups.back().first=i;}
            plan.groups[found].members.push_back(i);
        }
        orderChanged_.assign(draws.size(),false);plan.orderMatrices.resize(draws.size());plan.orderGeometry.resize(draws.size());
        for(const auto& test:plan.tests){orderChanged_[test.first]=true;orderChanged_[test.second]=true;}
        for(std::size_t index=0;index<draws.size();++index)if(orderChanged_[index]){plan.orderMembers.push_back(index);plan.orderMatrices[index]=draws[index].matrix;plan.orderGeometry[index]=draws[index].mesh->geometryRevision();}
        for(auto& group:plan.groups){group.key.mesh=reinterpret_cast<std::uintptr_t>(draws[group.first].mesh);
            for(auto index:group.members)group.key.members.emplace_back(draws[index].object->id(),draws[index].rayPart);}
        return plan;
    }
    struct Cached {InstanceMaterialBuffer parameters;std::vector<glm::mat4> models;std::vector<glm::vec4> colors;GpuDrawBatch gpu;std::vector<std::string> names;std::string sources;std::uint64_t last=0;};
    template<class Cache>static void trimCache(Cache& cache){
        while(cache.size()>128){auto oldest=std::min_element(cache.begin(),cache.end(),[](const auto& a,const auto& b){return a.second.last<b.second.last;});cache.erase(oldest);}
    }
    inline static InstanceBatchStats instanceStats_{0,0,0,0,0};
    std::array<std::vector<std::unique_ptr<InstancePlan>>,3> instancePlans_;
    std::array<InstancePlan*,3> latestPlans_{};
    std::unordered_map<const MaterialSettings*,MaterialRecord> materialRecords_;
    std::vector<InstanceInput> inputsScratch_;
    std::vector<InstanceMaterialData> paramsScratch_;
    std::vector<glm::mat4> modelsScratch_;std::vector<const Object*> objectsScratch_;std::vector<glm::vec4> colorsScratch_;
    std::uint64_t instanceAge_=0,instanceFrame_=0,materialToken_=0,planAge_=0;
    std::vector<bool> boundsValid_,orderChanged_;
    std::vector<signed char> compatibilityScratch_;
    std::vector<std::pair<glm::vec3,glm::vec3>> bounds_;
    std::vector<std::size_t> order_;
    std::unordered_map<const Mesh*,std::vector<std::size_t>> candidates_;
    std::map<InstanceKey,Cached> main_,ray_;
};
}
