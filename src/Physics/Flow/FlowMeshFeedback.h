#pragma once
#include <bit>
#include "FlowContext.h"
#include "FlowParticleFeedback.h"
#include "Gpu/FlowMesh.hlsl.h"
#include <PxPhysicsAPI.h>
#include <array>
#include <vector>
#include <map>
#include <algorithm>
#include <cstring>
#include <cmath>

namespace engine::gas {
// Flow runs on Vulkan and the deformables live on CUDA. A slot owns only
// numeric IDs and triangle offsets. Never retain a PhysX pointer across frames.
class FlowMeshFeedback {
    using V=physx::PxVec3;
    using Node=physx::PxVec4;
    using U=physx::PxU32;
    using Key=std::uint64_t;
    struct Probe {NvFlowFloat4 positionArea,normalDrag,velocityLift,a,b,c;};
    static_assert(sizeof(Probe)==96);
    struct Binding {U id[4]{};Node weight{0.f};};
    struct Mesh {
        std::vector<int> indices;
        std::vector<Binding> bindings;
        std::vector<NvFlowFloat3> positions,velocities;
        std::vector<Node> x,v;
        std::vector<V> loads;
        std::vector<Node> wind;
        std::vector<V> pending;
        std::vector<float> share;
        bool fabric=false,hasWind=false,hasReaction=false;
        float age=1;
        bool seen=false;

    };
    struct Range { Key key;size_t first,count;V anchor;bool fabric;bool particles=false; };
    struct Slot {
        NvFlowBuffer *upload=nullptr,*readback=nullptr;
        size_t capacity=0;
        NvFlowUint64 frame=0;
        std::vector<Range> ranges;
        std::vector<Node> points;
        float spacing=0;
        size_t comparison=0;
    };
    FlowContext& flow_;
    std::array<Slot,4> slots_{};
    NvFlowComputePipeline* boundary_=nullptr;
    NvFlowComputePipeline* pipeline_=nullptr;
    std::map<Key,Mesh> meshes_;
    std::vector<Probe> probes_;
    std::vector<Range> ranges_;
    U triangles_=0,direct_=0;
    std::vector<physx::PxBounds3> regions_;
    bool tracking_=false;
    NvFlowUint64 last_=0;
    // Preorder stackless BVH. Internal records carry only the escape offset.
    physx::PxBounds3 tree(U first,U end){
        const U j=U(probes_.size());probes_.push_back({});
        auto box=physx::PxBounds3::empty();
        const bool leaf=end-first<=8;
        if(leaf){
            for(U i=first;i<end;i++){
                const auto& t=probes_[i];
                for(auto p:{t.a,t.b,t.c})box.include(V(p.x,p.y,p.z));
            }
        }else{
            U mid=first+(end-first)/2;
            box=tree(first,mid);box.include(tree(mid,end));
        }
        auto& node=probes_[j];
        node.a=pack(box.minimum,std::bit_cast<float>(leaf?first:0u));
        node.b=pack(box.maximum,std::bit_cast<float>(leaf?end:0u));
        node.c.w=std::bit_cast<float>(U(probes_.size()));
        return box;
    }
    static V vec(NvFlowFloat3 p){return V(p.x,p.y,p.z);}
    static NvFlowFloat3 pack(V p){return {p.x,p.y,p.z};}
    static NvFlowFloat4 pack(V p,float w){return {p.x,p.y,p.z,w};}
    static U index(const physx::PxTetrahedronMesh& mesh,U i){
        auto raw=mesh.getTetrahedrons();
        return mesh.getTetrahedronMeshFlags().isSet(physx::PxTetrahedronMeshFlag::e16_BIT_INDICES)?
            U(static_cast<const physx::PxU16*>(raw)[i]):static_cast<const U*>(raw)[i];
    }
    // The FEM grid may be coarser than the collision surface. Use the same
    // barycentric map for velocity interpolation and its transpose for loads.
    static void volumeTopology(Mesh& m,physx::PxDeformableVolume& actor){
        using namespace physx;
        auto& c=*actor.getCollisionMesh();
        auto& s=*actor.getSimulationMesh();
        m.bindings.resize(c.getNbVertices());
        struct Face {std::array<int,3> ids{};U count=0;};
        std::map<std::array<int,3>,Face> faces;
        auto p=c.getVertices();
        for(U t=0;t<c.getNbTetrahedrons();++t){
            U v[4];
            for(U j=0;j<4;++j)v[j]=index(c,4*t+j);
            for(int k=0;k<4;++k){
                auto& b=m.bindings[v[k]];
                if(b.weight.isZero()){
                    Node corner(0.f);corner[k]=1;
                    U tet=0;
                    PxDeformableVolumeExt::convertCollisionToSimulationTet(actor,t,corner,tet,b.weight);
                    if(tet>=s.getNbTetrahedrons()||!b.weight.isFinite())throw std::runtime_error("Invalid Flow FEM embedding");
                    for(U j=0;j<4;++j)b.id[j]=index(s,4*tet+j);
                }
                std::array<int,3> f{};int n=0;
                for(int j=0;j<4;++j)if(j!=k)f[n++]=int(v[j]);
                if((p[f[1]]-p[f[0]]).cross(p[f[2]]-p[f[0]]).dot(p[v[k]]-p[f[0]])>0)std::swap(f[1],f[2]);
                auto key=f;std::sort(key.begin(),key.end());
                auto& face=faces[key];face.ids=f;++face.count;
            }
        }
        for(auto& [key,f]:faces)if(f.count==1)m.indices.insert(m.indices.end(),f.ids.begin(),f.ids.end());
    }
    static void read(physx::PxCudaContextManager& cuda,std::vector<Node>& dst,Node* src){
        physx::PxScopedCudaLock lock(cuda);
        if(cuda.getCudaContext()->memcpyDtoH(dst.data(),reinterpret_cast<CUdeviceptr>(src),dst.size()*sizeof(Node)).value)
            throw std::runtime_error("Flow deformable read failed");
    }
    void release(Slot& slot){
        auto& api=flow_.Interface();
        if(slot.upload)api.destroyBuffer(flow_.Context(),slot.upload);
        if(slot.readback)api.destroyBuffer(flow_.Context(),slot.readback);
        slot={};
    }
    void poll(){
        auto& api=flow_.Interface();auto* ctx=flow_.Context();
        const auto done=api.getLastFrameCompleted(ctx);
        Slot* latest=nullptr;
        for(auto& s:slots_)if(!s.ranges.empty()&&s.frame<=done&&s.frame>last_&&(!latest||s.frame>latest->frame))latest=&s;
        if(!latest)return;
        auto* src=static_cast<const NvFlowFloat4*>(api.mapBuffer(ctx,latest->readback));
        if(!src)throw std::runtime_error("Flow deformable readback failed");
        for(auto& r:latest->ranges){
            if(r.particles){
                if(latest->comparison)
                    particles.compare(src+r.first,src+latest->comparison+r.first,r.count);
                particles.read(latest->points,src+r.first,latest->spacing);
                continue;
            }
            auto it=meshes_.find(r.key);if(it==meshes_.end())continue;
            auto& m=it->second;
            if(m.fabric!=r.fabric||m.indices.size()!=3*r.count||m.positions.empty()||
               (vec(m.positions.front())-r.anchor).magnitudeSquared()>1.f)continue;
            std::fill(m.loads.begin(),m.loads.end(),V(0.f));m.age=0;
            if(m.fabric){
                // Piecewise linear transfer with lumped area weights.
                std::fill(m.wind.begin(),m.wind.end(),Node(0.f));
                m.hasWind=false;
                for(size_t i=0;i<r.count;++i){
                    auto q=src[r.first+i];
                    Node sample(q.x,q.y,q.z,1.f);
                    if(!(q.w>0)||!sample.isFinite())continue;
                    for(int k=0;k<3;k++)m.wind[m.indices[3*i+k]]+=sample*q.w;
                }
                for(auto& v:m.wind)if(v.w>0){
                    v*=1.f/v.w;
                    m.hasWind|=v.getXYZ().magnitudeSquared()>.0001f;
                }
                continue;
            }
            for(size_t i=0;i<r.count;++i){
                auto q=src[r.first+i];V f(q.x,q.y,q.z);
                if(!f.isFinite())continue;
                f*=1.f/3;
                for(int k=0;k<3;k++){
                    auto j=m.indices[3*i+k];
                    if(m.bindings.empty())m.loads[j]+=f;
                    else{
                        const auto& b=m.bindings[j];
                        for(int a=0;a<4;a++)m.loads[b.id[a]]+=f*b.weight[a];
                    }
                }
            }
        }
        api.unmapBuffer(ctx,latest->readback);
        last_=latest->frame;
        for(auto& s:slots_)if(s.frame<=last_)s.ranges.clear();
    }
public:
    FlowParticleFeedback particles;
    explicit FlowMeshFeedback(FlowContext& f):flow_(f){}
    ~FlowMeshFeedback(){
        for(auto& s:slots_)release(s);
        if(boundary_)flow_.Interface().destroyComputePipeline(flow_.Context(),boundary_);
        if(pipeline_)flow_.Interface().destroyComputePipeline(flow_.Context(),pipeline_);
    }
    // Padded sparse bricks from the previous submission, plus current
    // emitter bounds. Keep tracking the grid even when all meshes are far.
    bool tracking()const{return tracking_;}
    void observe(const NvFlowSparseParams& grid){
        // Exactly one CUDA sample owns each velocity texel on aligned
        // grids. Different resolutions and deformables use the BVH gather.
        direct_=0;
        if(ranges_.size()==1&&ranges_[0].particles&&particles.kickCount&&triangles_==probes_.size()){
            bool aligned=grid.levelCount>=2&&particles.kickCount<=65535u*128u;
            for(U i=0;i<grid.layerCount&&aligned;++i){
                auto& l=grid.layers[i];if(!l.numLocations)continue;
                auto d=grid.levels[1].blockDimLessOne;
                auto h=particles.spacing();
                aligned=l.blockSizeWorld.x==h*(d.x+1)&&l.blockSizeWorld.y==h*(d.y+1)&&l.blockSizeWorld.z==h*(d.z+1);
            }
            if(aligned)direct_=U(particles.kickCount);
            else tree(0,U(particles.kickCount));
        }
        regions_.clear();
        if(!tracking_){particles.observe(grid);return;}
        for(U i=0;i<grid.layerCount;i++){
            auto& l=grid.layers[i];if(!l.numLocations)continue;
            V h=vec(l.blockSizeWorld);
            V lo(float(l.locationMin.x),float(l.locationMin.y),float(l.locationMin.z));
            V hi(float(l.locationMax.x),float(l.locationMax.y),float(l.locationMax.z));
            regions_.emplace_back((lo-V(1.f)).multiply(h),(hi+V(2.f)).multiply(h));
        }
        particles.observe(grid);
    }
    template<class Layers>
    bool overlapsGas(const physx::PxBounds3& bounds,const Layers& layers){
        tracking_=true;
        if(regions_.empty()||!bounds.isValid())return true;
        for(auto& r:regions_)if(bounds.intersects(r))return true;
        for(auto* layer:layers){
            auto& s=layer->GetSettings();
            V pos(s.position[0],s.position[1],s.position[2]);
            if(bounds.intersects(physx::PxBounds3::centerExtents(pos,V(s.radius+4*s.cellSize))))return true;
        }
        return false;
    }
    void begin(){
        tracking_=particles.tracking();
        triangles_=0;probes_.clear();ranges_.clear();
        for(auto& [k,m]:meshes_)m.seen=false;
    }
    void add(Key key,physx::PxCudaContextManager& cuda,Node* x,Node* velocity,U n,
             const std::vector<U>* faces,physx::PxDeformableVolume* volume,
             bool fixed,float drag,float lift,bool cloth=false,CUdeviceptr impulse=0){
        if(!n||!x||!velocity)return;
        auto& m=meshes_[key];
        if(m.x.empty()){
            m.indices.clear();m.bindings.clear();
            if(volume)volumeTopology(m,*volume);
            else m.indices.assign(faces->begin(),faces->end());
            m.x.resize(n);m.v.resize(n);m.loads.resize(n,V(0.f));
            m.positions.resize(volume?m.bindings.size():n);m.velocities.resize(m.positions.size());

        }
        if(m.x.size()!=n||m.indices.empty())return;
        m.fabric=cloth&&!fixed;
        if(m.fabric){
            if(m.wind.empty()){
                m.wind.resize(n);m.pending.resize(n,V(0.f));m.share.resize(n,0.f);
                for(auto i:m.indices)m.share[i]+=1.f;
                for(auto& a:m.share)if(a>0)a=1.f/a;
            }
            // A render tick can have no Flow step or no free readback slot.
            // Retain each physical impulse until a boundary pass is scheduled.
            if(impulse){
                read(cuda,m.v,reinterpret_cast<Node*>(impulse));
                for(U i=0;i<n;i++)m.pending[i]+=m.v[i].getXYZ();
                m.hasReaction=true;
            }
        }
        read(cuda,m.x,x);if(!m.fabric)read(cuda,m.v,velocity);
        for(size_t i=0;i<m.positions.size();++i){
            V p(0.f),v(0.f);
            if(volume){
                auto& b=m.bindings[i];
                for(int j=0;j<4;++j){
                    p+=m.x[b.id[j]].getXYZ()*b.weight[j];
                    v+=m.v[b.id[j]].getXYZ()*b.weight[j];
                }
            }else{p=m.x[i].getXYZ();if(!m.fabric)v=m.v[i].getXYZ();}
            if(!p.isFinite()||!v.isFinite())return;
            m.positions[i]=pack(p);m.velocities[i]=pack(v);
        }
        m.seen=true;
        if(fixed){
            m.age=1;m.hasWind=m.hasReaction=false;drag=lift=0;
            std::fill(m.pending.begin(),m.pending.end(),V(0.f));
        }
        ranges_.push_back({key,probes_.size(),m.indices.size()/3,vec(m.positions.front()),m.fabric});
        for(size_t i=0;i<m.indices.size();i+=3){
            int a=m.indices[i],b=m.indices[i+1],c=m.indices[i+2];
            V p=vec(m.positions[a]),q=vec(m.positions[b]),r=vec(m.positions[c]);
            V normal=(q-p).cross(r-p);
            float area=.5f*normal.normalizeSafe();
            V v=(vec(m.velocities[a])+vec(m.velocities[b])+vec(m.velocities[c]))/3.f;
            // The three spare lanes encode a triangle impulse. Negative drag
            // selects moving cloth. Pinned cloth retains the solid boundary.
            V kick(0.f);
            if(m.fabric&&m.hasReaction){
                for(int j:{a,b,c})kick+=m.pending[j]*m.share[j];
                if(!kick.isFinite())kick=V(0.f);
            }
            probes_.push_back({pack((p+q+r)/3.f,area),pack(normal,m.fabric?-1.f:drag),pack(v,lift),pack(p,kick.x),pack(q,kick.y),pack(r,kick.z)});
        }
    }
    void finish(){
        if(!tracking_)regions_.clear();
        std::erase_if(meshes_,[](auto& pair){return !pair.second.seen;});
        particles.organize(probes_.empty());
        if(!particles.pending().empty()){
            ranges_.push_back({0,probes_.size(),particles.pending().size(),V(0.f),false,true});
            for(auto& c:particles.pending()){
                auto p=c.point.getXYZ();
                probes_.push_back({pack(p,1),pack(V(0.f),-2),{},pack(p,c.value.x),pack(p,c.value.y),pack(p,c.value.z)});
            }
        }
        if(probes_.empty())for(auto& s:slots_)
            std::erase_if(s.ranges,[](auto& r){return !r.particles;});
        triangles_=U(probes_.size());
        for(auto& r:ranges_){
            auto n=r.particles?particles.kickCount:r.count;
            if(n&&(!r.particles||ranges_.size()>1))tree(U(r.first),U(r.first+n));
        }
    }
    // The second word is zero only for the direct impulse pass.
    U boundaryBegin()const{return direct_?direct_:triangles_;}
    U boundaryEnd()const{return direct_?0:U(probes_.size());}
    bool active()const{return !probes_.empty();}
    void advance(float dt){
        if(!active()&&!particles.tracking())return;
        poll();for(auto& [key,m]:meshes_)m.age+=dt;
    }
    const std::vector<Node>* wind(Key key)const{
        auto it=meshes_.find(key);
        if(it==meshes_.end())return nullptr;
        const auto& m=it->second;
        return m.fabric&&m.hasWind&&m.age<=.1f?&m.wind:nullptr;
    }
    bool apply(Key key,physx::PxCudaContextManager& cuda,Node* velocity,float dt){
        auto it=meshes_.find(key);if(it==meshes_.end()||it->second.age>.1f||!(dt>0))return false;
        auto& m=it->second;
        bool changed=false;
        for(size_t i=0;i<m.loads.size();++i){
            if(!(m.x[i].w>0))continue;
            V a=m.loads[i]*m.x[i].w;
            float speed=a.magnitude();
            if(!(speed>.01f)||!std::isfinite(speed))continue;
            if(!changed){read(cuda,m.v,velocity);changed=true;}
            m.v[i]+=Node(a*(dt*std::min(1.f,60.f/speed)),0);
        }
        if(changed){
            physx::PxScopedCudaLock lock(cuda);
            if(cuda.getCudaContext()->memcpyHtoD(reinterpret_cast<CUdeviceptr>(velocity),m.v.data(),m.v.size()*sizeof(Node)).value)
                throw std::runtime_error("Flow deformable write failed");
        }
        return changed;
    }

