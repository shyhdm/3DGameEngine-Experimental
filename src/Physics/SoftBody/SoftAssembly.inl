// Included after SoftBody: persistent material-space bonds survive editor undo.
inline void SoftBody::AssemblyLink::clear() {
    for(int side=0;side<2;++side)if(hingeActors[side])restoredHingePose[side]=hingeActors[side]->getGlobalPose();
    if(rigidJoint){rigidJoint->release();rigidJoint=nullptr;}
    if(hingeJoint){hingeJoint->release();hingeJoint=nullptr;}
    for(auto& value:hingeAttachments)if(value){value->release();value=nullptr;}
    for(auto& value:hingeActors)if(value){value->release();value=nullptr;}
    if(attachment){attachment->release();attachment=nullptr;}
}
inline void SoftBody::AssemblyLink::rebuild() {
    if(!body[0]||!body[1])return;
    const auto scene=[&](int i){return endpoint(i)?endpoint(i)->getScene():body[i]->actor_->getScene();};
    if(!scene(0)||scene(0)!=scene(1))return;
    using namespace physx;
    if(endpoint(0)&&endpoint(1)&&endpoint(0)->is<PxRigidStatic>()&&endpoint(1)->is<PxRigidStatic>())return;
    if(hingeChild>=0)rebuildHinge();
    else if(!attachment&&!rigidJoint&&!indices[0].empty()) {
        if(endpoint(0)&&endpoint(1)) {
            const auto world=endpoint(0)->getGlobalPose()*PxTransform(rigidCoords[0][0].getXYZ());
            rigidJoint=PxD6JointCreate(*body[0]->state_->context->physics,endpoint(0),endpoint(0)->getGlobalPose().getInverse()*world,endpoint(1),endpoint(1)->getGlobalPose().getInverse()*world);
            if(!rigidJoint)throw std::runtime_error("Cannot connect rigid assembly endpoints.");
        } else {
            PxDeformableAttachmentData desc;
            for(int i=0;i<2;++i){
                if(auto* rigid=endpoint(i)) {
                    desc.actor[i]=rigid;desc.type[i]=PxDeformableAttachmentTargetType::eRIGID;
                    desc.coords[i].data=rigidCoords[i].data();desc.coords[i].count=static_cast<PxU32>(rigidCoords[i].size());
                } else {
                    desc.actor[i]=body[i]->actor_.get();desc.type[i]=PxDeformableAttachmentTargetType::eTETRAHEDRON;
                    desc.indices[i].data=indices[i].data();desc.indices[i].count=static_cast<PxU32>(indices[i].size());
                    desc.coords[i].data=weights[i].data();desc.coords[i].count=static_cast<PxU32>(weights[i].size());
                }
            }
            attachment=body[0]->state_->context->physics->createDeformableAttachment(desc);
            if(!attachment)throw std::runtime_error("Cannot create assembly attachment.");
        }
    }

}
inline std::size_t SoftBody::AssemblyBondCount()const {
    return std::count_if(assemblyLinks_.begin(),assemblyLinks_.end(),[](const auto& link){return link->attachment!=nullptr||link->hingeJoint!=nullptr||link->rigidJoint!=nullptr;});
}
inline bool SoftBody::HasFixedAssemblyBond(const SoftBody& other)const {
    for(const auto& link:assemblyLinks_)if(link->hingeChild<0&&
        ((link->body[0]==this&&link->body[1]==&other)||(link->body[1]==this&&link->body[0]==&other)))return true;
    return false;
}
inline float SoftBody::AssemblyError() {
    float error=0;
    for(const auto& link:assemblyLinks_)if(link->attachment||link->hingeJoint||link->rigidJoint){
        auto a=link->body[0]->capture(),b=link->body[1]->capture();
        const auto point=[&](int side,std::size_t k,const Snapshot& state){
            if(auto* rigid=link->endpoint(side)){const auto p=rigid->getGlobalPose().transform(link->rigidCoords[side][k].getXYZ());return glm::vec3(p.x,p.y,p.z);}
            const auto* mesh=link->body[side]->actor_->getSimulationMesh();const auto* raw=mesh->getTetrahedrons();
            const bool shorts=mesh->getTetrahedronMeshFlags().isSet(physx::PxTetrahedronMeshFlag::e16_BIT_INDICES);
            glm::vec3 p(0);const auto w=link->weights[side][k];const float weights[]={w.x,w.y,w.z,w.w};
            for(unsigned j=0;j<4;++j){const auto index=link->indices[side][k]*4+j;const auto v=shorts?static_cast<const physx::PxU16*>(raw)[index]:static_cast<const physx::PxU32*>(raw)[index];const auto q=state.simulation[v];p+=weights[j]*glm::vec3(q.x,q.y,q.z);}return p;};
        if(link->hingeJoint){
            const auto frame=[&](int side){return link->endpoint(side)?link->endpoint(side)->getGlobalPose()*link->rigidHingeFrame[side]:link->hingeActors[side]->getGlobalPose();};
            for(int side=0;side<2;++side)for(std::size_t k=0;k<link->indices[side].size();++k){
                const auto target=frame(side).transform(link->hingeCoords[side][k].getXYZ());
                error=std::max(error,glm::length(point(side,k,side==0?a:b)-glm::vec3(target.x,target.y,target.z)));
            }
            error=std::max(error,(frame(0).p-frame(1).p).magnitude());
        }else for(std::size_t k=0;k<link->indices[0].size();++k)error=std::max(error,glm::length(point(0,k,a)-point(1,k,b)));
    }return error;
}
inline void SoftBody::ConnectAssembly(std::span<SoftBody*> bodies,std::span<const std::pair<std::size_t,std::size_t>> authored,std::span<const AssemblyHinge> hinges,std::optional<std::size_t> rigidAnchor) {
    using namespace physx;
    if(bodies.size()<2)return;
    if(rigidAnchor&&*rigidAnchor>=bodies.size())throw std::invalid_argument("Invalid assembly anchor.");
    struct Tet {std::array<glm::dvec3,4> p;glm::dmat3 inverse;glm::dvec3 low,high;};
    struct Volume {std::vector<Tet> simulation;glm::dvec3 low,high;};
    std::vector<Volume> volumes;std::set<SoftBody*> unique;
    for(auto* body:bodies)if(!body||!unique.insert(body).second)throw std::invalid_argument("Invalid soft assembly endpoints.");
    const auto tets=[](const PxTetrahedronMesh& mesh,const std::vector<PxVec4>& points){
        std::vector<Tet> result;const auto* raw=mesh.getTetrahedrons();const bool shorts=mesh.getTetrahedronMeshFlags().isSet(PxTetrahedronMeshFlag::e16_BIT_INDICES);
        for(PxU32 t=0;t<mesh.getNbTetrahedrons();++t){Tet tet;tet.low=glm::dvec3(DBL_MAX);tet.high=-tet.low;
            for(unsigned k=0;k<4;++k){const auto i=t*4+k;const auto v=shorts?static_cast<const PxU16*>(raw)[i]:static_cast<const PxU32*>(raw)[i];auto p=points[v];tet.p[k]={p.x,p.y,p.z};tet.low=glm::min(tet.low,tet.p[k]);tet.high=glm::max(tet.high,tet.p[k]);}
            const glm::dmat3 basis(tet.p[0]-tet.p[3],tet.p[1]-tet.p[3],tet.p[2]-tet.p[3]);tet.inverse=glm::inverse(basis);result.push_back(tet);
        }return result;
    };
    for(auto* body:bodies){if(body->state_!=bodies[0]->state_||!body->assemblyLinks_.empty())throw std::invalid_argument("Invalid soft assembly.");
        auto state=body->capture();auto [low,high]=body->GetBounds();volumes.push_back({tets(*body->actor_->getSimulationMesh(),state.simulation),low,high});}
    struct Binding {PxU32 tet=0;glm::dvec4 weights{0};glm::dvec3 point{0};double distance=DBL_MAX;};
    const auto bind=[](const std::vector<Tet>& mesh,glm::dvec3 point){Binding best;
        for(std::size_t i=0;i<mesh.size();++i){const auto& t=mesh[i];const auto xyz=t.inverse*(point-t.p[3]);glm::dvec4 w(xyz,1-xyz.x-xyz.y-xyz.z);
            if(!std::isfinite(w.x)||!std::isfinite(w.y)||!std::isfinite(w.z)||!std::isfinite(w.w))continue;
            w=glm::max(w,glm::dvec4(0));w/=w.x+w.y+w.z+w.w;
            auto p=t.p[0]*w.x+t.p[1]*w.y+t.p[2]*w.z+t.p[3]*w.w;const auto d=glm::dot(p-point,p-point);
            if(d<best.distance){best={static_cast<PxU32>(i),w,p,d};if(d<1e-14)break;}
        }if(best.distance==DBL_MAX)throw std::runtime_error("Cannot bind soft assembly seam.");return best;
    };
    // Preserve explicit fixed-parent edges, then connect otherwise unlinked nodes
    // by proximity. Exported models often express a single rigid assembly only
    // through a common root, without per-part joints.
    std::vector<std::size_t> component(bodies.size());for(std::size_t i=0;i<bodies.size();++i)component[i]=i;
    std::set<std::pair<std::size_t,std::size_t>> edges;
    const auto join=[&](std::size_t a,std::size_t b){if(a==b||a>=bodies.size()||b>=bodies.size())throw std::invalid_argument("Invalid assembly edge.");if(a>b)std::swap(a,b);edges.emplace(a,b);const auto old=component[b],next=component[a];for(auto& c:component)if(c==old)c=next;};
    for(auto [a,b]:authored)join(a,b);
    std::vector<int> motion(bodies.size(),-1);
    for(std::size_t h=0;h<hinges.size();++h){const auto& hinge=hinges[h];
        if(hinge.child>=bodies.size()||!std::isfinite(hinge.lower)||!std::isfinite(hinge.upper)||hinge.lower>=hinge.upper||hinge.lower<=-180||hinge.upper>=180)throw std::invalid_argument("Invalid soft hinge.");
        for(std::size_t i=0;i<bodies.size();++i)if(component[i]==component[hinge.child]){if(motion[i]>=0)throw std::invalid_argument("Conflicting hinge groups.");motion[i]=static_cast<int>(h);}
    }
    // Attach lighter parts to an already connected heavier support. A plain
    // nearest-neighbor tree can put an entire chassis load through a tiny screw.
    std::vector<std::size_t> order;for(std::size_t i=0;i<bodies.size();++i)if(!rigidAnchor||i!=*rigidAnchor)order.push_back(i);
    std::stable_sort(order.begin(),order.end(),[&](auto a,auto b){return bodies[a]->GetMass()>bodies[b]->GetMass();});
    for(std::size_t child=1;child<order.size();++child){const auto b=order[child];if(component[b]==component[order[0]])continue;
        double best=DBL_MAX;std::size_t parent=order[0];
        for(std::size_t k=0;k<child;++k){const auto a=order[k];if(motion[a]!=motion[b])continue;const auto& x=volumes[a];const auto& y=volumes[b];
            const auto gap=glm::max(glm::max(x.low-y.high,y.low-x.high),glm::dvec3(0));const auto centers=(x.low+x.high-y.low-y.high)*.5;
            const double cost=glm::dot(gap,gap)+glm::dot(centers,centers)*.001;
            if(cost<best){best=cost;parent=a;}}
        if(best!=DBL_MAX)join(parent,b);
    }
    std::map<std::pair<std::size_t,std::size_t>,std::size_t> hingeEdges;
    for(std::size_t h=0;h<hinges.size();++h){const auto& hinge=hinges[h];const glm::dvec3 point(hinge.parentFrame.p.x,hinge.parentFrame.p.y,hinge.parentFrame.p.z);
        double best=DBL_MAX;std::size_t parent=bodies.size();
        for(std::size_t i=0;i<bodies.size();++i)if(motion[i]<0&&(!rigidAnchor||i!=*rigidAnchor)){const auto bound=bind(volumes[i].simulation,point);const auto delta=(volumes[i].low+volumes[i].high)*.5-point;
            const double cost=bound.distance+glm::dot(delta,delta)*1e-6;
            if(cost<best){best=cost;parent=i;}}
        if(parent==bodies.size())throw std::runtime_error("Soft hinge has no supporting frame mesh.");
        join(parent,hinge.child);hingeEdges.emplace(std::minmax(parent,hinge.child),h);
    }
    // Tiny trim pieces can be hundreds of thousands of times lighter than the
    // chassis. Bound the solver mass ratio while preserving total assembly mass.
    double totalMass=0,adjustedMass=0;float maximumMass=0;
    for(auto* body:bodies){totalMass+=body->GetMass();maximumMass=std::max(maximumMass,body->GetMass());}
    const float minimumMass=maximumMass/1000.f;
    for(auto* body:bodies)adjustedMass+=std::max(body->GetMass(),minimumMass);
    for(auto* body:bodies)body->SetMass(static_cast<float>(std::max(body->GetMass(),minimumMass)*totalMass/adjustedMass));
    // Reserve the high half of family IDs for soft assemblies, separate from
    // ordinary rigid-prefab IDs. Filtering skips sibling contact generation.
    static std::atomic<std::uint64_t> nextFamily{std::uint64_t(1)<<63};
    const auto family=nextFamily.fetch_add(1,std::memory_order_relaxed);
    if(!(family&(std::uint64_t(1)<<63)))throw std::overflow_error("Soft assembly family IDs exhausted.");
    const auto token=std::make_shared<std::uint64_t>(family);std::vector<std::shared_ptr<AssemblyLink>> prepared;
    for(std::size_t a=0;a<bodies.size();++a)for(std::size_t b=a+1;b<bodies.size();++b){
        const auto& x=volumes[a];const auto& y=volumes[b];const auto low=glm::max(x.low,y.low),high=glm::min(x.high,y.high);
        const bool connected=edges.contains({a,b});if(!connected)continue;

        auto link=std::make_shared<AssemblyLink>();link->body[0]=bodies[a];link->body[1]=bodies[b];
        if(const auto it=hingeEdges.find({a,b});it!=hingeEdges.end()){
            const auto& hinge=hinges[it->second];link->hingeChild=hinge.child==a?0:1;link->hingeLower=hinge.lower;link->hingeUpper=hinge.upper;
            const auto size=volumes[hinge.child].high-volumes[hinge.child].low;const double length=std::max({size.x,size.y,size.z})*.2;
            const PxVec3 offsets[]={{float(-length),float(-length*.2),0},{float(length),float(-length*.2),0},{float(-length),float(length*.2),0},{float(length),float(length*.2),0}};
            for(int side=0;side<2;++side){const auto frame=side==link->hingeChild?hinge.childFrame:hinge.parentFrame;const auto& volume=side==0?x:y;
                for(auto offset:offsets){const auto target=frame.transform(offset);const auto p=bind(volume.simulation,{target.x,target.y,target.z});const auto w=p.weights;
                    link->indices[side].push_back(p.tet);link->weights[side].emplace_back(float(w.x),float(w.y),float(w.z),float(w.w));
                    const auto local=frame.transformInv(PxVec3(float(p.point.x),float(p.point.y),float(p.point.z)));link->hingeCoords[side].emplace_back(local,0.f);}
                const auto u=link->hingeCoords[side][1].getXYZ()-link->hingeCoords[side][0].getXYZ(),v=link->hingeCoords[side][2].getXYZ()-link->hingeCoords[side][0].getXYZ();
                if(u.cross(v).magnitudeSquared()<1e-14f)throw std::runtime_error("Hinge anchor region is degenerate.");
            }
        }else if(connected){
            const auto center=(low+high)*.5;const auto extent=glm::max(high-low,glm::dvec3(0));
            // Four distributed material-space anchors prevent a single-point hinge.
            const glm::dvec3 offsets[]={{-.2,-.2,-.2},{.2,.2,-.2},{.2,-.2,.2},{-.2,.2,.2}};
            for(auto offset:offsets){auto target=center+offset*extent;Binding p,q;
                for(int iteration=0;iteration<12;++iteration){p=bind(x.simulation,target);q=bind(y.simulation,p.point);target=(p.point+q.point)*.5;}
                p=bind(x.simulation,target);q=bind(y.simulation,target);
                const Binding pair[]={p,q};for(int side=0;side<2;++side){link->indices[side].push_back(pair[side].tet);const auto w=pair[side].weights;link->weights[side].emplace_back(float(w.x),float(w.y),float(w.z),float(w.w));}
            }
        }
        // Collision exclusion is handled once per actor by the family shader.
        link->rebuild();prepared.push_back(std::move(link));
    }
    for(auto* body:bodies){body->assemblyLinks_.reserve(prepared.size());body->assemblyToken_=token;body->SetCollisionFamily(family);}
    for(auto& link:prepared)for(auto* body:link->body)body->assemblyLinks_.push_back(link);
}

