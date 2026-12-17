#pragma once
#include "Scene/Object.h"
#include <map>
#include <set>
#include <limits>

namespace engine {
// Cache render geometry separately from editable source parts and collision bodies.
class StaticModelBatches final {
public:
    struct Group {std::size_t first=0,count=1;std::shared_ptr<const ModelData> mesh;};
    void clear(){entries_.clear();seen_.clear();}
    void beginFrame(){seen_.clear();}
    void endFrame(){std::erase_if(entries_,[&](const auto& entry){return !seen_.contains(entry.first);});}

    const std::vector<Group>* get(const Object& object) {
        // Soft surfaces use live GPU positions, including when their simulation is paused.
        // Baking imported source parts would leave materials and shadows at the rest pose.
        if(object.softBody||(object.assembly&&object.assembly->hasSoft())||!object.meshRenderer||!object.meshRenderer->importedModel)return nullptr;
        const auto& renderer=*object.meshRenderer;
        const auto& source=renderer.importedModel;
        if(source->parts.size()<2)return nullptr;
        const auto* pose=source->animation?renderer.pose():nullptr;
        if(object.assembly) {
            if(!object.body||!object.body->GetActor()->is<physx::PxRigidStatic>())return nullptr;
            object.assembly->sync();
            for(const auto& part:object.assembly->parts())if(!part.body->GetActor()->is<physx::PxRigidStatic>())return nullptr;
            const auto rootMatrix=object.matrix();
            for(const auto& part:source->parts) {
                const auto expected=rootMatrix*part.transform;
                if(!sameTransform(object.assembly->matrix(part.node,expected),expected))return nullptr;
            }
        }
        seen_.insert(object.id());
        auto& entry=entries_[object.id()];
        // Classify in world space, including prefab scale. Rebuild only on tier changes.
        const auto compactFor=[&](const Bounds& box){
            const auto span=box.high-box.low;
            const auto m=glm::mat3(object.matrix());
            return glm::length(m[0])*span.x+glm::length(m[1])*span.y+glm::length(m[2])*span.z<=12.f;
        };
        if(entry.source==source&&entry.compact==compactFor(entry.modelBounds)&&entry.slots==renderer.materialSlots&&entry.surface==renderer.surface)return &entry.groups;
        // Equal prefab instances share the baked mesh resources as well as source geometry.
        for(const auto& [id,cached]:entries_)if(id!=object.id()&&cached.source==source&&cached.compact==compactFor(cached.modelBounds)&&
            cached.slots==renderer.materialSlots&&cached.surface==renderer.surface) {
            entry=cached;return &entry.groups;
        }
        Entry next;next.source=source;next.slots=renderer.materialSlots;next.surface=renderer.surface;
        const auto slot=[&](std::size_t index) {
            const auto& part=source->parts[index];
            return index<renderer.materialSlots.size()?renderer.materialSlots[index]:MaterialSlot{part.material,part.color,renderer.surface};
        };

        if(entry.source==source){next.bounds=entry.bounds;next.modelBounds=entry.modelBounds;}
        else {
            next.bounds.resize(source->parts.size());
            for(std::size_t i=0;i<source->parts.size();++i){
                const auto& part=source->parts[i];
                for(const auto& vertex:part.mesh->vertices)next.bounds[i].include(glm::vec3(part.transform*glm::vec4(vertex.position,1)));
                next.modelBounds.include(next.bounds[i]);
            }
        }
        const auto& bounds=next.bounds;const auto& modelBounds=next.modelBounds;
        // Small props can share geometry across cells. Large buildings retain cell culling.
        next.compact=compactFor(modelBounds);
        const auto extent=modelBounds.high-modelBounds.low;
        const float longest=std::max({extent.x,extent.y,extent.z,.0001f});
        glm::vec3 cellSize=glm::max(extent,glm::vec3(longest*.001f));
        const int axis=extent.x>=extent.y&&extent.x>=extent.z?0:extent.y>=extent.z?1:2;
        cellSize[axis]=longest/3.f;
        struct Bucket {std::vector<std::size_t> parts;MaterialSlot slot;Bounds bounds;glm::ivec3 cell{0};bool eligible=false;};
        std::vector<Bucket> buckets;
        std::size_t runStart=0;
        for(std::size_t i=0;i<source->parts.size();++i) {
            const auto settings=slot(i);
            const auto& material=settings.material;
            // Keep transparent, masked and scattering draws in their original order.
            const bool eligible=(!pose||!pose->animatedParts[i])&&material.alphaMode==0&&material.transmission<=0&&material.volumeScatter<=0;
            const auto center=(bounds[i].low+bounds[i].high)*.5f;
            const glm::ivec3 cell=glm::floor((center-modelBounds.low)/cellSize);
            auto found=buckets.size();
            if(eligible)for(std::size_t j=runStart;j<buckets.size();++j) {
                const auto& bucket=buckets[j];
                if(!bucket.eligible||(!next.compact&&bucket.cell!=cell)||!bucket.slot.renderEquivalent(settings))continue;
                const auto size=glm::max(bucket.bounds.high,bounds[i].high)-glm::min(bucket.bounds.low,bounds[i].low);
                // A batch cannot span the entire building and defeat frustum culling.
                if(!next.compact&&glm::any(glm::greaterThan(size,cellSize)))continue;
                found=j;break;
            }
            if(found==buckets.size())buckets.push_back({{},settings,{},cell,eligible});
            auto& bucket=buckets[found];bucket.parts.push_back(i);bucket.bounds.include(bounds[i]);
            if(!eligible)runStart=buckets.size();
        }
        for(const auto& bucket:buckets) {
            Group group{bucket.parts.front(),bucket.parts.size(),{}};
            if(group.count==1)group.mesh=source->parts[group.first].mesh;
            else if(entry.source==source&&entry.baked.contains(bucket.parts))group.mesh=entry.baked.at(bucket.parts);
            else {
                auto combined=std::make_shared<ModelData>();
                for(const auto index:bucket.parts)append(*combined,source->parts[index]);
                group.mesh=std::move(combined);
            }
            if(group.count>1)next.baked.emplace(bucket.parts,group.mesh);
            next.groups.push_back(std::move(group));
        }
        entry=std::move(next);
        return &entry.groups;
    }
private:
    static bool sameTransform(const glm::mat4& actual,const glm::mat4& expected) {
        // PhysX pose composition introduces float roundoff even when all parts remain at rest.
        // Compare at float precision, scaled per column, rather than requiring identical bits.
        for(int column=0;column<4;++column) {
            const float scale=std::max({1.f,glm::length(actual[column]),glm::length(expected[column])});
            const float tolerance=16.f*std::numeric_limits<float>::epsilon()*scale;
            for(int row=0;row<4;++row)
                if(!std::isfinite(actual[column][row])||!std::isfinite(expected[column][row])||
                    std::abs(actual[column][row]-expected[column][row])>tolerance)return false;
        }
        return true;
    }
    struct Bounds {
        glm::vec3 low{std::numeric_limits<float>::max()},high{std::numeric_limits<float>::lowest()};
        void include(glm::vec3 point){low=glm::min(low,point);high=glm::max(high,point);}
        void include(const Bounds& other){low=glm::min(low,other.low);high=glm::max(high,other.high);}
    };
    static void append(ModelData& combined,const ImportedPart& part) {
        const auto base=static_cast<std::uint32_t>(combined.vertices.size());
        const auto normal=glm::transpose(glm::inverse(glm::mat3(part.transform)));
        const bool mirrored=glm::determinant(glm::mat3(part.transform))<0;
        for(auto vertex:part.mesh->vertices) {
            vertex.position=glm::vec3(part.transform*glm::vec4(vertex.position,1));
            vertex.normal=normal*vertex.normal;
            vertex.tangent=glm::vec4(glm::mat3(part.transform)*glm::vec3(vertex.tangent),vertex.tangent.w*(mirrored?-1.f:1.f));
            combined.vertices.push_back(vertex);
        }
        const auto& indices=part.mesh->indices;
        const auto count=indices.empty()?part.mesh->vertices.size():indices.size();
        for(std::size_t j=0;j<count;j+=3)for(int k=0;k<3;++k) {
            const auto index=j+(mirrored&&k>0?3-k:k);
            combined.indices.push_back(base+static_cast<std::uint32_t>(indices.empty()?index:indices[index]));
        }
    }
    struct Entry {
        std::shared_ptr<const ModelData> source;
        std::vector<MaterialSlot> slots;
        glm::vec2 surface{0};
        bool compact=false;
        std::vector<Group> groups;
        std::vector<Bounds> bounds;Bounds modelBounds;
        std::map<std::vector<std::size_t>,std::shared_ptr<const ModelData>> baked;
    };
    std::map<Object::Id,Entry> entries_;
    std::set<Object::Id> seen_;
};
}

