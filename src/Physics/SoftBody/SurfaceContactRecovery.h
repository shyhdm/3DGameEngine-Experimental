#pragma once
#include "Physics/SoftBody/SurfaceBody.h"
#include <algorithm>
#include <functional>

namespace engine {
// Exceptional post-step recovery for closed surfaces. Native contact solving
// remains active. Never infer penetration from overlapping projections alone.
class SurfaceContactRecovery final {
    using Body=SurfaceBody;
    using V=glm::vec3;
    using Nodes=std::vector<physx::PxVec4>;
    struct Pair {
        unsigned seen=0, age=0, retry=0;
        bool active=false;
        V approach{0};
    };
    std::map<std::pair<Body*,Body*>,Pair> pairs_;
    std::vector<Body*> sweep_,sheets_;
    void sheets(const std::vector<Body*>& bodies){
        sheets_.clear();
        for(auto* b:bodies)if(b->cloth_)sheets_.push_back(b);
        std::sort(sheets_.begin(),sheets_.end(),[](auto* a,auto* b){return a->lo_.x<b->lo_.x;});
        for(size_t i=0;i<sheets_.size();++i)for(size_t j=i+1;j<sheets_.size();++j){
            Body *a=sheets_[i],*b=sheets_[j];
            if(b->lo_.x>=a->hi_.x)break;
            int ma=!a->fixed_&&!a->skip_,mb=!b->fixed_&&!b->skip_;
            if(!ma&&!mb)continue;
            if(a->hi_.y<b->lo_.y||a->lo_.y>b->hi_.y||a->hi_.z<b->lo_.z||a->lo_.z>b->hi_.z)continue;
            if(CudaDiagnostics::trace().skipPairs){++CudaDiagnostics::trace().skipped;continue;}
            auto *xa=a->actor_->getPositionInvMassBufferD(),*xb=b->actor_->getPositionInvMassBufferD();
            auto *va=a->actor_->getVelocityBufferD(),*vb=b->actor_->getVelocityBufferD();
            int na=a->clothSegments+1,nb=b->clothSegments+1;
            void* args[]={&xa,&va,&a->gpu_.metrics,&na,&ma,&xb,&vb,&b->gpu_.metrics,&nb,&mb};
            {
                physx::PxScopedCudaLock lock(*a->cuda_);
                CudaDiagnostics::launch(a->cuda_->getCudaContext(),CudaDiagnostics::Pair,a->gpu_.separate,args,na*na,nb*nb);
            }
            for(auto* body:{a,b})if(!body->fixed_&&!body->skip_){
                body->actor_->markDirty(physx::PxDeformableSurfaceDataFlag::ePOSITION_INVMASS);
                body->actor_->markDirty(physx::PxDeformableSurfaceDataFlag::eVELOCITY);
            }
        }
    }
    unsigned step_=0;

    struct Patch {
        Body& body;
        Nodes x;
        explicit Patch(Body& b):body(b),x(b.read(b.actor_->getPositionInvMassBufferD())){}

        // Return the filled intervals along a line through the current mesh.
        // Duplicate hits at shared edges are a single boundary crossing.
        std::vector<float> crossings(V origin,V axis)const{
            std::vector<float> hits;
            const auto& ids=body.ids_;
            for(size_t k=0;k<ids.size();k+=3){
                const auto p=Body::xyz(x[ids[k]]);
                const auto e=Body::xyz(x[ids[k+1]])-p,f=Body::xyz(x[ids[k+2]])-p;
                const V h=glm::cross(axis,f),s=origin-p,q=glm::cross(s,e);
                const float det=glm::dot(e,h);
                if(std::abs(det)<1.e-9f)continue;
                const float u=glm::dot(s,h)/det,v=glm::dot(axis,q)/det;
                if(u>=-1.e-5f&&v>=-1.e-5f&&u+v<=1.00001f)hits.push_back(glm::dot(f,q)/det);
            }
            std::sort(hits.begin(),hits.end());
            hits.erase(std::unique(hits.begin(),hits.end(),[](float a,float b){return b-a<1.e-5f;}),hits.end());
            if(hits.size()%2)hits.clear();
            return hits;
        }