inline void SoftBody::AssemblyLink::rebuildHinge() {
    using namespace physx;
    if(hingeJoint)return;
    try {
    for(int side=0;side<2;++side){
        if(endpoint(side))continue;
        auto state=body[side]->capture();const auto* mesh=body[side]->actor_->getSimulationMesh();const auto* raw=mesh->getTetrahedrons();
        const bool shorts=mesh->getTetrahedronMeshFlags().isSet(PxTetrahedronMeshFlag::e16_BIT_INDICES);
        std::vector<PxVec3> points;
        for(std::size_t k=0;k<indices[side].size();++k){PxVec3 point(0);const auto w=weights[side][k];const float ws[]={w.x,w.y,w.z,w.w};
            for(unsigned j=0;j<4;++j){const auto offset=indices[side][k]*4+j;const auto v=shorts?static_cast<const PxU16*>(raw)[offset]:static_cast<const PxU32*>(raw)[offset];point+=state.simulation[v].getXYZ()*ws[j];}points.push_back(point);}
        // Refit from material-space anchors so moves and undo restore the angle
        // from the actual deformed mesh, rather than an obsolete rigid pose.
        const auto basis=[](PxVec3 a,PxVec3 b){
            if(!a.isFinite()||!b.isFinite()||a.magnitudeSquared()<1e-14f)throw std::runtime_error("Collapsed soft hinge region.");
            a.normalize();b-=a*a.dot(b);
            if(b.magnitudeSquared()<1e-14f)throw std::runtime_error("Collapsed soft hinge region.");
            b.normalize();return PxMat33(a,b,a.cross(b));};
        const auto local=basis(hingeCoords[side][1].getXYZ()-hingeCoords[side][0].getXYZ(),hingeCoords[side][2].getXYZ()-hingeCoords[side][0].getXYZ());
        const auto current=basis(points[1]-points[0],points[2]-points[0]);
        const PxQuat rotation(current*local.getTranspose());
        const PxTransform pose=restoredHingePose[side].value_or(PxTransform(points[0]-rotation.rotate(hingeCoords[side][0].getXYZ()),rotation.getNormalized()));
        auto& physics=*body[side]->state_->context->physics;
        hingeActors[side]=physics.createRigidDynamic(pose);if(!hingeActors[side])throw std::runtime_error("Cannot create soft hinge frame.");
        auto* actor=hingeActors[side];const float mass=std::max(.001f,body[side]->GetMass()*.1f);
        actor->setMass(mass);actor->setMassSpaceInertiaTensor(PxVec3(mass*.1f));
        actor->setActorFlag(PxActorFlag::eDISABLE_GRAVITY,true);body[side]->actor_->getScene()->addActor(*actor);
        PxDeformableAttachmentData desc;desc.actor[0]=body[side]->actor_.get();desc.type[0]=PxDeformableAttachmentTargetType::eTETRAHEDRON;
        desc.indices[0].data=indices[side].data();desc.indices[0].count=static_cast<PxU32>(indices[side].size());
        desc.coords[0].data=weights[side].data();desc.coords[0].count=static_cast<PxU32>(weights[side].size());
        desc.actor[1]=actor;desc.type[1]=PxDeformableAttachmentTargetType::eRIGID;
        desc.coords[1].data=hingeCoords[side].data();desc.coords[1].count=static_cast<PxU32>(hingeCoords[side].size());
        hingeAttachments[side]=physics.createDeformableAttachment(desc);
        if(!hingeAttachments[side])throw std::runtime_error("Cannot attach soft hinge region.");
    }
    const int parent=1-hingeChild;
    hingeJoint=PxD6JointCreate(*body[0]->state_->context->physics,endpoint(parent)?endpoint(parent):hingeActors[parent],endpoint(parent)?rigidHingeFrame[parent]:PxTransform(PxIdentity),endpoint(hingeChild)?endpoint(hingeChild):hingeActors[hingeChild],endpoint(hingeChild)?rigidHingeFrame[hingeChild]:PxTransform(PxIdentity));
    if(!hingeJoint)throw std::runtime_error("Cannot create soft hinge joint.");
    hingeJoint->setMotion(PxD6Axis::eTWIST,PxD6Motion::eLIMITED);
    hingeJoint->setTwistLimit(PxJointAngularLimitPair(glm::radians(hingeLower),glm::radians(hingeUpper)));
    restoredHingePose[0].reset();restoredHingePose[1].reset();
    }catch(...){clear();throw;}
}
inline std::vector<physx::PxD6Joint*> SoftBody::AssemblyHinges()const {
    std::vector<physx::PxD6Joint*> result;
    for(const auto& link:assemblyLinks_)if(link->hingeJoint&&link->body[link->hingeChild]==this)result.push_back(link->hingeJoint);
    return result;
}

