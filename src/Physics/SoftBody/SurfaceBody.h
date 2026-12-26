#pragma once
#include <atomic>
#include "Physics/PhysicsWorld/PhysicsWorld.h"
#include "Rendering/Mesh.h"
#include "Physics/SoftBody/SoftGpuBuffer.h"
#include "Physics/SoftBody/SurfaceKernelPtx.h"
#include <array>
#include <map>
#include <numeric>
#include <nlohmann/json.hpp>

namespace engine {
// SI internally. Scales convert to editor units without rounding thin cloth to zero.
struct ClothProperties {
    float density,poisson,friction,thickness,bend,bendDamping,airDrag,airLift;
    float flutter=1.f,cupping=1.f,lateral=1.f;
    bool operator==(const ClothProperties&)const=default;
};
struct ClothField {
    const char *key,*label;
    float ClothProperties::*member;
    float lo,hi,scale,speed;
    bool showInInspector=false,air=false;
};
inline constexpr ClothField clothFields[]={
    {"dynamicFriction","动摩擦系数",&ClothProperties::friction,0,1000,1,.01f,true},
    {"areaDensity","面密度 (g/m²)",&ClothProperties::density,.02f,2.f,1000,1,true},
    {"clothThickness","厚度 (mm)",&ClothProperties::thickness,.0001f,.006f,1000,.01f,true},
    {"poissonRatio","泊松比",&ClothProperties::poisson,0,.49f,1,.005f},
    {"bendRigidity","弯曲刚度 (µN·m)",&ClothProperties::bend,0,.1f,1.e6f,1,true},
    {"bendDamping","弯曲阻尼",&ClothProperties::bendDamping,0,1,1,.001f,true},
    {"airDrag","空气阻力系数",&ClothProperties::airDrag,0,2,1,.01f,true,true},
    {"airLift","升力系数",&ClothProperties::airLift,0,2,1,.01f,true,true},
    {"airFlutter","气流颤振强度",&ClothProperties::flutter,0,2,1,.01f,true,true},
    {"airCupping","兜风强度",&ClothProperties::cupping,0,2,1,.01f,true,true},
    {"airLateral","横向气动力强度",&ClothProperties::lateral,0,2,1,.01f,true,true}
};
struct ClothPreset {
    const char* id;
    const char* label;
    unsigned segments;
    float young,linear,damping,loss;
    ClothProperties properties;
    ClothProperties parameters(const nlohmann::json& config)const{
        auto result=properties;
        for(const auto& f:clothFields)
            result.*f.member=std::clamp(config.value(f.key,properties.*f.member),f.lo,f.hi);
        return result;
    }
};
inline constexpr ClothPreset clothPresets[]={
    {"Silk","丝绸",28,190.f,.32f,.10f,.12f,{.075f,.30f,.32f,.00035f,.000003f,.004f,.86f,.55f}},
    {"Cotton","棉布",24,235.f,.72f,.23f,.24f,{.16f,.31f,.49f,.0008f,.00010f,.014f,.68f,.32f}},
    {"Denim","牛仔布",22,425.f,1.05f,.36f,.32f,{.36f,.28f,.58f,.0014f,.0035f,.026f,.79f,.17f}},
    {"Leather","皮革",20,490.f,1.35f,.48f,.40f,{.64f,.36f,.65f,.0026f,.026f,.042f,.98f,.09f}}
};
static_assert([]{for(auto& p:clothPresets)if(!p.segments||p.segments>40)return false;return true;}());
inline const ClothPreset* clothPreset(const std::string& id){
    for(auto& p:clothPresets)if(id==p.id)return &p;
    return nullptr;
}
// One closed or open simulation triangle mesh. No tetrahedra or volume actor.
class SurfaceBody final {
    friend class SurfaceContactRecovery;
    using V=glm::vec3;
    using U=std::uint32_t;
    using Json=nlohmann::json;
    std::shared_ptr<physics_detail::WorldState> state_;
    physx::PxCudaContextManager* cuda_;
    physics_detail::Owner<physx::PxTriangleMesh> cooked_;
    std::shared_ptr<physx::PxDeformableSurfaceMaterial> material_;
    physics_detail::Owner<physx::PxDeformableSurface> actor_;
    float young_=0,launch_=0;
    struct Gpu {
        physx::PxCudaContextManager* cuda=nullptr;
        CUmodule module=nullptr;
        CUfunction kernel=nullptr,recover=nullptr,settle=nullptr,separate=nullptr;
        CUevent finished=nullptr;
        CUdeviceptr ring=0,metrics=0;
        ~Gpu(){
            if(!cuda)return;
            physx::PxScopedCudaLock lock(*cuda);
            auto* ctx=cuda->getCudaContext();
            if(finished){ctx->eventSynchronize(finished);ctx->eventDestroy(finished);}
            if(ring)ctx->memFree(ring);
            if(metrics)ctx->memFree(metrics);
            if(module)ctx->moduleUnload(module);
        }
    } gpu_;
    std::vector<V> points_,grad_;
    std::array<float,11> last_{};
    unsigned asleep_=0,launches_=0,deferred_=0;
    mutable unsigned diagnosticReads_=0;
    bool queued_=false,skip_=false;
    float restArea_=0;
    std::vector<U> ids_;
    std::vector<Vertex> vertices_;
    std::unique_ptr<Mesh> mesh_;
    std::unique_ptr<SoftGpuBuffer> graphics_;
    glm::mat4 pose_;
    bool sheet_,fixed_=false;
    U clothSegments=0;
    ClothProperties fabric_{};
    const ClothPreset* cloth_=nullptr;
    bool nativeCloth_=false,probeNoLoss_=false,referenceAir_=false;
    static constexpr unsigned clothIterations=8,clothSubsteps=1;
    static constexpr float movingSleepThreshold=.18f,settledSleepThreshold=.55f;
    float initial_=0;
    unsigned ticks_=0;
    // Use the world bounds already maintained by PhysX. Require sustained
    // low motion before fading the final contact oscillations.
    static constexpr unsigned settleDelay=16,settleDuration=52;
    unsigned quietSteps_=0,lastSleepTick_=0;
    physx::PxBounds3 quietBounds_{};
    float clothFade(){
        const auto box=actor_->getWorldBounds(1.f);
        if(!quietSteps_||
           (box.minimum-quietBounds_.minimum).magnitudeSquared()>.025f*.025f||
           (box.maximum-quietBounds_.maximum).magnitudeSquared()>.025f*.025f){
            quietBounds_=box;
            quietSteps_=1;
        }else ++quietSteps_;
        if(quietSteps_%12==0)quietBounds_=box;
        const float t=std::clamp((float(quietSteps_)-settleDelay)/settleDuration,0.f,1.f);
        return t*t*(3.f-2.f*t);
    }
    int squeeze_=0;
    struct Drag {
        int anchor=-1;
        V offset{},target{};
        float depth=0,radius=0,strength=0,damping=0;
    } drag_;
    V center_{},lo_{},hi_{};
    std::vector<float> invMass_;
    unsigned pickReads_=0;
    using Node=physx::PxVec4;
    static V xyz(const Node& p){return {p.x,p.y,p.z};}
    std::vector<Node> read(Node* source)const{
        std::vector<Node> result(points_.size());
        physx::PxScopedCudaLock lock(*cuda_);
        auto* ctx=cuda_->getCudaContext();
        CudaDiagnostics::check(ctx->memcpyDtoH(result.data(),reinterpret_cast<CUdeviceptr>(source),result.size()*sizeof(Node)).value,"cuMemcpyDtoH Surface vertex read failed");
        return result;
    }
    void bounds(V lo,V hi){
        lo_=lo;hi_=hi;center_=(lo+hi)*.5f;
        if(mesh_)mesh_->markGpuGeometry(lo,hi);
    }
    bool candidate(V origin,V ray,float farT)const{
        float nearT=0;
        for(int i=0;i<3;++i){
            const float a=lo_[i]-.002f-origin[i],b=hi_[i]+.002f-origin[i];
            if(std::abs(ray[i])<1e-7f){if(a>0||b<0)return false;continue;}
            nearT=std::max(nearT,std::min(a/ray[i],b/ray[i]));
            farT=std::min(farT,std::max(a/ray[i],b/ray[i]));
            if(nearT>farT)return false;
        }
        return true;
    }
public:
    struct Hit {int anchor=-1;V offset{};float depth=0;};
    V center()const{return center_;}
    std::pair<V,V> placementBounds()const{return {lo_,hi_};}
    unsigned steps()const{return ticks_;}
    bool dragging()const{return drag_.anchor>=0;}
    // Only read back a candidate on an explicit pick. GPU vertices are world-space.
    bool raycast(V origin,V ray,float& distance,V& normal,Hit* result=nullptr){
        if(!candidate(origin,ray,distance))return false;
        const auto x=read(actor_->getPositionInvMassBufferD());++pickReads_;
        bool found=false;
        for(size_t k=0;k<ids_.size();k+=3){
            const V a=xyz(x[ids_[k]]),b=xyz(x[ids_[k+1]]),c=xyz(x[ids_[k+2]]);
            const V e=b-a,f=c-a,h=glm::cross(ray,f),s=origin-a,q=glm::cross(s,e);
            const float det=glm::dot(e,h);
            if(std::abs(det)<1.e-9f)continue;
            const float u=glm::dot(s,h)/det,v=glm::dot(ray,q)/det,t=glm::dot(f,q)/det;
            if(u<-.00001f||v<-.00001f||u+v>1.00001f||t<0||t>=distance)continue;
            found=true;distance=t;normal=glm::normalize(glm::cross(e,f));
            if(glm::dot(normal,ray)>0)normal=-normal;
            if(result){
                *result={};float nearest=std::numeric_limits<float>::max();
                for(int j=0;j<3;++j){
                    const auto index=ids_[k+j];if(x[index].w<=0)continue;
                    const V delta=xyz(x[index])-(origin+t*ray);
                    const float d=glm::dot(delta,delta);
                    if(d<nearest){nearest=d;*result={int(index),delta,t};}
                }
            }
        }
        return found;
    }
    void beginDrag(Hit hit,V origin,V direction,float strength,float damping,float limit){
        if(fixed_||hit.anchor<0||limit<=0||strength<=0)return;
        const float radius=std::max(.025f,std::sqrt(restArea_)*(sheet_?.24f:.23f));
        drag_={hit.anchor,hit.offset,{},hit.depth,radius,
            std::clamp(strength,0.f,2000.f),std::clamp(damping,0.f,200.f)};
        if(cloth_){
            // Match the CUDA spring's squared falloff in rest space. A grip
            // near a corner needs a wider patch to support the same load.
            constexpr float fraction=.12f;
            float low=0,high=0;
            const V anchor=points_[hit.anchor];
            for(const auto& p:points_)high=std::max(high,glm::distance(p,anchor));
            high*=2.f;
            for(int pass=0;pass<10;++pass){
                const float r=(low+high)*.5f;
                float mass=0;
                for(size_t i=0;i<points_.size();++i){
                    const V d=points_[i]-anchor;
                    const float w=std::max(0.f,1.f-glm::dot(d,d)/(r*r));
                    mass+=w*w/invMass_[i];
                }
                if(mass<fabric_.density*restArea_*fraction)low=r;else high=r;
            }
            drag_.radius=high;
            drag_.strength/=fraction;
            drag_.damping/=std::sqrt(fraction);
            maxDelta_=limit/60.f;
        }else maxDelta_=std::min(1.8f,limit/60.f);
        moveDrag(origin,direction);
        centerOffset_=center_-drag_.target;
        actor_->setWakeCounter(.4f);
    }
    void moveDrag(V origin,V direction){drag_.target=origin+direction*drag_.depth+drag_.offset;}
    void endDrag(){if(dragging())quietSteps_=0;drag_.anchor=-1;}
    // Explicit editor changes only. Reuse the actor for rigid edits; a new
    // cooked rest mesh is needed for scale. Carry the deformed pose across.
    void transferFrom(SurfaceBody& old,const glm::mat4& pose){
        // A material-only rebuild must not move the draped mesh back to its authored origin.
        const bool preserveWorld=this!=&old&&cloth_&&old.cloth_&&old.pose_==pose;
        const glm::mat3 linear=glm::mat3(pose)*glm::inverse(glm::mat3(old.pose_));
        const V target=V(pose[3]);
        auto x=old.read(old.actor_->getPositionInvMassBufferD());
        auto v=old.read(old.actor_->getVelocityBufferD());
        // Changing fabric may change topology. Transfer both fields in material UV space.
        if(cloth_&&old.cloth_&&clothSegments!=old.clothSegments){
            auto resample=[&](std::vector<Node>& data){
                std::vector<Node> out(points_.size());
                const U n=old.clothSegments;
                for(U i=0;i<out.size();++i){
                    const auto uv=vertices_[i].texCoord*float(n);
                    const U col=std::min(n-1,U(uv.x)),row=std::min(n-1,U(uv.y));
                    const U k=row*(n+1)+col;
                    auto line=[&](U j){return glm::mix(xyz(data[j]),xyz(data[j+1]),uv.x-col);};
                    const V point=glm::mix(line(k),line(k+n+1),uv.y-row);
                    out[i]=Node(point.x,point.y,point.z,0.f);
                }
                data.swap(out);
            };
            resample(x);resample(v);
        }
        V low(std::numeric_limits<float>::max()),high=-low;
        for(size_t i=0;i<x.size();++i){
            V p=preserveWorld?xyz(x[i]):linear*(xyz(x[i])-old.center_);
            low=glm::min(low,p);high=glm::max(high,p);
            const V speed=fixed_?V(0):(preserveWorld?xyz(v[i]):linear*xyz(v[i]));
            x[i]=Node(p.x,p.y,p.z,fixed_?0.f:invMass_[i]);
            v[i]=Node(speed.x,speed.y,speed.z,fixed_?0.f:invMass_[i]);
        }
        const V delta=preserveWorld?V(0):target-(low+high)*.5f;
        for(auto& p:x){p.x+=delta.x;p.y+=delta.y;p.z+=delta.z;}
        {
            physx::PxScopedCudaLock lock(*cuda_);
            auto* ctx=cuda_->getCudaContext();
            const auto bytes=x.size()*sizeof(Node);
            CudaDiagnostics::check(ctx->memcpyHtoD(reinterpret_cast<CUdeviceptr>(actor_->getPositionInvMassBufferD()),x.data(),bytes).value,"cuMemcpyHtoD Surface edit upload failed");
            CudaDiagnostics::check(ctx->memcpyHtoD(reinterpret_cast<CUdeviceptr>(actor_->getVelocityBufferD()),v.data(),bytes).value,"cuMemcpyHtoD Surface edit upload failed");
        }
        pose_=pose;queued_=skip_=false;endDrag();
        actor_->markDirty(physx::PxDeformableSurfaceDataFlag::ePOSITION_INVMASS);
        actor_->markDirty(physx::PxDeformableSurfaceDataFlag::eVELOCITY);
        actor_->setWakeCounter(.4f);
        ensureMesh();bounds(low+delta,high+delta);
        std::vector<SoftGpuBuffer::Update> updates{{graphics_.get(),{{actor_->getPositionInvMassBufferD(),0,x.size()*sizeof(Node)}}}};
        SoftGpuBuffer::UpdateBatch(updates);
    }
    bool sameSize(const glm::mat4& pose)const{
        for(int i=0;i<3;++i)if(std::abs(glm::length(V(pose[i]))-glm::length(V(pose_[i])))>1.e-5f)return false;
        return glm::determinant(glm::mat3(pose))*glm::determinant(glm::mat3(pose_))>0;
    }
    const ClothPreset* cloth()const{return cloth_;}
    const ClothProperties& fabric()const{return fabric_;}
    float dynamicFriction()const{return material_->getDynamicFriction();}
    bool sheet()const{return sheet_;}
private:
    V centerOffset_{0};
    float maxDelta_=1.8f;
    void geometry(){
        if(sheet_){
            const U n=cloth_?clothSegments:12u;
            for(U j=0;j<=n;++j)for(U i=0;i<=n;++i){
                const float u=float(i)/n-.5f,v=float(j)/n-.5f;
                points_.push_back(cloth_?V(u,0,v):V(u,-v,0));
                if(i<n&&j<n){
                    const U a=j*(n+1)+i,b=a+n+1;
                    // Alternating diagonals avoid a preferred fold direction.
                    if(cloth_&&((i+j)&1))ids_.insert(ids_.end(),{a,b,b+1,a,b+1,a+1});
                    else ids_.insert(ids_.end(),{a,b,a+1,b,b+1,a+1});
                }
            }
        }else{
            points_={{1,0,0},{0,1,0},{-1,0,0},{0,-1,0},{0,0,1},{0,0,-1}};
            for(U i=0;i<4;++i)ids_.insert(ids_.end(),{i,(i+1)%4,4u,(i+1)%4,i,5u});
            for(int level=0;level<3;++level){
                std::map<std::pair<U,U>,U> edges;
                auto mid=[&](U a,U b){
                    const auto key=std::minmax(a,b);
                    auto [it,fresh]=edges.try_emplace(key,static_cast<U>(points_.size()));
                    if(fresh)points_.push_back(glm::normalize(points_[a]+points_[b]));
                    return it->second;
                };
                auto old=std::move(ids_);ids_.clear();
                for(size_t k=0;k<old.size();k+=3){
                    U a=old[k],b=old[k+1],c=old[k+2],d=mid(a,b),e=mid(b,c),f=mid(c,a);
                    ids_.insert(ids_.end(),{a,d,f,d,b,e,f,e,c,d,e,f});
                }
            }
            for(auto& p:points_)p*=.5f;
        }
        if(glm::determinant(glm::mat3(pose_))<0)
            for(size_t k=0;k<ids_.size();k+=3)std::swap(ids_[k],ids_[k+1]);
        for(auto& p:points_)p=V(pose_*glm::vec4(p,1));
        vertices_.resize(points_.size());grad_.resize(points_.size());
    }
    void restGeometry(){
        const V center=std::accumulate(points_.begin(),points_.end(),V(0))/float(points_.size());
        std::fill(grad_.begin(),grad_.end(),V(0));
        for(size_t k=0;k<ids_.size();k+=3){
            U a=ids_[k],b=ids_[k+1],c=ids_[k+2];
            V normal=glm::cross(points_[b]-points_[a],points_[c]-points_[a]);
            restArea_+=glm::length(normal)*.5f;
            initial_+=glm::dot(points_[a]-center,normal)/6.f;
            grad_[a]+=normal;grad_[b]+=normal;grad_[c]+=normal;
        }
        for(size_t i=0;i<points_.size();++i){
            if(cloth_)vertices_[i].texCoord={float(i%(clothSegments+1))/clothSegments,float(i/(clothSegments+1))/clothSegments};
            vertices_[i].position=points_[i];vertices_[i].normal=glm::normalize(grad_[i]);
        }
    }
public:
    SurfaceBody(PhysicsWorld& world,const glm::mat4& pose,bool sheet,const ClothPreset* cloth=nullptr,const ClothProperties* properties=nullptr)
        :state_(world.state_),cuda_(state_->context->gpuContext()),pose_(pose),sheet_(sheet),cloth_(sheet?cloth:nullptr){
        using namespace physx;
        if(!world.UsesGpu())throw std::runtime_error("表面软体需要 GPU 物理");
        if(cloth_){
            clothSegments=cloth_->segments;
            fabric_=properties?*properties:cloth_->properties;
        }
        geometry();restGeometry();
        V low=points_.front(),high=low;
        for(auto p:points_){low=glm::min(low,p);high=glm::max(high,p);}
        bounds(low,high);
        if(!sheet_&&!(initial_>.00001f))throw std::runtime_error("Invalid closed surface");
        auto& physics=world.GetPhysics();
        PxCookingParams params(physics.getTolerancesScale());
        params.buildGPUData=true;params.midphaseDesc=PxMeshMidPhase::eBVH34;
        params.meshPreprocessParams=PxMeshPreprocessingFlag::eENABLE_VERT_MAPPING;
        PxTriangleMeshDesc desc;
        desc.points.count=U(points_.size());desc.points.data=points_.data();desc.points.stride=sizeof(V);
        desc.triangles.count=U(ids_.size()/3);desc.triangles.data=ids_.data();desc.triangles.stride=3*sizeof(U);
        cooked_.reset(physics_detail::Require(PxCreateTriangleMesh(params,desc,physics.getPhysicsInsertionCallback())));
        if(cooked_->getNbVertices()!=points_.size()||cooked_->getNbTriangles()!=ids_.size()/3)
            throw std::runtime_error("Surface cooking changed topology");
        for(size_t i=0;i<points_.size();++i){
            auto p=cooked_->getVertices()[i];
            if(glm::length(points_[i]-V(p.x,p.y,p.z))>1e-5f)throw std::runtime_error("Surface vertex mapping changed");
        }
        constexpr float thickness=.006f;
        actor_.reset(physics_detail::Require(physics.createDeformableSurface(*cuda_)));
        nativeCloth_=cloth_&&state_->scene->getSolverType()==PxSolverType::eTGS;
        young_=cloth_?cloth_->young:(sheet_?180.f:1.2f);
        auto context=state_->context;
        material_={context->acquireSurface(young_*1000.f),[context](PxDeformableSurfaceMaterial* m){context->freeSurfaces.push_back(m);}};
        // Material slots are pooled. Always reset the sheet-specific values on reuse.
        material_->setElasticityDamping(0.f); // Pooled materials can return from a TGS cloth.
        material_->setPoissons(cloth_?fabric_.poisson:.32f);
        material_->setDynamicFriction(cloth_?fabric_.friction:.3f);
        material_->setThickness(cloth_?fabric_.thickness:.006f);
        // PxgFEMClothUtil multiplies the supplied coefficient by thickness cubed.
        // Presets specify flexural rigidity (N m), independent of the chosen thickness.
        const float t=material_->getThickness();
        material_->setBendingStiffness(cloth_?fabric_.bend/(t*t*t):.00002f);
        material_->setBendingDamping(cloth_?fabric_.bendDamping:0.f);
        PxDeformableSurfaceMaterial* materials[]={material_.get()};
        physics_detail::Owner<PxShape> shape(physics_detail::Require(physics.createShape(PxTriangleMeshGeometry(cooked_.get()),materials,PxU16(1),true,
            PxShapeFlag::eSIMULATION_SHAPE|PxShapeFlag::eSCENE_QUERY_SHAPE|PxShapeFlag::eVISUALIZATION)));
        if(!actor_->attachShape(*shape))throw std::runtime_error("Cannot attach surface");
        // Allow clearance for the chord between neighbouring cloth vertices on curved supports.
        shape->setContactOffset(cloth_?.039f:.018f);
        shape->setRestOffset(cloth_?.022f:thickness);
        actor_->setSolverIterationCounts(nativeCloth_?clothIterations:(sheet_?12:5),1);
        actor_->setNbCollisionSubsteps(nativeCloth_?clothSubsteps:(sheet_?2:1));
        if(cloth_&&state_->clothPairUpdates)
            actor_->setNbCollisionPairUpdatesPerTimestep(state_->clothPairUpdates);
        actor_->setMaxLinearVelocity(12.f);
        actor_->setLinearDamping(0.f); // TGS cloth sets this on first prepare. Other surfaces use advanceSurface.
        actor_->setActorFlag(PxActorFlag::eDISABLE_GRAVITY,!cloth_);
        if(cloth_){
            // Native gravity lets supported cloth sleep without CPU readbacks.
            actor_->setSleepThreshold(nativeCloth_?movingSleepThreshold:settledSleepThreshold);
            actor_->setSettlingThreshold(nativeCloth_?.65f:1.6f);
            actor_->setSettlingDamping(nativeCloth_?12.f:0.f);
        }
        actor_->setDeformableBodyFlag(PxDeformableBodyFlag::eDISABLE_SELF_COLLISION,!cloth_);
        world.GetScene().addActor(*actor_);
        if(!actor_->getScene())throw std::runtime_error("PhysX rejected the surface actor");
        const U n=U(points_.size());
        if(!cloth_&&n>512)throw std::runtime_error("Unsupported surface topology");
        std::vector<PxVec4> x(n),v(n);
        std::vector<std::vector<U>> neighbors(n);
        std::vector<float> weights(n);
        float total=0;
        for(size_t k=0;k<ids_.size();k+=3){
            U a=ids_[k],b=ids_[k+1],c=ids_[k+2];
            const float w=glm::length(glm::cross(points_[b]-points_[a],points_[c]-points_[a]));
            total+=3*w;
            for(int j=0;j<3;++j){
                const U i=ids_[k+j];weights[i]+=w;
                neighbors[i].insert(neighbors[i].end(),{ids_[k+(j+1)%3],ids_[k+(j+2)%3]});
            }
        }
        std::vector<U> csr(n+1);
        for(U i=0;i<n;++i){
            csr[i]=U(csr.size());csr.insert(csr.end(),neighbors[i].begin(),neighbors[i].end());
            auto p=points_[i];
            const float mass=cloth_?fabric_.density*restArea_:.35f;
            float w=sheet_&&!cloth_&&(i==0||i==12)?0.f:total/(mass*weights[i]);
            invMass_.push_back(w);
            x[i]=PxVec4(p.x,p.y,p.z,w);v[i]=PxVec4(0,0,0,w);
        }
        csr[n]=U(csr.size());
        gpu_.cuda=cuda_;
        {
            PxScopedCudaLock lock(*cuda_);
            auto* ctx=cuda_->getCudaContext();
            // Persistent samples plus five float3 and three int arrays for recoverCloth.
            std::vector<float> zero(24+(cloth_?36*n:sheet_?3*n:0));
            CudaDiagnostics::check(ctx->moduleLoadDataEx(&gpu_.module,surfacePtx,0,nullptr,nullptr).value,"moduleLoadDataEx");
            CudaDiagnostics::check(ctx->moduleGetFunction(&gpu_.kernel,gpu_.module,"advanceSurface").value,"moduleGetFunction advanceSurface");
            if(cloth_)CudaDiagnostics::check(ctx->moduleGetFunction(&gpu_.separate,gpu_.module,"separateSheets").value,"moduleGetFunction separateSheets");
            if(cloth_)CudaDiagnostics::check(ctx->moduleGetFunction(&gpu_.recover,gpu_.module,"recoverCloth").value,"moduleGetFunction recoverCloth");
            if(nativeCloth_)CudaDiagnostics::check(ctx->moduleGetFunction(&gpu_.settle,gpu_.module,"settleCloth").value,"moduleGetFunction settleCloth");
            CudaDiagnostics::check(ctx->eventCreate(&gpu_.finished,2u).value,"eventCreate");
            CudaDiagnostics::check(ctx->memAlloc(&gpu_.ring,csr.size()*sizeof(U)).value,"memAlloc");
            CudaDiagnostics::check(ctx->memAlloc(&gpu_.metrics,zero.size()*sizeof(float)).value,"memAlloc");
            CudaDiagnostics::check(ctx->memcpyHtoD(gpu_.ring,csr.data(),csr.size()*sizeof(U)).value,"memcpyHtoD");
            CudaDiagnostics::check(ctx->memcpyHtoD(gpu_.metrics,zero.data(),zero.size()*sizeof(float)).value,"memcpyHtoD");
            CudaDiagnostics::check(ctx->memcpyHtoD(reinterpret_cast<CUdeviceptr>(actor_->getPositionInvMassBufferD()),x.data(),n*sizeof(PxVec4)).value,"memcpyHtoD");
            CudaDiagnostics::check(ctx->memcpyHtoD(reinterpret_cast<CUdeviceptr>(actor_->getRestPositionBufferD()),x.data(),n*sizeof(PxVec4)).value,"memcpyHtoD");
            CudaDiagnostics::check(ctx->memcpyHtoD(reinterpret_cast<CUdeviceptr>(actor_->getVelocityBufferD()),v.data(),n*sizeof(PxVec4)).value,"memcpyHtoD");
        }
        actor_->markDirty(PxDeformableSurfaceDataFlag::eALL);
    }
    bool matches(const glm::mat4& pose,bool sheet)const{return sheet_==sheet&&pose_==pose;}
    float neutralDensity()const{return initial_>0.f?1.204f-.012f*restArea_/initial_:0.f;}
private:
    inline static std::atomic_uint64_t flowSerial_{0};
    const std::uint64_t flowId_=2*(++flowSerial_)+1;
public:
    std::uint64_t flowId()const{return flowId_;}
    auto& flowActor(){return *actor_;}
    const auto& flowFaces()const{return ids_;}
    unsigned flowCount()const{return unsigned(points_.size());}
    float flowDrag()const{return cloth_?fabric_.airDrag:1.f;}
    float flowLift()const{return cloth_?fabric_.airLift:1.f;}
private:
    bool pendingWind_=false, freshReaction_=false;
    CUdeviceptr windBuffer()const{return gpu_.metrics+(24+28*points_.size())*sizeof(float);}
public:
    CUdeviceptr takeReaction(){
        if(!freshReaction_)return 0;
        freshReaction_=false;
        return windBuffer()+points_.size()*sizeof(Node);
    }
    void setWind(const std::vector<Node>* samples){
        pendingWind_=samples&&samples->size()==points_.size()&&!fixed_&&cloth_;
        if(!pendingWind_)return;
        {
            physx::PxScopedCudaLock lock(*cuda_);
            CudaDiagnostics::check(cuda_->getCudaContext()->memcpyHtoD(windBuffer(),samples->data(),samples->size()*sizeof(Node)).value,"cloth air upload");
        }
        if(actor_->isSleeping()){quietSteps_=0;actor_->setWakeCounter(.4f);}
    }
    void wakeFromFlow(){
        quietSteps_=0;skip_=false;
        actor_->markDirty(physx::PxDeformableSurfaceDataFlag::eVELOCITY);
        actor_->setWakeCounter(.4f);
    }
    bool fixed()const{return fixed_;}
    void setFixed(bool value){
        if(value==fixed_)return;
        // Pin the deformed surface in place. Keep the original inverse masses
        // for release, including any permanently anchored sheet vertices.
        auto x=read(actor_->getPositionInvMassBufferD());
        std::vector<Node> v(x.size());
        for(size_t i=0;i<x.size();++i){
            x[i].w=value?0.f:invMass_[i];v[i]=Node(0,0,0,x[i].w);
        }
        {
            physx::PxScopedCudaLock lock(*cuda_);
            auto* ctx=cuda_->getCudaContext();
            const auto bytes=x.size()*sizeof(Node);
            CudaDiagnostics::check(ctx->memcpyHtoD(reinterpret_cast<CUdeviceptr>(actor_->getVelocityBufferD()),v.data(),bytes).value,"cuMemcpyHtoD Surface pin update failed");
            CudaDiagnostics::check(ctx->memcpyHtoD(reinterpret_cast<CUdeviceptr>(actor_->getPositionInvMassBufferD()),x.data(),bytes).value,"cuMemcpyHtoD Surface pin update failed");
        }
        actor_->markDirty(physx::PxDeformableSurfaceDataFlag::ePOSITION_INVMASS);
        actor_->markDirty(physx::PxDeformableSurfaceDataFlag::eVELOCITY);
        pendingWind_=freshReaction_=false;fixed_=value;quietSteps_=0;endDrag();squeeze_=0;queued_=skip_=false;
        actor_->setWakeCounter(.4f);
    }
    void tuneClothForProbe(unsigned iterations,unsigned substeps,bool noLoss){
        if(!nativeCloth_||ticks_)throw std::runtime_error("Expected a fresh TGS cloth");
        actor_->setSolverIterationCounts(iterations,1);
        actor_->setNbCollisionSubsteps(substeps);
        probeNoLoss_=noLoss;
    }
    void launchForProbe(float speed){launch_=speed;}
    void squeeze(){if(!sheet_)squeeze_=8;}
    // Prepare exactly one velocity update ahead. PhysX may only consume it
    // after the completion event. Poll once per frame, never spin or drain.
    void prepare(const Json& config){
        if(queued_)return;
        freshReaction_=false;
        if(fixed_){queued_=skip_=true;return;}
        float damping=std::clamp(config.value("damping",1.4f),0.f,8.f);
        float pressure=std::clamp(config.value("pressure",1.f),0.f,6.f);
        float stiffness=std::clamp(config.value("volume",.85f),0.f,1.f);
        float gasDensity=std::clamp(config.value("gasDensity",1.204f),.01f,5.f);
        float sigma=std::clamp(config.value("tension",.03f),.005f,.09f);
        float linear=std::clamp(config.value("linearDamping",sheet_?.45f:1.2f),0.f,8.f);
        float loss=std::clamp(config.value("collisionLoss",sheet_?0.f:.8f),0.f,1.f);
        float young=std::clamp(config.value("filmStiffness",sheet_?180.f:1.2f),.05f,500.f);
        if(young!=young_){material_->setYoungsModulus(young*1000.f);young_=young;}
        // Buoyancy and added mass already account for the reduced net acceleration.
        auto g=state_->scene->getGravity();
        const std::array<float,11> inputs{damping,pressure,stiffness,sigma,g.x,g.y,g.z,linear,loss,young,gasDensity};
        const bool external=pendingWind_||dragging()||(!cloth_&&!g.isZero());
        const bool changed=inputs!=last_;
        last_=inputs;
        skip_=(!sheet_||cloth_)&&!changed&&!external&&!squeeze_&&actor_->isSleeping();
        queued_=true;
        if(skip_){quietSteps_=0;return;}
        if(!sheet_&&changed){
            actor_->setSleepThreshold(external?.0001f:.05f);
            actor_->setSettlingDamping(external?0.f:10.f);
        }
        if((sheet_&&!cloth_)||changed||squeeze_||(external&&actor_->getWakeCounter()<.05f))actor_->setWakeCounter(.4f);
        if(nativeCloth_){
            if(changed||dragging())quietSteps_=0;
            // PhysX checks the unfiltered contact displacement. Once residual
            // motion has faded, allow small support impulses without keeping
            // the whole island awake. A small timer floor prevents sleeping
            // partway through the release fade. Never shorten the native timer.
            if(!dragging() && quietSteps_<settleDelay+settleDuration &&
               actor_->getWakeCounter()<2.f/60.f)
                actor_->setWakeCounter(2.f/60.f);
            const float threshold=quietSteps_>=settleDelay+settleDuration?
                settledSleepThreshold:movingSleepThreshold;
            if(actor_->getSleepThreshold()!=threshold)actor_->setSleepThreshold(threshold);
            if(changed){
                actor_->setLinearDamping(linear);
                material_->setElasticityDamping(damping);
            }
            // Keep the authored extra impact loss and mouse spring separate
            // from the two damping terms already integrated by PhysX.
            if(probeNoLoss_)loss=0.f;
        }else if(cloth_){
            g=physx::PxVec3(0);
            if(changed||dragging())quietSteps_=0;
            if(quietSteps_<settleDelay+settleDuration)actor_->setWakeCounter(.6f);
        }
        auto* positions=actor_->getPositionInvMassBufferD();
        auto* velocities=actor_->getVelocityBufferD();
        // Pinned frames do not initialize the kernel's running extrema.
        int n=int(points_.size()),tick=int(launches_),sheet=nativeCloth_?3:(cloth_?2:sheet_),squeeze=squeeze_;
        float dt=1.f/60.f;
        auto* rest=actor_->getRestPositionBufferD();
        V goal=drag_.target+centerOffset_;
        int aeroSide=cloth_&&!referenceAir_?int(clothSegments+1):0;
        int hasWind=pendingWind_?1:0;
        freshReaction_=pendingWind_;pendingWind_=false;
        void* args[]={&positions,&velocities,&gpu_.ring,&gpu_.metrics,&n,&tick,&sheet,&squeeze,
            &dt,&initial_,&restArea_,&g.x,&g.y,&g.z,&damping,&pressure,&stiffness,&sigma,&gasDensity,&linear,&loss,&launch_,
            &drag_.anchor,&drag_.target.x,&drag_.target.y,&drag_.target.z,&drag_.radius,&drag_.strength,&drag_.damping,&maxDelta_,&rest,&goal.x,&goal.y,&goal.z,&fabric_.airDrag,&fabric_.airLift,&aeroSide,
            &fabric_.flutter,&fabric_.cupping,&fabric_.lateral,&hasWind};
        physx::PxScopedCudaLock lock(*cuda_);auto* ctx=cuda_->getCudaContext();
        CudaDiagnostics::launch(ctx,CudaDiagnostics::Advance,gpu_.kernel,args,n);
        CudaDiagnostics::check(ctx->eventRecord(gpu_.finished,nullptr).value,"cuEventRecord advanceSurface");
        ++launches_;launch_=0;if(squeeze_)--squeeze_;
    }
    bool ready(){
        if(skip_)return true;
        physx::PxScopedCudaLock lock(*cuda_);
        const auto error=cuda_->getCudaContext()->eventQuery(gpu_.finished).value;
        if(error==600u){++deferred_;return false;} // CUDA_ERROR_NOT_READY
        CudaDiagnostics::check(error,"cuEventQuery advanceSurface");
        return true;
    }
    void finishClothStep(){
        if(!cloth_||fixed_||skip_)return;
        auto* x=actor_->getPositionInvMassBufferD();
        auto* v=actor_->getVelocityBufferD();
        int side=clothSegments+1;
        int sleeping=actor_->isSleeping();
        if(sleeping)lastSleepTick_=ticks_;
        float fade=dragging()?-1.f:clothFade();
        // Fold recovery is expensive. On TGS only a held cloth runs it.
        // Free cloth gets a lightweight final settle after sustained low motion.
        if(nativeCloth_&&!dragging()){
            if(fade<=0.f&&!sleeping)return;
            void* args[]={&x,&v,&gpu_.metrics,&side,&fade,&sleeping};
            physx::PxScopedCudaLock lock(*cuda_);
            CudaDiagnostics::launch(cuda_->getCudaContext(),CudaDiagnostics::Settle,gpu_.settle,args,side*side);
            actor_->markDirty(physx::PxDeformableSurfaceDataFlag::ePOSITION_INVMASS);
            actor_->markDirty(physx::PxDeformableSurfaceDataFlag::eVELOCITY);
            return;
        }
        auto* rest=actor_->getRestPositionBufferD();
        void* args[]={&x,&v,&gpu_.metrics,&side,&fade,&sleeping,&drag_.anchor,&rest};
        physx::PxScopedCudaLock lock(*cuda_);
        CudaDiagnostics::launch(cuda_->getCudaContext(),CudaDiagnostics::Recover,gpu_.recover,args,side*side);
        actor_->markDirty(physx::PxDeformableSurfaceDataFlag::ePOSITION_INVMASS);
        actor_->markDirty(physx::PxDeformableSurfaceDataFlag::eVELOCITY);
    }
    void submit(){
        if(!skip_)actor_->markDirty(physx::PxDeformableSurfaceDataFlag::eVELOCITY);
    }
    template<class Recovery>
    static void finish(const std::vector<SurfaceBody*>& bodies,Recovery& recovery){
        std::vector<SoftGpuBuffer::Update> updates;
        for(auto* b:bodies){
            ++b->ticks_;b->queued_=false;
            if(b->fixed_||(b->skip_&&b->actor_->isSleeping())){++b->asleep_;continue;}
            b->finishClothStep();
            b->ensureMesh();
            const auto bounds=b->actor_->getWorldBounds(1.f);
            auto a=bounds.minimum,z=bounds.maximum;
            b->bounds({a.x,a.y,a.z},{z.x,z.y,z.z});
            updates.push_back({b->graphics_.get(),{{b->actor_->getPositionInvMassBufferD(),0,b->points_.size()*sizeof(physx::PxVec4)}}});
        }
        recovery.update(bodies);
        SoftGpuBuffer::UpdateBatch(updates);
    }
    void ensureMesh(){
        if(graphics_)return;
        if(cloth_&&GpuCompute::supported()){
            const U n=std::max(60u,clothSegments*2);
            std::vector<Vertex> display((n+1)*(n+1));
            std::vector<U> indices;
            indices.reserve(n*n*6);
            for(U y=0;y<=n;++y)for(U x=0;x<=n;++x){
                const U a=y*(n+1)+x,b=a+n+1;
                auto& v=display[a];
                v.texCoord={float(x)/n,float(y)/n};
                v.normal=vertices_[0].normal;
                v.position=V(pose_*glm::vec4(v.texCoord.x-.5f,0,v.texCoord.y-.5f,1));
                if(x<n&&y<n)indices.insert(indices.end(),{a,b,a+1,b,b+1,a+1});
            }
            if(glm::determinant(glm::mat3(pose_))<0)
                for(size_t k=0;k<indices.size();k+=3)std::swap(indices[k],indices[k+1]);
            mesh_=std::make_unique<Mesh>(display,indices);
            graphics_=std::make_unique<SoftGpuBuffer>(*cuda_,*mesh_,display,indices,
                std::span<const SoftVertexBinding>{},points_.size(),clothSegments+1);
            return;
        }
        mesh_=std::make_unique<Mesh>(vertices_,ids_);
        graphics_=std::make_unique<SoftGpuBuffer>(*cuda_,*mesh_,vertices_,ids_);
    }
    const Mesh& mesh(){ensureMesh();return *mesh_;}
    // Probe-only reference, never invoked for normal frames.
    // Independent CPU check only when the live probe requests a snapshot.
    float peakSpeedForProbe()const{
        float peak=0;
        for(const auto& v:read(actor_->getVelocityBufferD()))peak=std::max(peak,glm::length(xyz(v)));
        return peak;
    }
    int pairCrossings(const SurfaceBody& other)const{
        auto x=read(actor_->getPositionInvMassBufferD());
        auto y=other.read(other.actor_->getPositionInvMassBufferD());
        x.insert(x.end(),y.begin(),y.end());
        return clothCrossings(x,&other);
    }
    int clothCrossings(const std::vector<Node>& positions,const SurfaceBody* pair=nullptr)const{
        std::vector<V> x;
        for(const auto& p:positions)x.push_back(xyz(p));
        struct Tri{U i,j,k;V lo,hi;};
        std::vector<Tri> tris;
        const U count=U(points_.size());
        auto append=[&](const std::vector<U>& indices,U off){
            for(size_t t=0;t<indices.size();t+=3){
                const U i=off+indices[t],j=off+indices[t+1],k=off+indices[t+2];
                tris.push_back({i,j,k,glm::min(x[i],glm::min(x[j],x[k])),glm::max(x[i],glm::max(x[j],x[k]))});
            }
        };
        append(ids_,0);
        if(pair)append(pair->ids_,count);
        std::sort(tris.begin(),tris.end(),[](const Tri& a,const Tri& b){return a.lo.x<b.lo.x;});
        auto hits=[&](const Tri& a,const Tri& b){
            const V e=x[b.j]-x[b.i],f=x[b.k]-x[b.i];
            for(auto seg:{std::pair(a.i,a.j),std::pair(a.j,a.k),std::pair(a.k,a.i)}){
                const V p=x[seg.first],r=x[seg.second]-p,h=glm::cross(r,f),s=p-x[b.i],q=glm::cross(s,e);
                const float d=glm::dot(e,h);
                if(std::abs(d)<1e-10f)continue;
                const float u=glm::dot(s,h)/d,v=glm::dot(r,q)/d,t=glm::dot(f,q)/d;
                if(u>1e-4&&v>1e-4&&u+v<.9999&&t>1e-4&&t<.9999)return true;
            }
            return false;
        };
        int n=0;
        for(size_t i=0;i<tris.size();++i){
            const auto& a=tris[i];
            for(size_t j=i+1;j<tris.size();++j){
                const auto& b=tris[j];
                if(b.lo.x>a.hi.x)break;
                if(a.hi.y<b.lo.y||a.hi.z<b.lo.z||b.hi.y<a.lo.y||b.hi.z<a.lo.z)continue;
                if(pair&&((a.i<count)==(b.i<count)))continue;
                bool common=false;
                for(U k:{a.i,a.j,a.k})if(k==b.i||k==b.j||k==b.k)common=true;
                if(!common&&(hits(a,b)||hits(b,a)))n++;
            }
        }
        return n;
    }
    void referenceAirForProbe(bool reference){
        if(!cloth_||ticks_)throw std::runtime_error("Expected fresh cloth");
        referenceAir_=reference;
    }
    // Explicit trajectory probe only. No vertex reads in the timing pass.
    Json flightSample()const{
        auto x=read(actor_->getPositionInvMassBufferD());
        V mean(0),sum(0);
        float low=xyz(x.front()).y,high=low,total=0,inverted=0;
        for(const auto& p:x){
            const V v=xyz(p);
            if(!std::isfinite(v.x+v.y+v.z))throw std::runtime_error("Invalid cloth vertex");
            mean+=v;low=std::min(low,v.y);high=std::max(high,v.y);
        }
        mean/=float(x.size());
        for(size_t k=0;k<ids_.size();k+=3){
            const V a=xyz(x[ids_[k]]);
            const V normal=glm::cross(xyz(x[ids_[k+1]])-a,xyz(x[ids_[k+2]])-a);
            sum+=normal;total+=glm::length(normal);
            if(normal.y<0)inverted+=glm::length(normal);
        }
        total=std::max(total,1.e-8f);
        return {{"tick",ticks_},{"x",mean.x},{"y",mean.y},{"z",mean.z},{"low",low},{"high",high},
                {"normal_spread",1.f-glm::length(sum)/total},{"flipped",inverted/total}};
    }
    Json verifyGeometry(V pivot)const{
        auto x=read(actor_->getPositionInvMassBufferD());
        V low=xyz(x.front()),high=low,mean(0);
        for(const auto& p:x){const auto v=xyz(p);low=glm::min(low,v);high=glm::max(high,v);mean+=v;}
        mean/=float(x.size());
        const auto size=high-low;
        return {{"pivot_error",glm::length(pivot-(low+high)*.5f)},{"mean_offset",glm::length(pivot-mean)},
            {"extent",{size.x,size.y,size.z}},{"low_y",low.y},{"high_y",high.y},{"mean_y",mean.y},{"mean_x",mean.x},
            {"bending",material_->getBendingStiffness()},{"mass",cloth_?fabric_.density*restArea_:.35f},
            {"young_kpa",material_->getYoungsModulus()*.001f},{"ticks",ticks_},
            {"crossings",cloth_?clothCrossings(x):0},{"sleep",actor_->isSleeping()},{"pin_error",sheet_&&!cloth_?std::max(glm::length(xyz(x[0])-points_[0]),glm::length(xyz(x[12])-points_[12])):0.f}};
    }
    Json clothDiagnostics()const{
        float sample[24]{};
        physx::PxScopedCudaLock lock(*cuda_);
        CudaDiagnostics::check(cuda_->getCudaContext()->memcpyDtoH(sample,gpu_.metrics,sizeof(sample)).value,"cuMemcpyDtoH Cloth diagnostics unavailable");
        physx::PxU32 iterations=0,velocityIterations=0;
        actor_->getSolverIterationCounts(iterations,velocityIterations);
        return {{"segments",clothSegments},{"density",fabric_.density},{"air_drag",fabric_.airDrag},{"air_lift",fabric_.airLift},
            {"thickness",material_->getThickness()},{"bend_damping",material_->getBendingDamping()},
            {"air_flutter",fabric_.flutter},{"air_cupping",fabric_.cupping},{"air_lateral",fabric_.lateral},
            {"dynamic_friction",dynamicFriction()},{"iterations",iterations},{"substeps",actor_->getNbCollisionSubsteps()},{"native",nativeCloth_},{"last_active_mm",sample[15]},{"drag_steps",sample[10]},{"frozen_steps",sample[11]},{"grip_peak_mm",sample[12]},
            {"grip_corrections",sample[13]},{"unresolved_steps",sample[14]},{"pair_updates",actor_->getNbCollisionPairUpdatesPerTimestep()},{"tgs",state_->scene->getSolverType()==physx::PxSolverType::eTGS},{"recoveries",sample[22]},{"sleep_steps",asleep_},{"sleep_tick",lastSleepTick_},{"sleep_peak_mm",sample[23]}};
    }
    Json stats()const{
        // Only the live probe requests this aggregate, after sampling.
        std::array<float,22> s{};
        physx::PxScopedCudaLock lock(*cuda_);
        CudaDiagnostics::check(cuda_->getCudaContext()->memcpyDtoH(s.data(),gpu_.metrics,sizeof(s)).value,"cuMemcpyDtoH Surface diagnostics unavailable");
        ++diagnosticReads_;
        return {{"gas_density",last_.back()},{"neutral_density",neutralDensity()},{"peak_after_contact",s[20]},{"peak_up_speed",s[21]},{"film_kpa",material_->getYoungsModulus()*.001f},{"pick_reads",pickReads_},{"dragging",dragging()},{"pivot",{center_.x,center_.y,center_.z}},{"ticks",ticks_},{"seconds",ticks_/60.f},{"vertices",points_.size()},{"triangles",ids_.size()/3},
            {"area",s[10]},{"pressure_pa",s[11]},{"projected",s[12]},{"vy",s[9]},
            {"x",s[7]},{"vx",s[8]},{"sleep_steps",asleep_},{"diagnostic_read_bytes",diagnosticReads_*sizeof(s)},{"gpu_launches",launches_},
            {"deferred_frames",deferred_},{"y_at_1s",s[0]},{"near_ground_s",s[1]},
            {"height",s[2]},{"center_y",s[3]},{"lowest",s[4]},{"aspect",s[5]},{"min_aspect",s[6]},
            {"volume_ratio",s[13]},{"min_volume",s[14]},{"max_volume",s[15]}};
    }
};
}
