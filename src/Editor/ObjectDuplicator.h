#pragma once
#include "Editor/SceneArchiveCodec.h"
#include "Editor/PlacementCollision.h"
namespace engine {
// Copies values and immutable resources, never live actors, IDs or soft-body ownership.
class ObjectDuplicator final {
public:
    static bool duplicateSelected(Scene& scene) {
        const auto* source=scene.selectedObject();if(!source)return false;
        auto object=copy(scene,*source);
        // Match the parent checkbox: static and mixed groups copy in place.
        if((source->player&&source->player->freeRigid())||scene.physicsStaticState(*source)==0){
            separate(*object,scene);
            // Finalize with the same editor placement rules as a dropped prefab.
            resolve(*object,scene);
        }
        enable(*object,true);auto& added=scene.addObject(std::move(object));scene.selectObject(&added);return true;
    }
    static std::unique_ptr<Object> copy(Scene& scene,const Object& source) {
        auto* world=scene.editorPhysicsWorld();if(!world)throw std::runtime_error("Scene physics unavailable");
        if(source.meshRenderer&&source.meshRenderer->terrainOwner)throw std::runtime_error("流式地形不能作为普通对象复制");
        std::vector<const Object*> sources{&source};for(auto* child:scene.descendants(source.id()))sources.push_back(child);
        std::map<Object::Id,Object::Id> ids;std::map<Object::Id,std::string> stable;
        for(auto* object:sources){Object identity;ids.emplace(object->id(),identity.id());stable.emplace(object->id(),identity.persistentId);}
        std::uint64_t maxFamily=0;
        for(const auto& object:scene.objects())object->forEachCollisionBody([&](const RigidBody& body){maxFamily=std::max(maxFamily,body.collisionFamily());});
        std::vector<std::unique_ptr<Object>> copies;
        for(auto* object:sources){
            if(object->meshRenderer&&object->meshRenderer->terrainOwner)throw std::runtime_error("流式地形不能作为普通对象复制");
            auto state=EditorState::object(*object,0,false);
            bool soft=bool(state.softBody||state.softSource);if(state.assembly){soft|=bool(state.assembly->anchor);for(const auto& part:state.assembly->parts)soft|=bool(part.softCache);}
            if(soft){SceneArchiveCodec writer(world),reader(world);writer.setAssets(Prefab::all());state=reader.decode<EditorState::ObjectData>(writer.encode(state));}
            state.id=ids.at(object->id());state.persistentId=stable.at(object->id());
            state.fixedBaseId=ids.contains(state.fixedBaseId)?ids.at(state.fixedBaseId):0;
            state.parentId=object==&source?0:ids.at(object->parentId());
            if(object==&source)state.transform=object->transform();
            state.key=nullptr;
            if(state.playerMotion)state.playerMotion=PlayerMotionState{};
            if(state.rigidBody){state.rigidBody->values.velocity=state.rigidBody->values.angularVelocity=glm::vec3(0);}
            if(state.assembly){
                const auto family=PrefabAssembly::newCollisionFamily(maxFamily);
                for(auto& part:state.assembly->parts){part.rigidBody.desc.collisionFamily=family;part.rigidBody.values.velocity=part.rigidBody.values.angularVelocity=glm::vec3(0);}
            }
            auto next=EditorState::instantiateObject(scene,state);EditorState::restoreSoftAssembly(*next,state);scene.restoreSpecialObject(*next);
            if(next->softSource)next->softSource->SetRigidReplacement(next->body.get(),true);
            copies.push_back(std::move(next));
        }
        std::map<Object::Id,Object*> pointers;for(auto& copy:copies)pointers.emplace(copy->id(),copy.get());
        for(auto& copy:copies){copy->parent_=copy->parentId_?pointers.at(copy->parentId_):nullptr;copy->setSceneEnabled(false);}
        auto result=std::move(copies.front());
        result->name=source.name;
        for(std::size_t i=1;i<copies.size();++i)result->pendingChildren_.push_back(std::move(copies[i]));
        return result;
    }
    static void moveTo(Object& object,glm::vec3 position) {
        const auto delta=position-object.transform().position;
        translate(object,delta);for(auto& child:object.pendingChildren_)if(child->body||child->softBody||child->player||!child->parent_)translate(*child,delta);
    }
    static void enable(Object& object,bool value){object.setSceneEnabled(value);for(auto& child:object.pendingChildren_)child->setSceneEnabled(value);}
    static void resolve(Object& object,Scene& scene) {
        const auto before=object.transform().position;PlacementCollision::resolve(object,scene);
        const auto delta=object.transform().position-before;
        for(auto& child:object.pendingChildren_){if(child->body||child->softBody||child->player||!child->parent_)translate(*child,delta);PlacementCollision::resolve(*child,scene);}
    }
private:
    template<class F> static void each(Object& object,F&& f){f(object);for(auto& child:object.pendingChildren_)f(*child);}
    static std::pair<glm::vec3,glm::vec3> bounds(Object& object){
        glm::vec3 lo(std::numeric_limits<float>::max()),hi(-std::numeric_limits<float>::max());
        each(object,[&](Object& item){if(item.player){const auto b=item.player->actor()->getWorldBounds(1.f);lo=glm::min(lo,glm::vec3(b.minimum.x,b.minimum.y,b.minimum.z));hi=glm::max(hi,glm::vec3(b.maximum.x,b.maximum.y,b.maximum.z));}item.forEachCollisionBody([&](const RigidBody& body){if(!body.GetActor()->getNbShapes())return;const auto b=body.GetActor()->getWorldBounds(1.f);lo=glm::min(lo,glm::vec3(b.minimum.x,b.minimum.y,b.minimum.z));hi=glm::max(hi,glm::vec3(b.maximum.x,b.maximum.y,b.maximum.z));});item.forEachSoftBody([&](SoftBody& body){const auto b=body.GetBounds();lo=glm::min(lo,b.first);hi=glm::max(hi,b.second);});});
        if(lo.x>hi.x){lo=object.transform().position-glm::vec3(.5f);hi=lo+glm::vec3(1);}
        return {lo,hi};
    }
    static bool overlaps(Object& object,Scene& scene){
        bool result=false;
        each(object,[&](Object& item){item.forEachCollisionBody([&](const RigidBody& incoming){if(result)return;for(const auto& other:scene.objects())other->forEachCollisionBody([&](const RigidBody& existing){if(result)return;glm::vec3 correction;result=incoming.PlacementSeparation(existing,correction);});});});
        each(object,[&](Object& item){if(!item.player)return;const auto box=item.player->actor()->getWorldBounds(1.f);const auto test=[&](const physx::PxRigidActor& actor){const auto b=actor.getWorldBounds(1.f);return box.minimum.x<b.maximum.x-.001f&&box.maximum.x>b.minimum.x+.001f&&box.minimum.y<b.maximum.y-.001f&&box.maximum.y>b.minimum.y+.001f&&box.minimum.z<b.maximum.z-.001f&&box.maximum.z>b.minimum.z+.001f;};for(const auto& other:scene.objects()){if(other->player)result|=test(*other->player->actor());other->forEachCollisionBody([&](const RigidBody& body){result|=test(*body.GetActor());});}});
        if(result)return true;
        // Soft bodies have no rigid simulation shapes; use their conservative world bounds.
        each(object,[&](Object& item){item.forEachSoftBody([&](SoftBody& body){const auto [lo,hi]=body.GetBounds();for(const auto& other:scene.objects()){
            other->forEachCollisionBody([&](const RigidBody& rigid){if(!rigid.GetActor()->getNbShapes())return;const auto b=rigid.GetActor()->getWorldBounds(1.f);result|=glm::all(glm::lessThan(lo,glm::vec3(b.maximum.x,b.maximum.y,b.maximum.z)))&&glm::all(glm::greaterThan(hi,glm::vec3(b.minimum.x,b.minimum.y,b.minimum.z)));});
            other->forEachSoftBody([&](SoftBody& soft){const auto b=soft.GetBounds();result|=glm::all(glm::lessThan(lo,b.second))&&glm::all(glm::greaterThan(hi,b.first));});
        }});});return result;
    }
    // Probe only the detached copy. A floor normal must point up, unlike a wall or ceiling.
    static constexpr float supportSlop=.001f;
    static bool supported(Object& object,Scene& scene,glm::vec3 position){
        moveTo(object,position-glm::vec3(0,2*supportSlop,0));
        bool found=false;
        each(object,[&](Object& item){
            item.forEachCollisionBody([&](const RigidBody& incoming){
                if(found)return;
                const auto center=incoming.GetActor()->getWorldBounds(1.f).getCenter();
                for(const auto& other:scene.objects()){
                    other->forEachCollisionBody([&](const RigidBody& existing){
                        // Reject a sliver of contact when the body center is past a platform edge.
                        const auto base=existing.GetActor()->getWorldBounds(1.f);
                        if(center.x<base.minimum.x||center.x>base.maximum.x||
                           center.z<base.minimum.z||center.z>base.maximum.z)return;
                        glm::vec3 correction;
                        if(!found&&incoming.PlacementSeparation(existing,correction)
                           &&correction.y>.7f*glm::length(correction))found=true;
                    });
                    if(found)return;
                }
            });
        });
        return found;
    }
    static void separate(Object& object,Scene& scene){
        const auto origin=object.transform().position;const auto [lo,hi]=bounds(object);const auto size=glm::max(hi-lo,glm::vec3(.1f))+glm::vec3(.05f);
        // Search nearby positions before lifting above a crowded area. Keep the whole assembly together.
        const glm::vec2 directions[]={{1,0},{-1,0},{0,1},{0,-1},{1,1},{-1,1},{1,-1},{-1,-1}};
        const bool grounded=supported(object,scene,origin);
        for(int ring=1;ring<=8;++ring)for(auto d:directions){
            const auto candidate=origin+glm::vec3(d.x*size.x*ring,0,d.y*size.z*ring);
            if(grounded&&!supported(object,scene,candidate))continue;
            moveTo(object,candidate);
            if(!overlaps(object,scene))return;
            // A resting contact may penetrate slightly. Lift the entire copy and
            // recheck every collider, including other shapes of the same support.
            if(grounded){
                moveTo(object,candidate+glm::vec3(0,supportSlop,0));
                if(!overlaps(object,scene))return;
            }
        }
        for(int level=1;level<=32;++level){moveTo(object,origin+glm::vec3(0,size.y*level,0));if(!overlaps(object,scene))return;}
        throw std::runtime_error("附近没有可安全复制动态对象的位置");
    }
    static void translate(Object& object,glm::vec3 delta){auto value=object.transform();value.position+=delta;object.setTransform(value);}
};
} // namespace engine
