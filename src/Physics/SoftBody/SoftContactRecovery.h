#pragma once
#include "Physics/SoftBody/SoftBody.h"
#include "Physics/SoftBody/SoftBoundaryPaths.h"

namespace engine {
// Exceptional DCD recovery, based on Chen et al. (2023), sections 3 and 4.
// PhysX keeps the ordinary FEM/contact solve. Only persistent penetrations
// receive mass-weighted local collision projections; no whole-body translation.
class SoftContactRecovery final {
    using Paths=soft_contact::BoundaryPaths;using Point=Paths::Point;
    struct PairState {glm::vec3 relative{0},normal{0};std::uint64_t seen=0,firstDeep=0,nextQuery=0,activeSince=0;std::shared_ptr<SoftBody::ContactRecoveryMask> mask;};
    struct BodyState {
        SoftBody& body;SoftBody::Snapshot state;std::vector<Paths::Indices> simulationTets,collisionTets;Paths paths;
        BodyState(SoftBody& b,SoftBody::Snapshot data):body(b),state(std::move(data)),simulationTets(indices(*b.GetActor().getSimulationMesh())),collisionTets(indices(*b.GetActor().getCollisionMesh())),paths(positions(state.collision),collisionTets,restPositions(*b.GetActor().getCollisionMesh())){}
        static std::vector<Paths::Indices> indices(const physx::PxTetrahedronMesh& mesh){std::vector<Paths::Indices> result(mesh.getNbTetrahedrons());const auto* raw=mesh.getTetrahedrons();const bool useShort=mesh.getTetrahedronMeshFlags().isSet(physx::PxTetrahedronMeshFlag::e16_BIT_INDICES);for(unsigned i=0;i<result.size();++i)for(unsigned j=0;j<4;++j)result[i][j]=useShort?unsigned(static_cast<const physx::PxU16*>(raw)[i*4+j]):static_cast<const physx::PxU32*>(raw)[i*4+j];return result;}
        static std::vector<Point> positions(const std::vector<physx::PxVec4>& p){std::vector<Point> result;for(auto v:p)result.emplace_back(v.x,v.y,v.z);return result;}
        static std::vector<Point> restPositions(const physx::PxTetrahedronMesh& mesh){std::vector<Point> result;for(unsigned i=0;i<mesh.getNbVertices();++i){auto v=mesh.getVertices()[i];result.emplace_back(v.x,v.y,v.z);}return result;}
    };
    struct Embedding {std::array<unsigned,4> ids;glm::vec4 weights;};
    struct Contact {Embedding a,b;glm::vec3 normal;float margin;};
    std::map<std::pair<SoftBody*,SoftBody*>,PairState> pairs_;
    std::uint64_t revision_=0;std::size_t recoveries_=0;
public:
    // Diagnostic only: sample the actual collision tetrahedra after timing.
    static std::size_t embeddedVertices(std::span<SoftBody*> bodies){
        std::vector<std::unique_ptr<BodyState>> data;
        for(auto* b:bodies)data.push_back(std::make_unique<BodyState>(*b,b->capture()));
        std::size_t count=0;
        for(const auto& src:data)for(const auto& dst:data)if(src!=dst){
            for(const auto& p:src->state.collision){
                if(!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z))
                    throw std::runtime_error("Non-finite soft collision vertex");
                if(!dst->paths.containing(Point(p.x,p.y,p.z)).empty())++count;
            }
        }
        return count;
    }
    void clear(){for(auto& [key,state]:pairs_)if(state.mask)state.mask->active=false;pairs_.clear();revision_=0;recoveries_=0;}
    std::size_t recoveries()const noexcept{return recoveries_;}
    bool due(const PhysicsWorld& world)const noexcept{const auto r=world.SimulationRevision();return r<revision_||r-revision_>=interval();}
    void update(PhysicsWorld& world,std::span<SoftBody*> bodies){
        const auto revision=world.SimulationRevision();if(revision<revision_)clear();if(revision-revision_<interval())return;const float dt=float(revision-revision_)/60.f;revision_=revision;
        struct Candidate {SoftBody* body;glm::vec3 low,high;};std::vector<Candidate> candidates;
        for(auto* body:bodies)body->ClearInactiveContactRecovery();
        for(auto* body:bodies)if(!body->IsEditorMoving()&&!body->IsDragging()&&body->GetActor().getScene()==&world.GetScene()){body->PrepareFrame();auto [low,high]=body->GetBounds();if(glm::all(glm::greaterThan(high,low)))candidates.push_back({body,low,high});}
        std::sort(candidates.begin(),candidates.end(),[](const auto&a,const auto&b){return a.low.x<b.low.x;});
        for(std::size_t i=0;i<candidates.size();++i)for(std::size_t j=i+1;j<candidates.size();++j){const auto&a=candidates[i];const auto&b=candidates[j];if(b.low.x>=a.high.x)break;
            // Recovery must honor the same family exclusions as PhysX.
            // Sibling contacts are disabled while assembly bonds remain active.
            // Recovery must not reintroduce forces between those siblings.
            if(a.body->IgnoresContactsWith(*b.body)||a.body->SharesAssembly(*b.body))continue;
            if(a.body->IsStatic()&&b.body->IsStatic())continue;
            const auto size=glm::min(a.high-a.low,b.high-b.low),overlap=glm::min(a.high,b.high)-glm::max(a.low,b.low);
            if(glm::any(glm::lessThanEqual(overlap,glm::vec3(0))))continue;
            const bool deep=glm::all(glm::greaterThan(overlap,size*.35f));
            auto key=std::less<SoftBody*>{}(a.body,b.body)?std::pair{a.body,b.body}:std::pair{b.body,a.body};auto& state=pairs_[key];const auto relative=(a.low+a.high-b.low-b.high)*.5f;
            const float thickness=std::max(.01f,std::min({size.x,size.y,size.z}));
            if(state.mask&&!state.mask->active)state.mask.reset();
            if(!deep&&!state.mask)continue;
            if(!state.mask&&(!state.seen||glm::length(relative-state.relative)>thickness*.2f))state.firstDeep=revision;
            if(!state.seen){const auto canonical=key.first==a.body?relative:-relative;state.normal=glm::dot(canonical,canonical)>1e-8f?glm::normalize(canonical):glm::vec3(1,0,0);}
            state.relative=relative;state.seen=revision;
            if(!state.mask&&revision-state.firstDeep<8)continue;
            if(!state.mask&&(revision<state.nextQuery||a.body->HasContactRecovery()||b.body->HasContactRecovery()))continue;
            if(state.mask&&revision-state.activeSince>120){state.mask->active=false;a.body->ClearInactiveContactRecovery();b.body->ClearInactiveContactRecovery();state.mask.reset();state.firstDeep=revision;state.nextQuery=revision+30;continue;}
            SoftBody::Snapshot x{},y{};
            SoftBody::contactPair(*a.body,*b.body,x,y,false);
            BodyState first(*a.body,std::move(x)),second(*b.body,std::move(y));std::vector<Contact> contacts;
            const auto normal=key.first==a.body?state.normal:-state.normal;collect(first,second,contacts,false,thickness,normal);collect(second,first,contacts,true,thickness,-normal);
            if(contacts.empty()){
                state.nextQuery=revision+30;
                if(state.mask){state.mask->active=false;a.body->ClearInactiveContactRecovery();b.body->ClearInactiveContactRecovery();state.mask.reset();state.firstDeep=revision;}
                continue;
            }
            if(!state.mask){state.mask=a.body->BeginContactRecovery(*b.body);if(!state.mask)continue;state.activeSince=revision;}
            SoftBody::contactPair(*a.body,*b.body,first.state,second.state,true);
            if(project(world,first,second,contacts,thickness,std::clamp(dt,1.f/60,.1f)))++recoveries_;
        }
        std::erase_if(pairs_,[&](const auto& item){
            if(item.second.seen==revision)return false;
            if(item.second.mask){item.second.mask->active=false;for(auto* body:bodies)if(body==item.first.first||body==item.first.second)body->ClearInactiveContactRecovery();}
            return true;
        });
    }
private:
    unsigned interval()const noexcept{for(const auto& [key,state]:pairs_)if(state.mask&&state.mask->active)return 1;return 4;}
    static glm::vec3 xyz(physx::PxVec4 p){return {p.x,p.y,p.z};}
    static Embedding embed(BodyState& body,unsigned collisionTet,glm::dvec4 weights){
        physx::PxU32 tet=0;physx::PxVec4 bary;physx::PxDeformableVolumeExt::convertCollisionToSimulationTet(body.body.GetActor(),collisionTet,{float(weights.x),float(weights.y),float(weights.z),float(weights.w)},tet,bary);
        if(tet>=body.simulationTets.size())throw std::runtime_error("Invalid soft-body collision embedding.");
        return {body.simulationTets[tet],{bary.x,bary.y,bary.z,bary.w}};
    }
    static void collect(BodyState& source,BodyState& target,std::vector<Contact>& contacts,bool reverse,float thickness,glm::vec3 preferred){
        struct Sample{unsigned tet;glm::dvec4 weights;};std::vector<Sample> samples;std::vector<bool> used(source.state.collision.size(),false);std::map<std::array<unsigned,2>,bool> edges;
        for(const auto& face:source.paths.faces){const auto& tet=source.collisionTets[face.tet];for(auto v:face.ids)if(!used[v]){used[v]=true;glm::dvec4 weights(0);for(unsigned k=0;k<4;++k)if(tet[k]==v)weights[k]=1;samples.push_back({face.tet,weights});}
            for(unsigned k=0;k<3;++k){auto x=face.ids[k],y=face.ids[(k+1)%3];std::array<unsigned,2> edge{std::min(x,y),std::max(x,y)};if(!edges.emplace(edge,true).second)continue;glm::dvec4 weights(0);for(unsigned m=0;m<4;++m)if(tet[m]==x||tet[m]==y)weights[m]=.5;samples.push_back({face.tet,weights});}
        }
        // Interior samples allow recovery when the boundary is completely buried.
        const unsigned interiorCount=std::min<unsigned>(32,unsigned(source.collisionTets.size()));for(unsigned i=0;i<interiorCount;++i)samples.push_back({i*unsigned(source.collisionTets.size())/interiorCount,glm::dvec4(.25)});
        const std::size_t budget=192;const std::size_t step=std::max<std::size_t>(1,(samples.size()+budget-1)/budget);unsigned count=0;
        for(std::size_t i=0;i<samples.size()&&count<64;i+=step){const auto sample=samples[i];const auto& tet=source.collisionTets[sample.tet];Point p(0);for(unsigned k=0;k<4;++k)p+=source.paths.points[tet[k]]*sample.weights[k];
            // A recorded approach side restricts admissible exit faces, keeping
            // deeply overlapped contacts from reversing to the opposite side.
            Paths::Hit hit{};bool found=false;double best=std::numeric_limits<double>::max();for(auto seed:target.paths.containing(p)){Paths::Hit h;if(target.paths.shortest(p,seed,h,Point(preferred))&&h.depth>std::max(.001f,thickness*.015f)){double d=glm::dot(h.point-p,h.point-p);if(d<best){best=d;hit=h;found=true;}}}
            if(!found||glm::dot(glm::vec3(hit.normal),preferred)<.25f)continue;auto a=embed(source,sample.tet,sample.weights),b=embed(target,hit.tet,hit.weights);const glm::vec3 normal(hit.normal);const float margin=std::clamp(thickness*.005f,.0005f,.005f);if(reverse)contacts.push_back({b,a,-normal,margin});else contacts.push_back({a,b,normal,margin});++count;
        }
    }
    static glm::vec3 position(const BodyState& body,const Embedding& e){glm::vec3 p(0);for(unsigned k=0;k<4;++k)p+=xyz(body.state.simulation[e.ids[k]])*e.weights[k];return p;}
    static float inverseMass(const BodyState& body,const Embedding& e){float w=0;for(unsigned k=0;k<4;++k)w+=body.state.simulation[e.ids[k]].w*e.weights[k]*e.weights[k];return w;}
    static void move(BodyState& body,const Embedding&e,glm::vec3 displacement){for(unsigned k=0;k<4;++k){auto& p=body.state.simulation[e.ids[k]];const auto delta=displacement*(p.w*e.weights[k]);p.x+=delta.x;p.y+=delta.y;p.z+=delta.z;}}
    static void preserveAnchors(BodyState& body,const std::vector<physx::PxVec4>& original){
        if(!body.state.isStatic)return;
        for(unsigned pass=0;pass<8;++pass)for(const auto& anchor:body.state.centerAnchors){const auto ids=body.simulationTets[anchor.tetrahedron];glm::vec3 delta(0);float inverse=0;for(auto id:ids){delta+=(xyz(body.state.simulation[id])-xyz(original[id]))*.25f;inverse+=body.state.simulation[id].w*.0625f;}if(inverse<1e-12f)continue;for(auto id:ids){auto& p=body.state.simulation[id];const auto d=delta*(p.w*.25f/inverse);p.x-=d.x;p.y-=d.y;p.z-=d.z;}}
    }
    static bool project(PhysicsWorld& world,BodyState& a,BodyState& b,const std::vector<Contact>& contacts,float thickness,float dt){
        const auto oldA=a.state.simulation,oldB=b.state.simulation;const float limit=thickness*.12f;
        for(unsigned pass=0;pass<6;++pass){for(const auto& c:contacts){const float value=glm::dot(position(a,c.a)-position(b,c.b),c.normal)-c.margin;if(value>=0)continue;const float w=inverseMass(a,c.a)+inverseMass(b,c.b);if(w<1e-12f)continue;const auto impulse=c.normal*(std::min(-value*.35f,limit)/w);move(a,c.a,impulse);move(b,c.b,-impulse);}
            for(auto pair:{std::pair{&a,&oldA},std::pair{&b,&oldB}}){
                // Spread a local contact correction through elastic neighbors,
                // preserving mass-weighted displacement instead of moving the
                // actor as a rigid block or crushing a single tetrahedron.
                for(unsigned smooth=0;smooth<4;++smooth)for(const auto& ids:pair.first->simulationTets)for(unsigned x=0;x<4;++x)for(unsigned y=x+1;y<4;++y){auto& p=pair.first->state.simulation[ids[x]];auto& q=pair.first->state.simulation[ids[y]];const float w=p.w+q.w;if(w<1e-12f)continue;const auto dp=xyz(p)-xyz((*pair.second)[ids[x]]),dq=xyz(q)-xyz((*pair.second)[ids[y]]);const auto correction=(dq-dp)*(.2f/w);p.x+=correction.x*p.w;p.y+=correction.y*p.w;p.z+=correction.z*p.w;q.x-=correction.x*q.w;q.y-=correction.y*q.w;q.z-=correction.z*q.w;}
                for(std::size_t i=0;i<pair.second->size();++i){auto& p=pair.first->state.simulation[i];auto d=xyz(p)-xyz((*pair.second)[i]);const float distance=glm::length(d);if(distance>limit){auto q=xyz((*pair.second)[i])+d*(limit/distance);p.x=q.x;p.y=q.y;p.z=q.z;}}preserveAnchors(*pair.first,*pair.second);}
        }
        const bool changedA=commit(world,a,oldA,dt),changedB=commit(world,b,oldB,dt);return changedA||changedB;
    }
    static bool commit(PhysicsWorld& world,BodyState& body,const std::vector<physx::PxVec4>& original,float dt){
        std::vector<glm::vec3> deltas(original.size());float maximum=0;
        for(std::size_t i=0;i<original.size();++i){auto delta=xyz(body.state.simulation[i])-xyz(original[i]);const float length=glm::length(delta);
            if(length>1e-7f){auto p=xyz(original[i]);physx::PxRaycastBuffer hit;physx::PxQueryFilterData filter(physx::PxQueryFlag::eSTATIC|physx::PxQueryFlag::eDYNAMIC);auto direction=delta/length;
                if(world.GetScene().raycast({p.x,p.y,p.z},{direction.x,direction.y,direction.z},length,hit,physx::PxHitFlag::eDEFAULT,filter)&&hit.hasBlock)delta*=std::max(0.f,(hit.block.distance-.001f)/length);
            }deltas[i]=delta;maximum=std::max(maximum,glm::length(delta));
        }
        if(maximum<1e-6f)return false;
        // Rigid clipping and local projections must not displace fixed centers.
        for(std::size_t i=0;i<original.size();++i){auto p=xyz(original[i])+deltas[i];body.state.simulation[i]=physx::PxVec4(p.x,p.y,p.z,original[i].w);}preserveAnchors(body,original);
        float alpha=1;
        for(unsigned iteration=0;iteration<10;++iteration){bool valid=true;for(const auto& ids:body.simulationTets){glm::vec3 old[4],next[4];for(unsigned k=0;k<4;++k){old[k]=xyz(original[ids[k]]);next[k]=old[k]+(xyz(body.state.simulation[ids[k]])-old[k])*alpha;}const float before=glm::determinant(glm::mat3(old[1]-old[0],old[2]-old[0],old[3]-old[0])),after=glm::determinant(glm::mat3(next[1]-next[0],next[2]-next[0],next[3]-next[0]));if(std::abs(before)>1e-12f&&(after/before<.5f||after/before>2.f)){valid=false;break;}}if(valid)break;alpha*=.5f;}
        if(alpha<.002f)return false;
        for(std::size_t i=0;i<original.size();++i){auto d=(xyz(body.state.simulation[i])-xyz(original[i]))*alpha;const auto p=xyz(original[i])+d;body.state.simulation[i]=physx::PxVec4(p.x,p.y,p.z,original[i].w);auto dv=d/dt;const float speed=glm::length(dv);if(speed>1.f)dv/=speed;auto v=xyz(body.state.velocity[i])+dv;body.state.velocity[i]=physx::PxVec4(v.x,v.y,v.z,body.state.velocity[i].w);}
        body.body.ApplyContactState(body.state);return true;
    }
};
}

