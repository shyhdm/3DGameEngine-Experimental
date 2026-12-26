#pragma once
#include "Physics/Particle/ParticleManager.h"
#include <algorithm>
#include <vector>

namespace engine::gas {
// Sample velocity at cell centres and deposit the opposite impulse through
// the same Flow trilinear stencil as moving cloth. Samples are spatial, not
// attached to particle indices, which can change after a launcher append.
class FlowParticleFeedback {
    using Grid=particles::GasGrid;
    using Cell=Grid::Cell;
    using V=physx::PxVec3;
    using Node=physx::PxVec4;
    std::vector<Grid::Batch> batches_;
    std::vector<Cell> zones_,wind_,cells_,pending_;
    float h_=.2f,age_=1.f;
    bool tracking_=false,merged_=false;
    static bool less(const Cell& a,const Cell& b){
        auto& x=a.point;auto& y=b.point;
        if(x.x!=y.x)return x.x<y.x;
        if(x.z!=y.z)return x.z<y.z;
        return x.y<y.y;
    }
public:
    size_t submittedCells=0;
    float sampledWind=0,reaction=0;
    bool verify=false;
    unsigned checks=0;
    float maxChange=0;
    void compare(const NvFlowFloat4* before,const NvFlowFloat4* after,size_t count){
        ++checks;
        for(size_t i=0;i<count;++i){
            auto a=before[i],b=after[i];
            if(a.w>0&&b.w>0)
                maxChange=std::max(maxChange,V(a.x-b.x,a.y-b.y,a.z-b.z).magnitude());
        }
    }
    bool tracking()const{return tracking_;}
    void observe(const NvFlowSparseParams& s){
        zones_.clear();
        if(!tracking_||s.levelCount<2)return;
        float spacing=2.f;
        for(unsigned i=0;i<s.layerCount;++i)if(s.layers[i].numLocations)
            spacing=std::min(spacing,s.layers[i].blockSizeWorld.x/(s.levels[1].blockDimLessOne.x+1));
        if(!(spacing>0))return;
        if(h_!=spacing){wind_.clear();h_=spacing;}
        // Mesh bounds include an extra brick. Bin particles only inside
        // allocated layer extents plus the interpolation stencil.
        for(unsigned i=0;i<s.layerCount;++i){
            auto& l=s.layers[i];if(!l.numLocations)continue;
            V block(l.blockSizeWorld.x,l.blockSizeWorld.y,l.blockSizeWorld.z);
            V lo(float(l.locationMin.x),float(l.locationMin.y),float(l.locationMin.z));
            V hi(float(l.locationMax.x),float(l.locationMax.y),float(l.locationMax.z));
            zones_.push_back({Node(lo.multiply(block)-V(h_),0.f),Node((hi+V(1.f)).multiply(block)+V(h_),0.f)});
        }
    }
    void read(const std::vector<Node>& points,const NvFlowFloat4* result,float spacing){
        if(spacing!=h_)return;
        wind_.clear();age_=0;sampledWind=0;
        for(size_t i=0;i<points.size();++i){
            auto q=result[i];Node v(q.x,q.y,q.z,q.w);
            if(q.w>0&&v.isFinite()){
                wind_.push_back({points[i],v});
                sampledWind=std::max(sampledWind,v.getXYZ().magnitudeSquared());
            }
        }
        sampledWind=std::sqrt(sampledWind);
    }
    void step(particles::ParticleManager* manager,float dt){
        tracking_=manager&&manager->count()>0;
        if(!tracking_){verify=false;checks=0;maxChange=0;}
        age_+=dt;
        if(!tracking_||age_>.075f)wind_.clear();
        if(!tracking_||zones_.empty()){submittedCells=0;sampledWind=reaction=0;return;}
        batches_.clear();
        for(auto& b:manager->batches){
            auto* g=b->gpu.get();
            if(!g||!g->Count()||!g->buffer()||!g->simulation())continue;
            auto box=g->simulation()->getWorldBounds(1.f);
            // Pad by the particle extent and predicted travel before culling
            // a whole population. Exact per-path clipping occurs on CUDA.
            if(box.isValid()&&!box.isEmpty())
                box.fattenFast(g->ActiveParticleRadius()+3.f*dt*std::max(100.f,b->pressure.speed));
            if(box.isValid()&&!box.isEmpty()&&std::none_of(zones_.begin(),zones_.end(),[&](auto& z){
                return box.intersects(physx::PxBounds3(z.point.getXYZ(),z.value.getXYZ()));
            }))continue;
            batches_.push_back({g->buffer(),g->ActiveParticleRadius()});
        }
        if(batches_.empty()){submittedCells=0;sampledWind=reaction=0;return;}
        if(!manager->gasGrid)manager->gasGrid=std::make_unique<Grid>(*manager->world->GetCuda());
        manager->gasGrid->solve(batches_,zones_,wind_,h_,dt,cells_);
        batches_.clear();
        if(cells_.empty()){submittedCells=0;sampledWind=reaction=0;}else{
            if(pending_.empty())pending_.swap(cells_);
            else {pending_.insert(pending_.end(),cells_.begin(),cells_.end());merged_=true;}
        }
    }
    float spacing()const{return h_;}
    const auto& pending()const{return pending_;}
    size_t kickCount=0;
    void submitted(){
        submittedCells=pending_.size();reaction=0;
        // Sum of per-particle impulse magnitudes before trilinear deposition.
        for(auto& c:pending_)reaction+=c.value.w;
        pending_.clear();merged_=false;
    }
    void organize(bool pointsOnly){
        // Consecutive substeps can feed one Flow submission. Merge their
        // reactions, then group nearby points into compact BVH leaves.
        kickCount=0;
        if(pending_.empty())return;
        bool hasKick=std::any_of(pending_.begin(),pending_.end(),[](auto& c){return c.value.w>0;});
        if(!hasKick&&!merged_)return;
        if(merged_||!pointsOnly){
            std::sort(pending_.begin(),pending_.end(),less);
            size_t used=0;
            for(auto& c:pending_){
                if(used&&pending_[used-1].point==c.point)pending_[used-1].value+=c.value;
                else pending_[used++]=c;
            }
            pending_.resize(used);
        }
        size_t used=pending_.size();
        // Prediction-only cells need a velocity read but no boundary work.
        // Preserve spatial ordering among entries carrying an impulse.
        for(size_t i=0;i<used;++i)if(pending_[i].value.w>0){
            if(kickCount!=i)std::swap(pending_[i],pending_[kickCount]);
            ++kickCount;
        }
    }
};
}