    template<class Dispatch>
    void submit(const NvFlowSparseLevelParams& vel,NvFlowResource (&resources)[8],Dispatch dispatch){
        if(!active())return;
        poll();
        auto& api=flow_.Interface();auto* ctx=flow_.Context();
        auto done=api.getLastFrameCompleted(ctx);
        auto it=std::find_if(slots_.begin(),slots_.end(),[&](auto& s){return s.frame<=done;});
        if(it==slots_.end())return; // Never stall the queue for feedback.
        auto& slot=*it;slot.ranges=ranges_;
        const size_t count=triangles_;
        NvFlowBufferDesc desc{};
        const bool verify=particles.verify&&!particles.pending().empty();
        const size_t capacity=std::max(probes_.size(),verify?2*count:count);
        if(slot.capacity<capacity){
            auto ranges=std::move(slot.ranges);release(slot);slot.ranges=std::move(ranges);
            slot.capacity=std::max<size_t>(8,capacity+capacity/4);
            desc.structureStride=sizeof(Probe);desc.sizeInBytes=sizeof(Probe)*slot.capacity;
            desc.usageFlags=eNvFlowBufferUsage_structuredBuffer;
            slot.upload=api.createBuffer(ctx,eNvFlowMemoryType_upload,&desc);
            desc.structureStride=sizeof(NvFlowFloat4);desc.sizeInBytes=sizeof(NvFlowFloat4)*slot.capacity;
            desc.usageFlags=eNvFlowBufferUsage_bufferCopyDst;
            slot.readback=api.createBuffer(ctx,eNvFlowMemoryType_readback,&desc);
        }
        slot.comparison=verify?count:0;
        slot.points.clear();
        slot.spacing=particles.spacing();
        for(auto& c:particles.pending())slot.points.push_back(c.point);
        void* mapped=slot.upload&&slot.readback?api.mapBuffer(ctx,slot.upload):nullptr;
        if(!mapped)throw std::runtime_error("Flow deformable buffer allocation failed");
        std::memcpy(mapped,probes_.data(),sizeof(Probe)*probes_.size());
        api.unmapBuffer(ctx,slot.upload);
        desc.structureStride=sizeof(NvFlowFloat4);desc.sizeInBytes=sizeof(NvFlowFloat4)*count;
        desc.usageFlags=eNvFlowBufferUsage_rwStructuredBuffer|eNvFlowBufferUsage_bufferCopySrc;
        auto* output=api.getBufferTransient(ctx,&desc);
        if(!output)throw std::runtime_error("Flow deformable scratch allocation failed");
        resources[5].bufferTransient=api.registerBufferAsTransient(ctx,slot.upload);
        resources[7].bufferTransient=output;
        const NvFlowDescriptorType types[]={eNvFlowDescriptorType_constantBuffer,eNvFlowDescriptorType_structuredBuffer,
            eNvFlowDescriptorType_texture,eNvFlowDescriptorType_texture,eNvFlowDescriptorType_structuredBuffer,
            eNvFlowDescriptorType_structuredBuffer,eNvFlowDescriptorType_sampler,eNvFlowDescriptorType_rwStructuredBuffer};
        const size_t groups=(count+63)/64;
        dispatch(pipeline_,FlowMeshForce,types,resources,NvFlowUint3{NvFlowUint(std::min<size_t>(65535,groups)),NvFlowUint((groups+65534)/65535),1});
        NvFlowResource wall[]={resources[0],resources[1],resources[2],resources[4],resources[5]};
        const NvFlowDescriptorType wallTypes[]={eNvFlowDescriptorType_constantBuffer,eNvFlowDescriptorType_structuredBuffer,
            eNvFlowDescriptorType_rwTexture,eNvFlowDescriptorType_structuredBuffer,eNvFlowDescriptorType_structuredBuffer};
        if(direct_)dispatch(boundary_,FlowMeshBoundary,wallTypes,wall,NvFlowUint3{(direct_+127)/128,1,1});
        else if(probes_.size()>triangles_)dispatch(boundary_,FlowMeshBoundary,wallTypes,wall,NvFlowUint3{(vel.threadsPerBlock+127)/128,vel.numLocations,1});
        for(auto& r:ranges_)if(r.fabric){
            auto& m=meshes_.at(r.key);
            if(m.hasReaction)std::fill(m.pending.begin(),m.pending.end(),V(0.f));
            m.hasReaction=false;
        }
        NvFlowPassCopyBufferParams copy{0,0,desc.sizeInBytes,output,api.registerBufferAsTransient(ctx,slot.readback),"Flow deformable readback"};
        api.addPassCopyBuffer(ctx,&copy);
        // A separate live diagnostic reads the exact same spatial probes
        // after deposition. No extra dispatch in production or timing runs.
        if(verify){
            auto* measured=api.getBufferTransient(ctx,&desc);
            if(!measured)throw std::runtime_error("Flow gas verification allocation failed");
            resources[7].bufferTransient=measured;
            dispatch(pipeline_,FlowMeshForce,types,resources,NvFlowUint3{NvFlowUint(std::min<size_t>(65535,groups)),NvFlowUint((groups+65534)/65535),1});
            copy.src=measured;copy.dstOffset=desc.sizeInBytes;
            api.addPassCopyBuffer(ctx,&copy);
            particles.verify=false;
        }
        slot.frame=api.getCurrentFrame(ctx);
        particles.submitted();
    }
};
}
