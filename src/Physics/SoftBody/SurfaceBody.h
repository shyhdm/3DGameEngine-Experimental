#pragma once
#include "Physics/PhysicsWorld/PhysicsWorld.h"
#include "Rendering/Mesh.h"
#include "Physics/SoftBody/SoftGpuBuffer.h"
#include "Physics/SoftBody/SurfaceKernelPtx.h"
#include <array>
#include <map>
#include <numeric>
#include <nlohmann/json.hpp>

namespace engine {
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
        CUfunction kernel=nullptr;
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
    float initial_=0;
    unsigned ticks_=0;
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
        if(ctx->memcpyDtoH(result.data(),reinterpret_cast<CUdeviceptr>(source),result.size()*sizeof(Node)))
            throw std::runtime_error("Surface vertex read failed");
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
        maxDelta_=std::min(1.8f,limit/60.f);
        moveDrag(origin,direction);
        centerOffset_=center_-drag_.target;
        actor_->setWakeCounter(.4f);
    }
    void moveDrag(V origin,V direction){drag_.target=origin+direction*drag_.depth+drag_.offset;}
    void endDrag(){drag_.anchor=-1;}
    // Explicit editor changes only. Reuse the actor for rigid edits; a new
    // cooked rest mesh is needed for scale. Carry the deformed pose across.
    void transferFrom(SurfaceBody& old,const glm::mat4& pose){
        const glm::mat3 linear=glm::mat3(pose)*glm::inverse(glm::mat3(old.pose_));
        const V target=V(pose[3]);
        auto x=old.read(old.actor_->getPositionInvMassBufferD());
        auto v=old.read(old.actor_->getVelocityBufferD());
        V low(std::numeric_limits<float>::max()),high=-low;
        for(size_t i=0;i<x.size();++i){
            V p=linear*(xyz(x[i])-old.center_);
            low=glm::min(low,p);high=glm::max(high,p);
            const V speed=fixed_?V(0):linear*xyz(v[i]);
            x[i]=Node(p.x,p.y,p.z,fixed_?0.f:invMass_[i]);
            v[i]=Node(speed.x,speed.y,speed.z,fixed_?0.f:invMass_[i]);
        }
        const V delta=target-(low+high)*.5f;
        for(auto& p:x){p.x+=delta.x;p.y+=delta.y;p.z+=delta.z;}
        {
            physx::PxScopedCudaLock lock(*cuda_);
            auto* ctx=cuda_->getCudaContext();
            const auto bytes=x.size()*sizeof(Node);
            if(ctx->memcpyHtoD(reinterpret_cast<CUdeviceptr>(actor_->getPositionInvMassBufferD()),x.data(),bytes)||
               ctx->memcpyHtoD(reinterpret_cast<CUdeviceptr>(actor_->getVelocityBufferD()),v.data(),bytes))
                throw std::runtime_error("Surface edit upload failed");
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
    bool sheet()const{return sheet_;}
private:
    V centerOffset_{0};
    float maxDelta_=1.8f;
    void geometry(){
        if(sheet_){
            constexpr U n=12;
            for(U j=0;j<=n;++j)for(U i=0;i<=n;++i){
                points_.push_back({float(i)/n-.5f,.5f-float(j)/n,0});
                if(i<n&&j<n){U a=j*(n+1)+i,b=a+n+1;ids_.insert(ids_.end(),{a,b,a+1,b,b+1,a+1});}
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
            vertices_[i].position=points_[i];vertices_[i].normal=glm::normalize(grad_[i]);
        }
    }
public:
    SurfaceBody(PhysicsWorld& world,const glm::mat4& pose,bool sheet)
        :state_(world.state_),cuda_(state_->context->gpuContext()),pose_(pose),sheet_(sheet){
        using namespace physx;
        if(!world.UsesGpu())throw std::runtime_error("表面软体需要 GPU 物理");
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
        young_=sheet_?180.f:1.2f;
        auto context=state_->context;
        material_={context->acquireSurface(young_*1000.f),[context](PxDeformableSurfaceMaterial* m){context->freeSurfaces.push_back(m);}};
        PxDeformableSurfaceMaterial* materials[]={material_.get()};
        physics_detail::Owner<PxShape> shape(physics_detail::Require(physics.createShape(PxTriangleMeshGeometry(cooked_.get()),materials,PxU16(1),true,
            PxShapeFlag::eSIMULATION_SHAPE|PxShapeFlag::eSCENE_QUERY_SHAPE|PxShapeFlag::eVISUALIZATION)));
        if(!actor_->attachShape(*shape))throw std::runtime_error("Cannot attach surface");
        shape->setContactOffset(.018f);shape->setRestOffset(thickness);
        actor_->setSolverIterationCounts(sheet_?12:5,1);
        actor_->setNbCollisionSubsteps(sheet_?2:1);
        actor_->setMaxLinearVelocity(12.f);
        actor_->setLinearDamping(0.f); // Exponential damping in advanceSurface.
        actor_->setActorFlag(PxActorFlag::eDISABLE_GRAVITY,true);
        actor_->setDeformableBodyFlag(PxDeformableBodyFlag::eDISABLE_SELF_COLLISION,true);
        world.GetScene().addActor(*actor_);
        if(!actor_->getScene())throw std::runtime_error("PhysX rejected the surface actor");
        const U n=U(points_.size());
        if(n>512)throw std::runtime_error("Unsupported surface topology");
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
            float w=sheet_&&(i==0||i==12)?0.f:total/(.35f*weights[i]);
            invMass_.push_back(w);
            x[i]=PxVec4(p.x,p.y,p.z,w);v[i]=PxVec4(0,0,0,w);
        }
        csr[n]=U(csr.size());
        gpu_.cuda=cuda_;
        {
            PxScopedCudaLock lock(*cuda_);
            auto* ctx=cuda_->getCudaContext();
            std::vector<float> zero(24+(sheet_?3*n:0));
            if(ctx->moduleLoadDataEx(&gpu_.module,surfacePtx,0,nullptr,nullptr)||
               ctx->moduleGetFunction(&gpu_.kernel,gpu_.module,"advanceSurface")||
               ctx->eventCreate(&gpu_.finished,2u)||
               ctx->memAlloc(&gpu_.ring,csr.size()*sizeof(U))||
               ctx->memAlloc(&gpu_.metrics,zero.size()*sizeof(float))||
               ctx->memcpyHtoD(gpu_.ring,csr.data(),csr.size()*sizeof(U))||
               ctx->memcpyHtoD(gpu_.metrics,zero.data(),zero.size()*sizeof(float))||
               ctx->memcpyHtoD(reinterpret_cast<CUdeviceptr>(actor_->getPositionInvMassBufferD()),x.data(),n*sizeof(PxVec4))||
               ctx->memcpyHtoD(reinterpret_cast<CUdeviceptr>(actor_->getRestPositionBufferD()),x.data(),n*sizeof(PxVec4))||
               ctx->memcpyHtoD(reinterpret_cast<CUdeviceptr>(actor_->getVelocityBufferD()),v.data(),n*sizeof(PxVec4)))
                throw std::runtime_error("Surface CUDA initialization failed");
        }
        actor_->markDirty(PxDeformableSurfaceDataFlag::eALL);
    }
    bool matches(const glm::mat4& pose,bool sheet)const{return sheet_==sheet&&pose_==pose;}
    float neutralDensity()const{return initial_>0.f?1.204f-.012f*restArea_/initial_:0.f;}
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
            if(ctx->memcpyHtoD(reinterpret_cast<CUdeviceptr>(actor_->getVelocityBufferD()),v.data(),bytes)||
               ctx->memcpyHtoD(reinterpret_cast<CUdeviceptr>(actor_->getPositionInvMassBufferD()),x.data(),bytes))
                throw std::runtime_error("Surface pin update failed");
        }
        actor_->markDirty(physx::PxDeformableSurfaceDataFlag::ePOSITION_INVMASS);
        actor_->markDirty(physx::PxDeformableSurfaceDataFlag::eVELOCITY);
        fixed_=value;endDrag();squeeze_=0;queued_=skip_=false;
        actor_->setWakeCounter(.4f);
    }
    void launchForProbe(float speed){launch_=speed;}
    void squeeze(){if(!sheet_)squeeze_=8;}
    // Prepare exactly one velocity update ahead. PhysX may only consume it
    // after the completion event. Poll once per frame, never spin or drain.
    void prepare(const Json& config){
        if(queued_)return;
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
        const bool external=dragging()||!g.isZero();
        const bool changed=inputs!=last_;
        last_=inputs;
        skip_=!sheet_&&!changed&&!external&&!squeeze_&&actor_->isSleeping();
        queued_=true;
        if(skip_)return;
        if(!sheet_&&changed){
            actor_->setSleepThreshold(external?.0001f:.05f);
            actor_->setSettlingDamping(external?0.f:10.f);
        }
        if(sheet_||changed||squeeze_||(external&&actor_->getWakeCounter()<.05f))actor_->setWakeCounter(.4f);
        auto* positions=actor_->getPositionInvMassBufferD();
        auto* velocities=actor_->getVelocityBufferD();
        // Pinned frames do not initialize the kernel's running extrema.
        int n=int(points_.size()),tick=int(launches_),sheet=sheet_,squeeze=squeeze_;
        float dt=1.f/60.f;
        auto* rest=actor_->getRestPositionBufferD();
        V goal=drag_.target+centerOffset_;
        void* args[]={&positions,&velocities,&gpu_.ring,&gpu_.metrics,&n,&tick,&sheet,&squeeze,
            &dt,&initial_,&restArea_,&g.x,&g.y,&g.z,&damping,&pressure,&stiffness,&sigma,&gasDensity,&linear,&loss,&launch_,
            &drag_.anchor,&drag_.target.x,&drag_.target.y,&drag_.target.z,&drag_.radius,&drag_.strength,&drag_.damping,&maxDelta_,&rest,&goal.x,&goal.y,&goal.z};
        physx::PxScopedCudaLock lock(*cuda_);auto* ctx=cuda_->getCudaContext();
        if(ctx->launchKernel(gpu_.kernel,1,1,1,512,1,1,0,nullptr,args,nullptr,__FILE__,__LINE__)||
           ctx->eventRecord(gpu_.finished,nullptr))throw std::runtime_error("Surface CUDA launch failed");
        ++launches_;launch_=0;if(squeeze_)--squeeze_;
    }
    bool ready(){
        if(skip_)return true;
        physx::PxScopedCudaLock lock(*cuda_);
        const auto error=cuda_->getCudaContext()->eventQuery(gpu_.finished).value;
        if(error==600u){++deferred_;return false;} // CUDA_ERROR_NOT_READY
        if(error)throw std::runtime_error("Surface CUDA task failed");
        return true;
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
        mesh_=std::make_unique<Mesh>(vertices_,ids_);
        graphics_=std::make_unique<SoftGpuBuffer>(*cuda_,*mesh_,vertices_,ids_);
    }
    const Mesh& mesh(){ensureMesh();return *mesh_;}
    // Probe-only reference, never invoked for normal frames.
    Json verifyGeometry(V pivot)const{
        auto x=read(actor_->getPositionInvMassBufferD());
        V low=xyz(x.front()),high=low,mean(0);
        for(const auto& p:x){const auto v=xyz(p);low=glm::min(low,v);high=glm::max(high,v);mean+=v;}
        mean/=float(x.size());
        const auto size=high-low;
        return {{"pivot_error",glm::length(pivot-(low+high)*.5f)},{"mean_offset",glm::length(pivot-mean)},
            {"extent",{size.x,size.y,size.z}},{"pin_error",sheet_?std::max(glm::length(xyz(x[0])-points_[0]),glm::length(xyz(x[12])-points_[12])):0.f}};
    }
    Json stats()const{
        // Only the live probe requests this aggregate, after sampling.
        std::array<float,22> s{};
        physx::PxScopedCudaLock lock(*cuda_);
        if(cuda_->getCudaContext()->memcpyDtoH(s.data(),gpu_.metrics,sizeof(s)))
            throw std::runtime_error("Surface diagnostics unavailable");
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
