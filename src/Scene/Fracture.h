#pragma once
#include <set>
namespace engine {
inline void Scene::choosePhysics(Object& o,int type,std::size_t node){
#ifdef ENGINE_BLAST
    fractureError.clear();fractureErrorOwner=0;
#endif
    if(type!=2){setPhysicsType(o,type==1,node);return;}
#ifndef ENGINE_BLAST
    throw std::runtime_error("Blast SDK unavailable");
#else
    auto objects=node==noNode?descendants(o.id()):std::vector<Object*>{};
    objects.insert(objects.begin(),&o);
    for(auto* target:objects){
        auto* mesh=target->meshRenderer.get();
        if(mesh&&mesh->importedModel&&!mesh->fractureSource&&!target->assembly&&mesh->importedModel->indices.size()>BlastPacket::inputLimit)
            throw std::runtime_error("网格超出预切割预算，建议拆分部件");
        if(mesh&&(mesh->groundSlab||mesh->terrainEnabled||
            (mesh->importedModel&&mesh->importedModel->animation)))
            throw std::runtime_error("地形和动画网格暂不支持碎裂");
    }
    setPhysicsType(o,false,node);
    for(auto* target:objects){
        if(target->assembly){
            auto& parts=target->assembly->parts();
            if(node==noNode)target->specialData["fracture"]["all"]=true;
            for(size_t i=0;i<parts.size();++i)if(node==noNode||i==node)
                target->specialData["fracture"][std::to_string(parts[i].node)]=true;
        }else if(target->body&&target->meshRenderer){
            target->specialData["fracture"]["body"]=true;
        }
    }
#endif
}
#ifdef ENGINE_BLAST
namespace fracture {
inline void protectDebris(RigidBody& body){
    // Speculative contacts cover thin convex fragments and angular motion
    // in addition to the ordinary per-body swept CCD.
    auto* actor=const_cast<physx::PxRigidActor*>(body.GetActor());
    if(auto* d=actor->is<physx::PxRigidDynamic>())
        d->setRigidBodyFlag(physx::PxRigidBodyFlag::eENABLE_SPECULATIVE_CCD,true);
}
// The native swept CCD can miss a thin proxy whose local origin is far
// outside its convex hull. Sweep length is only a broad-phase rejection.
// Removing even a small normal velocity every step cancels gravity before
// the solver sees it, leaving no support impulse for Coulomb friction.
inline void sweepDebris(RigidBody& body,float dt,PhysicsWorld& world){
    using namespace physx;
    auto* d=const_cast<PxRigidActor*>(body.GetActor())->is<PxRigidDynamic>();
    if(!d||!d->getScene()||d->isSleeping()||d->getRigidBodyFlags().isSet(PxRigidBodyFlag::eKINEMATIC))return;
    auto v=d->getLinearVelocity();
    auto delta=(v+d->getScene()->getGravity()*dt)*dt;
    const float distance=delta.magnitude();
    if(distance<.035f)return;
    auto direction=delta/distance;
    struct Filter final:PxQueryFilterCallback {
        PxFilterData self;
        PxVec3 direction;
        float length,contactOffset;
        PxQueryHitType::Enum preFilter(const PxFilterData&,const PxShape* shape,const PxRigidActor*,PxHitFlags&)override{
            auto other=shape->getSimulationFilterData();
            if(!shape->getFlags().isSet(PxShapeFlag::eSIMULATION_SHAPE)||
                ((self.word0||self.word1)&&self.word0==other.word0&&self.word1==other.word1&&(self.word2||other.word2)))
                return PxQueryHitType::eNONE;
            return PxQueryHitType::eBLOCK;
        }
        PxQueryHitType::Enum postFilter(const PxFilterData&,const PxQueryHit& queryHit,const PxShape* other,const PxRigidActor*)override{
            // This callback is used only for sweeps. Reject grazing contacts
            // here so a supporting floor cannot hide a wall farther along.
            const auto& hit=static_cast<const PxGeomSweepHit&>(queryHit);
            const float approach=-direction.dot(hit.normal);
            const float overrun=(length-PxMax(0.f,hit.distance))*approach;
            // Let PhysX handle travel inside the contact envelope. Keep a
            // gravity-step margin even on shapes with tiny contact offsets.
            const float envelope=PxClamp(contactOffset+other->getContactOffset(),.005f,.035f);
            return overrun>envelope?PxQueryHitType::eBLOCK:PxQueryHitType::eNONE;
        }
    } filter;
    filter.direction=direction;filter.length=distance;
    const PxQueryFilterData query(PxQueryFlag::eSTATIC|PxQueryFlag::ePREFILTER|PxQueryFlag::ePOSTFILTER);
    float earliest=distance;PxVec3 normal(0.f),point(0.f);
    const PxShape* struck=nullptr;
    body.visitImpactShapes([&](PxShape* shape){
        filter.self=shape->getSimulationFilterData();
        filter.contactOffset=shape->getContactOffset();
        PxSweepBuffer result;
        if(!d->getScene()->sweep(shape->getGeometry(),d->getGlobalPose()*shape->getLocalPose(),
            direction,distance,result,PxHitFlag::eDEFAULT|PxHitFlag::eMTD,query,&filter)||!result.hasBlock)return;
        auto& hit=result.block;
        if(hit.distance<earliest){
            earliest=PxMax(0.f,hit.distance);normal=hit.normal;
            point=hit.flags.isSet(PxHitFlag::ePOSITION)?hit.position:shape->getLocalPose().p;
            if(!hit.flags.isSet(PxHitFlag::ePOSITION))point=d->getGlobalPose().transform(point);
            struck=shape;
        }
    });
    if(earliest<distance){
        const float allowed=PxMax(0.f,earliest-.001f);
        const float removed=-normal.dot(direction)*(distance-allowed)/dt;
        d->setLinearVelocity(v+normal*removed);
        // The safety sweep can stop a fragment before PhysX reports a contact.
        // Account only for the removed normal velocity, with no second force.
        // Share the per-step maximum with onContact so a hit is not counted twice.
        if(body.impactEnabled_&&struck&&removed>3.f&&point.isFinite()){
            auto& impact=world.impactEvents()[struck];
            if(removed>impact.speed)impact={point,normal*(removed*d->getMass()),removed};
        }
    }
}
inline glm::vec3 releaseVelocity(const Impact& impact,float mass){
    // The impactor has already bounced against a fixed support. Use the
    // reduced-mass response, not the full fixed-wall impulse on a thin piece.
    const float impulse=impact.impulse.magnitude();
    const float effectiveMass=impulse/std::max(impact.speed,.001f);
    auto v=impact.impulse/std::max(.001f,mass+effectiveMass);
    return {v.x,v.y,v.z};
}
}
inline void Scene::prepareFractures(){
    for(auto& o:objects_){
        if(o->separatingFromParent){
            // Imported convex proxies may overlap in their REST pose. Keep
            // family filtering until the released piece leaves those proxies.
            auto* parent=findObject(o->fractureOrigin);
            bool overlap=false;
            if(parent&&parent->assembly)o->forEachCollisionBody([&](RigidBody& released){
                auto bounds=released.GetActor()->getWorldBounds(1.01f);
                for(auto& other:parent->assembly->parts()){
                    if(other.body->GetActor()->getWorldBounds(1.01f).intersects(bounds)){overlap=true;break;}
                }
            });
            if(!overlap){
                o->forEachCollisionBody([](RigidBody& body){body.restoreFamilyFilter();});
                o->separatingFromParent=false;
            }
        }
        const bool enabled=o->specialData.contains("fracture");
        if(o->assembly){
            if(!enabled&&!fractureStates.empty())fractureStates.erase(o->id());
            const auto* config=enabled?&o->specialData.at("fracture"):nullptr;
            bool all=config&&config->value("all",false);
            for(auto& part:o->assembly->parts()){
                part.body->watchImpacts(config&&!part.soft&&(all||config->contains(std::to_string(part.node))));
            }
        }else if(o->body){
            bool active=enabled&&breakable(*o)&&o->meshRenderer;
            o->body->watchImpacts(active,active&&o->meshRenderer->fractureSource);
            if(!active){
                if(!fractureStates.empty()){
                    auto it=fractureStates.find(o->id());
                    if(it!=fractureStates.end()){
                        if(it->second.fragment&&o->meshRenderer&&o->meshRenderer->fractureSource==it->second.fragment)
                            it->second.pending={};
                        else fractureStates.erase(it);
                    }
                }
                continue;
            }
            if(o->parentId())continue;
            auto& m=*o->meshRenderer;auto& state=fractureStates[o->id()];
            if(m.fractureSource){
                if(state.fragment!=m.fractureSource){
                    state={};state.fragment=m.fractureSource;
                    state.origin=state.fragment->origin;state.generation=state.fragment->generation;
                    state.asset=state.fragment->subset();
                }
                state.source=m.importedModel.get();state.type=m.model;
            }else if(state.fragment||state.type!=m.model||state.source!=m.importedModel.get()){
                state={};state.type=m.model;state.source=m.importedModel.get();
                state.asset=fractureCache.request(m.model,m.importedModel);
            }
            if(state.asset&&!state.asset->error.empty()){
                fractureErrorOwner=o->id();fractureError=state.asset->error;
                o->specialData.erase("fracture");o->body->watchImpacts(false);
            }
        }
    }
    fractureCache.tick();
}
inline void Scene::queueMember(Object& o,size_t index,const fracture::Impact& hit){
    auto& part=o.assembly->parts()[index];
    auto& local=fractureStates[o.id()].members[part.node];
    if(local.exhausted)return;
    if(!local.asset){
        const auto& model=*o.meshRenderer->importedModel;
        auto source=std::make_shared<ModelData>();
        auto& mesh=*model.nodes.at(part.node).mesh;
        source->vertices=mesh.vertices;source->indices=mesh.indices;
        bakePartGeometry(*source,part.meshTransform);
        for(auto& draw:model.parts)if(draw.node==part.node)source->parts.push_back(draw);
        local.asset=fractureCache.request(ModelType::Imported,source);
    }
    auto pose=part.body->GetActor()->getGlobalPose();
    if(hit.energy()>local.pending.energy()){
        local.pending=hit;
        local.pending.point=pose.transformInv(hit.point);
        local.pending.impulse=pose.q.rotateInv(hit.impulse);
    }
}
inline void Scene::splitBody(Object& o,const fracture::Asset& asset,const fracture::Impact& hit,size_t memberIndex){
    auto* member=memberIndex==noNode?nullptr:&o.assembly->parts().at(memberIndex);
    auto& body=member?*member->body:*o.body;auto p=body.GetProperties();
    auto pose=body.GetActor()->getGlobalPose();auto pt=pose.transformInv(hit.point);
    glm::vec3 point(pt.x,pt.y,pt.z);
    auto& owner=fractureStates.at(o.id());
    BreakState work;
    auto& state=member?work:owner;
    auto* local=member?&owner.members.at(member->node):nullptr;
    if(local){
        work.asset=local->asset;work.fragment=local->fragment;
        if(work.fragment)work.generation=work.fragment->generation;
        if(local->saved){
            work.family=std::make_shared<fracture::Family>(*local->saved);
            work.actor=work.family->first;
        }
    }
    // Capture the lazy graph transition too. On a detached part the previous
    // history entry has no native actor until the first damage arrives.
    const bool activating=!member&&o.fractureOrigin&&!state.family;
    auto commit=activating?beginFractureEdit(o):std::function<void()>{};
    if(!state.family){
        std::vector<glm::vec3> centers;
        for(auto& part:asset.pieces)centers.push_back(part.center);
        state.family=std::make_shared<fracture::Family>(centers,asset.edges,&asset,p.scale);
        state.actor=state.family->first;
    }
    unsigned nearest=0;float nearestDistance=FLT_MAX;
    if(!activating)commit=beginFractureEdit(o);
    auto actors=fracture::impact(*state.family,state.actor,point,state.origin,p.scale,hit.energy(),o.meshRenderer->material.id);
    if(actors.empty()){
        if(local)local->saved=std::make_shared<fracture::Family::Snapshot>(state.family->save(state.actor));
        if(activating&&commit)commit();
        return;
    }
    std::vector<std::vector<unsigned>> groups;
    float total=0;
    for(auto* actor:actors){
        auto& group=groups.emplace_back(fracture::Family::nodes(actor));
        if(group.empty())throw std::runtime_error("Empty Blast actor");
        for(auto i:group){
            total+=asset.pieces.at(i).volume;
            // Locate the contact island for recoil and dynamic impulse redistribution.
            if(p.isStatic||member){
                auto delta=(asset.pieces[i].center-state.origin)*p.scale-point;
                auto distance=glm::dot(delta,delta);
                if(distance<nearestDistance){nearestDistance=distance;nearest=i;}
            }
        }
    }
    std::vector<std::unique_ptr<Object>> debris;
    std::vector<std::pair<Object::Id,BreakState>> children;
    glm::quat q(pose.q.w,pose.q.x,pose.q.y,pose.q.z);
    auto com=pose.p;
    if(auto* d=body.GetActor()->is<physx::PxRigidDynamic>())com=pose.transform(d->getCMassLocalPose().p);
    const bool supported=p.isStatic&&o.specialData.at("fracture").value("supported",false);
    auto support=groups.end();
    if(member){
        // Keep the largest island on the existing hinge/fixed actor.
        support=std::max_element(groups.begin(),groups.end(),[&](const auto& a,const auto& b){
            auto volumeOf=[&](const auto& g){float v=0;for(auto i:g)v+=asset.pieces[i].volume;return v;};
            return volumeOf(a)<volumeOf(b);
        });
        // Publish the retained mesh only after all siblings have read the old slots.
        std::swap(actors.at(support-groups.begin()),actors.back());
        std::iter_swap(support,groups.end()-1);support=groups.end()-1;
    }else if(supported){
        float best=0;
        for(auto it=groups.begin();it!=groups.end();++it){
            if(std::find(it->begin(),it->end(),nearest)!=it->end())continue;
            float size=0;
            for(auto i:*it)size+=asset.pieces[i].volume;
            if(it->size()>1&&size>best){support=it;best=size;}
        }
    }
    glm::vec3 transferred(0);
    float retainedMass=0;
    if(member&&!p.isStatic)for(auto i:*support)retainedMass+=p.mass*(asset.pieces[i].volume/total);
    for(auto& group:groups){
        float volume=0;glm::vec3 center(0);
        for(auto i:group){auto& part=asset.pieces.at(i);volume+=part.volume;center+=part.center*part.volume;}
        const bool keep=member&& &group==&*support;
        if(keep)center=glm::vec3(0);else center/=volume;
        auto model=std::make_shared<ModelData>();auto hulls=std::make_shared<ConvexDecomposition::Hulls>();
        const auto& source=*o.meshRenderer;
        const bool slots=source.importedModel&&!source.importedModel->parts.empty();
        std::map<unsigned,std::shared_ptr<ModelData>> surfaces;
        // Blast labels both sides of a Voronoi interface with opposite signed IDs.
        std::set<int> cuts;
        for(auto i:group)for(auto& f:asset.pieces[i].faces)if(f.cut)cuts.insert(f.cut);
        for(auto i:group){
            auto& hull=hulls->emplace_back();auto& piece=asset.pieces.at(i);
            auto& vertices=piece.mesh->vertices;
            hull.reserve(vertices.size());
            for(const auto& v:vertices){
                hull.push_back(v.position-center);
                if(piece.shellDepth>0&&glm::length(v.normal)>.1f)
                    hull.push_back(v.position-center-glm::normalize(v.normal)*piece.shellDepth);
            }
            for(size_t j=0;j<piece.faces.size();++j){
                auto f=piece.faces[j];
                if(f.cut&&cuts.contains(-f.cut))continue;
                auto& target=surfaces[f.slot];
                if(!target)target=slots?std::make_shared<ModelData>():model;
                for(size_t k=0;k<3;++k){
                    auto v=vertices[3*j+k];v.position-=center;
                    target->indices.push_back(unsigned(target->vertices.size()));target->vertices.push_back(v);
                }
            }
        }
        std::vector<unsigned> slotIds;
        std::vector<MaterialSlot> materials;
        if(slots){
            for(auto& [key,surface]:surfaces){
                size_t index=key;
                if(state.fragment&&!state.fragment->slotIds.empty()){
                    const auto& ids=state.fragment->slotIds;
                    index=std::find(ids.begin(),ids.end(),key)-ids.begin();
                }
                if(member){
                    auto& draws=source.importedModel->parts;
                    size_t ordinal=0,k=0;
                    for(;k<draws.size();++k)if(draws[k].node==member->node&&ordinal++==index)break;
                    index=k;
                }
                const auto& part=source.importedModel->parts.at(index);
                auto slot=index<source.materialSlots.size()?source.materialSlots[index]:MaterialSlot{part.material,part.color,source.surface};
                slotIds.push_back(key);materials.push_back(slot);
                auto& draw=model->parts.emplace_back();draw.mesh=surface;draw.color=slot.color;
                draw.material=slot.material;draw.variants=part.variants;
                auto base=unsigned(model->vertices.size());
                model->vertices.insert(model->vertices.end(),surface->vertices.begin(),surface->vertices.end());
                for(auto id:surface->indices)model->indices.push_back(base+id);
            }
            auto& node=model->nodes.emplace_back();node.name=o.name;node.mesh=std::make_shared<ModelData>();
            node.mesh->vertices=model->vertices;node.mesh->indices=model->indices;
        }
        if(keep){
            // Store in the original node space. Other parts retain their slot overrides.
            auto& renderer=*o.meshRenderer;
            auto copy=std::make_shared<ModelData>(*renderer.importedModel);
            auto inverse=glm::inverse(member->meshTransform);
            auto& node=copy->nodes.at(member->node);
            node.mesh=model->nodes.front().mesh;
            bakePartGeometry(*node.mesh,inverse);
            node.collisionHulls=*hulls;
            for(auto& hull:node.collisionHulls)for(auto& v:hull)v=glm::vec3(inverse*glm::vec4(v,1));
            std::vector<MaterialSlot> slotsOut;
            auto old=std::move(copy->parts);copy->parts.clear();
            for(size_t j=0;j<old.size();++j)if(old[j].node!=member->node){
                auto& draw=old[j];
                slotsOut.push_back(j<renderer.materialSlots.size()?renderer.materialSlots[j]:MaterialSlot{draw.material,draw.color,renderer.surface});
                copy->parts.push_back(draw);
            }
            for(auto& draw:model->parts){
                draw.node=member->node;draw.transform=node.transform;
                bakePartGeometry(*std::const_pointer_cast<ModelData>(draw.mesh),inverse);copy->parts.push_back(draw);
            }
            slotsOut.insert(slotsOut.end(),materials.begin(),materials.end());
            body.replaceFractureHulls(hulls,volume/total);
            if(!p.isStatic){
                auto* actor=body.GetActor()->is<physx::PxRigidDynamic>();
                auto shift=pose.transform(actor->getCMassLocalPose().p)-com;
                body.SetVelocity(p.velocity+glm::cross(p.angularVelocity,glm::vec3(shift.x,shift.y,shift.z))
                                 -transferred/std::max(.001f,retainedMass));
            }
            if(o.separatingFromParent){
                auto* parent=findObject(o.fractureOrigin);
                if(parent&&parent->assembly&&!parent->assembly->parts().empty()){
                    auto family=parent->assembly->parts().front().body->collisionFamily();
                    if(family)body.applyFamilyFilter(family,true);
                }
            }
            renderer.importedModel=copy;renderer.materialSlots=std::move(slotsOut);
            local->exhausted=group.size()==1;
            local->fragment=std::make_shared<fracture::Fragment>(
                fracture::Fragment{state.asset,group,center,state.generation+1,std::move(slotIds)});
            local->saved=std::make_shared<fracture::Family::Snapshot>(state.family->save(actors.at(&group-groups.data())));
            continue;
        }
        RigidBodyDesc desc;desc.shape=BodyShape::ConvexMesh;desc.rotation=q;desc.size=p.scale;
        desc.position=p.position+q*((center-state.origin)*p.scale);
        desc.staticFriction=p.staticFriction;desc.dynamicFriction=p.dynamicFriction;desc.restitution=p.restitution;
        desc.generation.mode=CollisionMode::Authored;desc.generatedHulls=hulls;
        auto obj=std::make_unique<Object>(*editorPhysicsWorld(),desc,ModelType::Imported,o.meshRenderer->color,(member?member->name:o.name)+" · "+std::to_string(group.front()+1));
        auto& mesh=*obj->meshRenderer;mesh.material=o.meshRenderer->material;mesh.surface=o.meshRenderer->surface;
        mesh.importedModel=model;mesh.materialSlots=std::move(materials);
        mesh.modelLabel=source.modelLabel;
        auto& rb=*obj->body;
        if(!p.isStatic)rb.SetMass(p.mass*(volume/total));
        rb.SetDamping(p.linearDamping,p.angularDamping);
        glm::vec3 velocity=p.velocity+glm::cross(p.angularVelocity,desc.position-glm::vec3(com.x,com.y,com.z));
        if((p.isStatic||member)&&std::find(group.begin(),group.end(),nearest)!=group.end()){
            const float mass=rb.GetProperties().mass;
            if(p.isStatic)velocity+=fracture::releaseVelocity(hit,mass);
            else if(retainedMass>0&&mass>0&&hit.impulse.magnitude()>0){
                // PhysX already applied the whole contact impulse. Transfer a bounded
                // share to the hit island and subtract exactly that from the support.
                // Budget at most 25% of impact energy for relative translation.
                const float reduced=mass*retainedMass/(mass+retainedMass);
                const float impulse=std::min(hit.impulse.magnitude()*retainedMass/(mass+retainedMass),
                                             std::sqrt(.5f*hit.energy()*reduced));
                const auto direction=hit.impulse.getNormalized();
                glm::vec3 axis(direction.x,direction.y,direction.z);
                const float along=glm::dot(velocity-p.velocity,axis);
                const float correction=std::max(0.f,along)*reduced;
                transferred=axis*(std::min(impulse,std::hypot(impulse,correction)-correction));
                velocity+=transferred/mass;
            }
        }
        fracture::protectDebris(rb);
        rb.SetVelocity(velocity);rb.SetAngularVelocity(p.angularVelocity);
        obj->fractureOrigin=o.fractureOrigin?o.fractureOrigin:o.id();
        if(group.size()>1){
            auto& next=children.emplace_back(obj->id(),BreakState{}).second;
            next.type=mesh.model;next.source=model.get();next.asset=state.asset;
            next.family=state.family;next.actor=actors.at(&group-groups.data());
            next.origin=center;next.generation=state.generation+1;
            mesh.fractureSource=std::make_shared<fracture::Fragment>(
                fracture::Fragment{state.asset,group,center,next.generation,std::move(slotIds)});
            next.fragment=mesh.fractureSource;
            obj->specialData["fracture"]["body"]=true;
        }
        if(support!=groups.end()&& &group==&*support){
            rb.SetStatic(true);
            if(group.size()>1)obj->specialData["fracture"]["supported"]=true;
        }else if(member&&body.collisionFamily()){
            rb.applyFamilyFilter(body.collisionFamily(),true);obj->separatingFromParent=true;
        }else if(o.separatingFromParent){
            if(auto* parent=findObject(obj->fractureOrigin);parent&&parent->assembly&&!parent->assembly->parts().empty()){
                auto family=parent->assembly->parts().front().body->collisionFamily();
                if(family){rb.applyFamilyFilter(family,true);obj->separatingFromParent=true;}
            }
        }
        debris.push_back(std::move(obj));
    }
    objects_.reserve(objects_.size()+debris.size());
    auto id=o.id();
    if(member)++objectRevision_;
    if(!member){
        for(auto& child:objects_)if(child->parentId()==id)detachObject(*child);
        consumeFractureDrag(id);
        destroyObject(id);
    }
    for(auto& piece:debris)addObject(std::move(piece));
    for(auto& [child,next]:children)fractureStates.insert_or_assign(child,std::move(next));
    if(commit)commit();
}
inline void Scene::applyFractures(){
    auto& events=editorPhysicsWorld()->impactEvents();
    if(editing()){events.clear();return;}
    const bool defer=manipulatingObject();
    const auto held=heldRigid();
    auto read=[&](RigidBody& body){
        fracture::Impact best;
        if(!events.empty()&&body.impactEnabled_)body.visitImpactShapes([&](auto* shape){
            if(auto it=events.find(shape);it!=events.end()&&it->second.speed>best.speed)best=it->second;
        });
        return best;
    };
    std::vector<Object::Id> ids;
    if(!events.empty()){for(auto& obj:objects_)if(obj->specialData.contains("fracture"))ids.push_back(obj->id());}
    if(events.empty()&&(!defer||held))for(auto& [id,state]:fractureStates){
        if(state.pending.speed&&state.asset&&state.asset->ready)ids.push_back(id);
        else for(auto& [key,m]:state.members)if(m.pending.speed&&m.asset&&(m.asset->ready||!m.asset->error.empty())){
            ids.push_back(id);break;
        }
    }
    for(auto id:ids)try{
        auto* o=findObject(id);
        if(!o||!o->body||!o->specialData.contains("fracture"))continue;
        if(defer&&(o->assembly||o->parentId()))continue;
        if(o->assembly){
            auto& parts=o->assembly->parts();
            fracture::Impact impact;size_t index=noNode;
            for(size_t i=0;i<parts.size();i++){
                auto h=read(*parts[i].body);
                if(h.speed&&breakable(*o,i))queueMember(*o,i,h);
                if(h.energy()>impact.energy()){impact=h;index=i;}
            }
            // Local fracture does not depend on a parent bond, even for the
            // root of a previously released subtree. Reproject delayed impacts.
            auto current=fractureStates.find(id);
            if(current==fractureStates.end())continue;
            for(auto& [key,m]:current->second.members){
                if(!m.pending.speed||!m.asset)continue;
                auto it=std::find_if(parts.begin(),parts.end(),[&](auto& part){return part.node==key;});
                if(it==parts.end()||it->soft||!breakable(*o,it-parts.begin())){m.pending={};continue;}
                if(!m.asset->error.empty()){
                    fractureErrorOwner=id;fractureError=it->name+": "+m.asset->error;m.pending={};continue;
                }
                if(!m.asset->ready)continue;
                auto hit=m.pending;m.pending={};
                auto pose=it->body->GetActor()->getGlobalPose();
                hit.point=pose.transform(hit.point);hit.impulse=pose.q.rotate(hit.impulse);
                splitBody(*o,*m.asset,hit,it-parts.begin());
            }
            if(index==noNode)continue;
            // Stable asset node numbers survive compaction of the assembly's part vector.
            auto& state=fractureStates[id];
            if(!state.family||state.partNodes.size()!=parts.size()||!state.partNodes.contains(parts[index].node)){
                auto members=std::move(state.members);state={};state.members=std::move(members);
                std::vector<glm::vec3> centers{o->transform().position};
                std::vector<BlastEdge> edges;
                std::unordered_map<std::string,unsigned> names;
                for(auto& part:parts){
                    unsigned node=unsigned(centers.size());
                    names.emplace(part.name,node);state.partNodes.emplace(part.node,node);
                    centers.push_back(part.body->GetProperties().position);
                }
                for(auto& part:parts){
                    auto parent=names.find(part.fixedParent);
                    unsigned a=part.fixedParent.empty()||parent==names.end()?0:parent->second;
                    unsigned b=state.partNodes.at(part.node);
                    state.parents.emplace(b,a);edges.push_back({a,b,1.f});
                }
                state.begin(centers,edges);
            }
            unsigned node=state.partNodes.at(parts[index].node);
            auto edge=state.parents.find(node);
            if(edge==state.parents.end())continue;
            // Broad fixed supports distribute joint load over the panel. The
            // internal graph above still receives the localized contact.
            auto& struck=parts[index];
            float support=1.f;
            if(!struck.hinge&&struck.fixedParent.empty()){
                auto e=struck.body->GetActor()->getWorldBounds(1.f).getDimensions();
                support=std::max(1.f,std::max({e.x*e.y,e.y*e.z,e.z*e.x}));
            }
            std::vector<NvBlastBondFractureData> hits{{0,edge->second,node,fracture::attachmentDamage(impact.energy()/support,o->meshRenderer->material.id)}};
            auto commit=beginFractureEdit(*o);
            auto actors=fracture::Family::damage(state.actor,hits);
            if(actors.size()!=2)continue;
            auto left=fracture::Family::nodes(actors[0]);
            if(std::find(left.begin(),left.end(),node)!=left.end())std::swap(actors[0],actors[1]);
            state.actor=actors[0];
            BreakState branch;
            branch.family=state.family;branch.actor=actors[1];
            for(auto k:o->assembly->attachedGroup(index)){
                auto key=parts[k].node;auto child=state.partNodes.at(key);
                if(auto member=state.members.extract(key);!member.empty())branch.members.insert(std::move(member));
                branch.partNodes.emplace(key,child);state.partNodes.erase(key);
                if(child!=node)branch.parents.emplace(child,state.parents.at(child));
                state.parents.erase(child);
            }
            auto previous=selectionItems_;
            auto family=parts[index].body->collisionFamily();
            const auto releasedKey=parts[index].node;
            auto& detached=detachNode(*o,index);
            detached.fractureOrigin=o->fractureOrigin?o->fractureOrigin:id;
            auto& config=o->specialData["fracture"];
            for(auto [original,child]:branch.partNodes){
                auto name=std::to_string(original);
                if(detached.assembly&&(config.value("all",false)||config.contains(name)))
                    detached.specialData["fracture"][name]=true;
                config.erase(name);
            }
            if(detached.assembly)fractureStates.insert_or_assign(detached.id(),std::move(branch));
            if(!o->assembly||o->specialData["fracture"].empty()){
                // The virtual anchor is not a live component once its final part leaves.
                o->specialData.erase("fracture");fractureStates.erase(id);
            }
            for(auto& item:previous)if(item.id==id)item.node=noNode;
            selectHierarchyItems(previous);
            if(!detached.assembly&&detached.meshRenderer&&detached.meshRenderer->importedModel){
                auto& mesh=*detached.meshRenderer;
                auto& m=branch.members[releasedKey];
                if(!m.exhausted){
                    detached.specialData["fracture"]["body"]=true;
                    auto& piece=fractureStates[detached.id()];
                    piece.type=mesh.model;piece.source=mesh.importedModel.get();
                    piece.pending=m.pending;piece.asset=m.asset?m.asset:fractureCache.request(mesh.model,mesh.importedModel);
                    mesh.fractureSource=piece.fragment=m.fragment;
                    if(m.fragment)piece.generation=m.fragment->generation;
                    if(m.saved){
                        piece.family=std::make_shared<fracture::Family>(*m.saved);piece.actor=piece.family->first;
                    }
                }
            }
            if(detached.body->GetProperties().isStatic){
                setPhysicsStatic(detached,false);
                float mass=0;
                detached.forEachCollisionBody([&](RigidBody& body){mass+=body.GetProperties().mass;});
                auto velocity=fracture::releaseVelocity(impact,mass);
                detached.forEachCollisionBody([&](RigidBody& body){body.SetVelocity(velocity);});
                if(detached.assembly)detached.body->SetVelocity(velocity);
            }
            detached.forEachCollisionBody([&](RigidBody& body){
                if(!body.GetProperties().isStatic)fracture::protectDebris(body);
                body.watchImpacts(false);
                if(family)body.applyFamilyFilter(family,true);
            });
            detached.separatingFromParent=family!=0;
            if(commit)commit();
        }else if(o->parentId()){
            auto h=read(*o->body);
            if(h.speed){
                auto& state=fractureStates[id];
                const float damage=fracture::attachmentDamage(h.energy(),o->meshRenderer->material.id);
                if(state.attachmentDamage+damage<1.f){state.attachmentDamage+=damage;continue;}
                auto commit=beginFractureEdit(*o);
                auto* parent=findObject(o->parentId());
                if(parent)parent->fixedGroup_.reset();
                detachObject(*o);state={};
                if(o->body->GetProperties().isStatic){
                    o->body->SetStatic(false);
                    fracture::protectDebris(*o->body);
                    o->body->SetVelocity(fracture::releaseVelocity(h,o->body->GetProperties().mass));
                }
                if(commit)commit();
            }
        }else if(auto it=fractureStates.find(id);it!=fractureStates.end()){
            auto& s=it->second;auto h=read(*o->body);
            // A rigid grab is safe to split. StandardScene::destroyObject calls
            // interaction_.forget before removing the actor and its shapes.
            // Other tools retain their original defer-until-release behavior.
            auto pose=o->body->GetActor()->getGlobalPose();
            if(h.speed>s.pending.speed){
                s.pending=h;s.pending.point=pose.transformInv(h.point);
                s.pending.impulse=pose.q.rotateInv(h.impulse);
            }
            if((!defer||held==id)&&s.pending.speed&&s.asset&&s.asset->ready){
                auto hit=s.pending;s.pending={};auto asset=s.asset;
                hit.point=pose.transform(hit.point);hit.impulse=pose.q.rotate(hit.impulse);
                try{splitBody(*o,*asset,hit);}
                catch(...){
                    // A native split consumes its old actor even if collider creation fails.
                    if(auto* failed=findObject(id)){
                        failed->specialData.erase("fracture");failed->body->watchImpacts(false);
                    }
                    fractureStates.erase(id);throw;
                }
            }
        }
    }catch(const std::exception& ex){
        fractureStates.erase(id);
        fractureErrorOwner=id;fractureError=ex.what();
    }
    events.clear();
}
#endif
}