        // Only move the penetrating cap. Smooth, bounded displacements limit
        // stretching at the rim and preserve tangential velocity.
        void project(V origin,V inward,float plane,float size,float depth){
            if(body.fixed_)return;
            auto velocities=body.read(body.actor_->getVelocityBufferD());
            V lo(1.e30f),hi(-1.e30f);
            bool changed=false;
            const float limit=.022f*size;
            for(size_t i=0;i<x.size();++i){
                auto p=Body::xyz(x[i]);
                const float excess=glm::dot(p-origin,inward)-plane;
                if(x[i].w>0&&excess>0){
                    const float amount=std::min(.4f*excess,limit);
                    p-=inward*amount;
                    auto v=Body::xyz(velocities[i]);
                    const float weight=std::min(1.f,excess/(.04f*size));
                    const float normal=glm::dot(v,inward);
                    const float target=-std::min(.8f,depth*8.f);
                    v-=inward*(weight*std::max(0.f,normal-target));
                    x[i]=physx::PxVec4(p.x,p.y,p.z,x[i].w);
                    velocities[i]=physx::PxVec4(v.x,v.y,v.z,velocities[i].w);
                    changed=true;
                }
                lo=glm::min(lo,p);hi=glm::max(hi,p);
            }
            if(!changed)return;
            {
                physx::PxScopedCudaLock lock(*body.cuda_);
                auto* ctx=body.cuda_->getCudaContext();
                const auto bytes=x.size()*sizeof(x.front());
                if(ctx->memcpyHtoD(reinterpret_cast<CUdeviceptr>(body.actor_->getPositionInvMassBufferD()),x.data(),bytes)||
                   ctx->memcpyHtoD(reinterpret_cast<CUdeviceptr>(body.actor_->getVelocityBufferD()),velocities.data(),bytes))
                    throw std::runtime_error("Surface recovery upload failed");
            }
            body.actor_->markDirty(physx::PxDeformableSurfaceDataFlag::ePOSITION_INVMASS);
            body.actor_->markDirty(physx::PxDeformableSurfaceDataFlag::eVELOCITY);
            body.actor_->setWakeCounter(.4f);
            body.bounds(lo,hi);
        }
    };

    static bool restore(Body& a,Body& b,V axis,float size,bool active){
        Patch first(a),second(b);
        const auto mid=(a.center_+b.center_)*.5f;
        const auto u=glm::normalize(glm::cross(axis,std::abs(axis.y)<.8f?V(0,1,0):V(1,0,0)));
        const auto v=glm::cross(axis,u);
        float depth=0,split=0;
        for(auto offset:{V(0),u,-u,v,-v}){
            const auto origin=mid+offset*(.1f*size);
            const auto left=first.crossings(origin,axis),right=second.crossings(origin,axis);
            for(size_t i=1;i<left.size();i+=2)for(size_t j=1;j<right.size();j+=2){
                const float overlap=std::min(left[i],right[j])-std::max(left[i-1],right[j-1]);
                if(overlap<=depth)continue;
                depth=overlap;
                split=a.fixed_?left[i]:b.fixed_?right[j-1]:(left[i]+right[j-1])*.5f;
            }
        }
        if(depth<size*(active?.001f:.025f))return false;
        first.project(mid,axis,split,size,depth);
        second.project(mid,-axis,-split,size,depth);
        return true;
    }
public:
    void clear(){pairs_.clear();sweep_.clear();sheets_.clear();}
    void update(const std::vector<Body*>& bodies){
        if(bodies.size()<2){clear();return;}
        sheets(bodies);
        ++step_;
        sweep_.clear();
        for(auto* b:bodies)if(!b->sheet_)sweep_.push_back(b);
        std::sort(sweep_.begin(),sweep_.end(),[](auto* a,auto* b){return a->lo_.x<b->lo_.x;});
        for(size_t i=0;i<sweep_.size();++i)for(size_t j=i+1;j<sweep_.size();++j){
            auto* a=sweep_[i];auto* b=sweep_[j];
            if(b->lo_.x>=a->hi_.x)break;
            if(a->fixed_&&b->fixed_)continue;
            if(std::less<Body*>{}(b,a))std::swap(a,b);
            const V overlap=glm::min(a->hi_,b->hi_)-glm::max(a->lo_,b->lo_);
            if(glm::any(glm::lessThanEqual(overlap,V(0))))continue;
            const V size=glm::min(a->hi_-a->lo_,b->hi_-b->lo_);
            const float extent=std::min({size.x,size.y,size.z});
            if(extent<1.e-5f)continue;
            const auto key=std::pair{a,b};
            if(glm::any(glm::lessThan(overlap,size*.12f))&&!pairs_.contains(key))continue;
            auto& state=pairs_[key];
            if(!state.active&&glm::any(glm::lessThan(overlap,size*.12f)))continue;
            const V relative=b->center_-a->center_;
            if(!state.age)state.approach=glm::length(relative)>1.e-5f?glm::normalize(relative):V(1,0,0);
            state.seen=step_;
            if(++state.age<4||step_<state.retry)continue;
            if(!state.active&&glm::dot(relative,state.approach)>extent*.3f)
                state.approach=glm::normalize(relative);
            state.active=restore(*a,*b,state.approach,extent,state.active);
            if(!state.active)state.retry=step_+4;
        }
        std::erase_if(pairs_,[&](const auto& item){return item.second.seen!=step_;});
    }
};
}