inline physx::PxRigidActor* SoftBody::AssemblyLink::endpoint(int side) const {
    return body[side]&&body[side]->rigidReplacement_?const_cast<physx::PxRigidActor*>(body[side]->rigidReplacement_->GetActor()):nullptr;
}
inline void SoftBody::SetRigidReplacement(RigidBody* replacement,bool retainBindings) {
    using namespace physx;
    if(rigidReplacement_==replacement)return;
    for(auto& link:assemblyLinks_)link->clear();
    if(rigidReplacement_)rigidReplacement_->actorChange={};
    rigidReplacement_=replacement;
    if(replacement) {
        if(assemblyToken_)replacement->SetCollisionFamily(*assemblyToken_);
        if(!retainBindings){
        const auto state=capture();const auto* mesh=actor_->getSimulationMesh();const auto* raw=mesh->getTetrahedrons();
        const bool shorts=mesh->getTetrahedronMeshFlags().isSet(PxTetrahedronMeshFlag::e16_BIT_INDICES);
        const auto inverse=replacement->GetActor()->getGlobalPose().getInverse();
        for(auto& link:assemblyLinks_){const int side=link->body[0]==this?0:1;auto& coords=link->rigidCoords[side];coords.clear();
            for(std::size_t k=0;k<link->indices[side].size();++k){PxVec3 point(0);const auto w=link->weights[side][k];const float weights[]={w.x,w.y,w.z,w.w};
                for(unsigned j=0;j<4;++j){const auto offset=link->indices[side][k]*4+j;const auto index=shorts?static_cast<const PxU16*>(raw)[offset]:static_cast<const PxU32*>(raw)[offset];point+=state.simulation[index].getXYZ()*weights[j];}
                coords.emplace_back(inverse.transform(point),0.f);
            }
            if(link->restoredHingePose[side])link->rigidHingeFrame[side]=inverse**link->restoredHingePose[side];
        }
        }
        replacement->actorChange=[this](int event){
            if(event!=1){for(auto& link:assemblyLinks_)link->clear();if(event==2)rigidReplacement_=nullptr;}
            else for(auto& link:assemblyLinks_)link->rebuild();
        };
    }
    for(auto& link:assemblyLinks_)link->rebuild();
}

inline std::optional<std::pair<float,float>> SoftBody::AssemblyHingeLimits()const {
    for(const auto& link:assemblyLinks_)if(link->hingeChild>=0&&link->body[link->hingeChild]==this)return std::pair(link->hingeLower,link->hingeUpper);
    return std::nullopt;
}
inline void SoftBody::SetAssemblyHingeLimits(float lower,float upper) {
    if(!std::isfinite(lower)||!std::isfinite(upper)||lower<=-180||upper>=180||lower>=upper)throw std::invalid_argument("Invalid hinge limits.");
    for(auto& link:assemblyLinks_)if(link->hingeChild>=0&&link->body[link->hingeChild]==this){
        link->hingeLower=lower;link->hingeUpper=upper;
        if(link->hingeJoint)link->hingeJoint->setTwistLimit(physx::PxJointAngularLimitPair(glm::radians(lower),glm::radians(upper)));
    }
}
