#pragma once
#include "Rendering/Mesh.h"
#include <algorithm>
#include <array>
#include <vector>

namespace engine {
// Bounded transient world-space dirty regions. The shader also refreshes remote
// receivers within four frames because visibility changes are not purely local.
class RayProbeUpdates final {
public:
    static constexpr int maxRegions=12,refreshFrames=4;
    struct Region {glm::vec3 low,high;std::size_t slot;int expires;};
    struct Snapshot {const Mesh* mesh;std::uint64_t geometry,pose;glm::mat4 matrix;glm::vec2 classic;};
    void clear(){previous_.clear();regions_.clear();fastUntil_=-1;}
    template<class Entries> bool update(const Entries& entries,int frame,bool sceneChanged){
        std::erase_if(regions_,[&](const Region& region){return region.expires<frame;});
        bool full=previous_.size()!=entries.size(),moved=false;
        std::vector<Snapshot> next;next.reserve(entries.size());
        for(std::size_t i=0;i<entries.size();++i){
            const auto& e=entries[i];Snapshot now{e.mesh,e.mesh->geometryRevision(),e.mesh->poseRevision(),e.matrix,e.classicSurface};
            next.push_back(now);if(i>=previous_.size())continue;
            const auto& old=previous_[i];
            if(old.mesh!=now.mesh||old.geometry!=now.geometry||old.pose!=now.pose||old.classic!=now.classic){full=true;continue;}
            if(old.matrix==now.matrix)continue;
            moved=true;fastUntil_=frame+refreshFrames;
            // Moving an emitter can immediately change illumination everywhere.
            if(e.settings&&(e.settings->unlit||(e.settings->emissiveStrength>0&&glm::any(glm::greaterThan(e.settings->emissiveColor,glm::vec3(0)))))){full=true;continue;}
            const auto a=e.mesh->worldBounds(old.matrix),b=e.mesh->worldBounds(now.matrix);
            glm::vec3 low=glm::min(a.first,b.first),high=glm::max(a.second,b.second);
            const float padding=std::max(.5f,glm::length(high-low)*.5f);
            low-=glm::vec3(padding);high+=glm::vec3(padding);
            auto found=std::find_if(regions_.begin(),regions_.end(),[&](const Region& region){return region.slot==i;});
            if(found!=regions_.end()){found->low=low;found->high=high;found->expires=frame+refreshFrames;}
            else if(regions_.size()<maxRegions)regions_.push_back({low,high,i,frame+refreshFrames});
            else full=true;
        }
        // Unknown changes (e.g. animated material mappings) remain conservative.
        full|=sceneChanged&&!moved;previous_.swap(next);
        if(full){regions_.clear();fastUntil_=frame+refreshFrames;}
        return !full;
    }
    const auto& regions()const{return regions_;}
    bool fastRefresh(int frame)const{return frame<=fastUntil_;}
private:
    std::vector<Snapshot> previous_;
    std::vector<Region> regions_;
    int fastUntil_=-1;
};
}
