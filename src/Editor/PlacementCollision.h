#pragma once
#include "Scene/Scene.h"
namespace engine {
// Editor-only overlap resolution; the detached placement object is enabled afterwards.
class PlacementCollision final {
public:
    static void resolve(Object& placed,Scene& scene) {
        std::vector<RigidBody*> blocked;
        for(int attempt=0;attempt<32;++attempt) {
            Object* owner=nullptr;RigidBody* moving=nullptr;glm::vec3 correction{0};float deepest=0;
            pairs(placed,scene,[&](Object& targetOwner,RigidBody& target,const RigidBody& obstacle) {
                if(std::find(blocked.begin(),blocked.end(),&target)!=blocked.end())return;
                glm::vec3 c;if(!target.PlacementSeparation(obstacle,c))return;
                limit(target);limit(obstacle);const auto depth=glm::length(c);
                if(std::isfinite(depth)&&depth>deepest){deepest=depth;owner=&targetOwner;moving=&target;correction=c;}
            });
            if(!moving)return;
            if(freeToTranslate(*owner,*moving)){translate(*owner,*moving,correction);clearNeighbours(*owner,*moving,placed,scene);}
            else if(!rotateHinge(*owner,*moving,placed,scene))blocked.push_back(moving);
        }
        // A crowded configuration may require more than one minimum translation.
        pairs(placed,scene,[&](Object& owner,RigidBody& moving,const RigidBody& obstacle) {
            glm::vec3 c;if(!moving.PlacementSeparation(obstacle,c))return;
            limit(moving);
            if(!freeToTranslate(owner,moving))return;
            clearNeighbours(owner,moving,placed,scene);
        });
    }
private:
    template<class Visitor> static void pairs(Object& placed,Scene& scene,Visitor&& visit) {
        placed.forEachCollisionBody([&](RigidBody& incoming) {
            const bool staticIncoming=incoming.GetProperties().isStatic;
            for(const auto& object:scene.objects())object->forEachCollisionBody([&](RigidBody& existing) {
                if(staticIncoming) {
                    if(!existing.GetProperties().isStatic)visit(*object,existing,incoming);
                } else visit(placed,incoming,existing);
            });
        });
    }
    template<class Visitor> static void obstacles(Object& owner,Object& placed,Scene& scene,Visitor&& visit) {
        for(const auto& object:scene.objects())if(object.get()!=&owner)object->forEachCollisionBody(visit);
        if(&owner!=&placed)placed.forEachCollisionBody(visit);
    }
    static bool wholeAssembly(const Object& object) {
        if(!object.assembly||object.body->GetProperties().isStatic)return false;
        for(const auto& part:object.assembly->parts())if(part.body->GetProperties().isStatic)return false;
        return true;
    }
    static bool freeToTranslate(const Object& object,const RigidBody& body) {
        if(!object.assembly||wholeAssembly(object))return true;
        for(const auto& part:object.assembly->parts())if(part.body.get()==&body)return !part.joint&&!part.fixed;
        return false;
    }
    static void limit(const RigidBody& body) {
        if(auto* actor=const_cast<physx::PxRigidActor*>(body.GetActor())->is<physx::PxRigidDynamic>())
            actor->setMaxDepenetrationVelocity(std::min(actor->getMaxDepenetrationVelocity(),1.f));
    }
    static void translate(Object& owner,RigidBody& body,glm::vec3 delta) {
        if(wholeAssembly(owner)) {
            owner.body->SetEditorPosition(owner.body->GetPosition()+delta);owner.assembly->sync();
            limit(*owner.body);for(auto& p:owner.assembly->parts())limit(*p.body);
        } else {
            body.SetEditorPosition(body.GetPosition()+delta);
            const auto n=glm::normalize(delta);auto v=body.GetProperties().velocity;
            v-=n*std::min(glm::dot(v,n),0.f);body.SetVelocity(v);
        }
    }
    static void clearNeighbours(Object& owner,RigidBody& moving,Object& placed,Scene& scene) {
        const auto eachBody=[&](auto&& visit){if(wholeAssembly(owner))owner.forEachCollisionBody(visit);else visit(moving);};
        for(int iteration=0;iteration<24;++iteration) {
            glm::vec3 correction{0};float deepest=0;
            eachBody([&](const RigidBody& body){obstacles(owner,placed,scene,[&](const RigidBody& other){
                glm::vec3 c;if(body.PlacementSeparation(other,c)){const auto depth=glm::length(c);if(std::isfinite(depth)&&depth>deepest){deepest=depth;correction=c;}limit(other);}
            });});
            if(deepest==0)return;
            translate(owner,moving,correction);
        }
        auto bounds=physx::PxBounds3::empty();eachBody([&](const RigidBody& b){bounds.include(b.GetActor()->getWorldBounds(1.f));});
        float lift=0;
        obstacles(owner,placed,scene,[&](const RigidBody& other) {
            const auto b=other.GetActor()->getWorldBounds(1.f);
            if(bounds.maximum.x<b.minimum.x||bounds.minimum.x>b.maximum.x||bounds.maximum.z<b.minimum.z||bounds.minimum.z>b.maximum.z)return;
            lift=std::max(lift,b.maximum.y-bounds.minimum.y+.01f);
        });
        if(lift>0)translate(owner,moving,{0,lift,0});
    }
    static bool rotateHinge(Object& owner,RigidBody& body,Object& placed,Scene& scene) {
        if(!owner.assembly)return false;
        for(auto& part:owner.assembly->parts())if(part.body.get()==&body&&part.joint) {
            const auto original=body.GetActor()->getGlobalPose();
            const auto anchor=owner.body->GetActor()->getGlobalPose()*part.joint->parentFrame();
            const auto child=part.joint->childFrame().getInverse();
            const float start=part.joint->angleDegrees(),low=part.joint->lowerDegrees(),high=part.joint->upperDegrees();
            auto* actor=const_cast<physx::PxRigidActor*>(body.GetActor());
            for(int step=1;step<=180;++step)for(float sign:{-1.f,1.f}) {
                const auto angle=std::clamp(start+sign*step*2.f,low,high);
                actor->setGlobalPose(anchor*physx::PxTransform(physx::PxQuat(glm::radians(angle),physx::PxVec3(1,0,0)))*child);
                bool overlap=false;
                obstacles(owner,placed,scene,[&](const RigidBody& other){glm::vec3 c;if(body.PlacementSeparation(other,c))overlap=true;});
                if(!overlap){body.SetVelocity({0,0,0});body.SetAngularVelocity({0,0,0});return true;}
            }
            actor->setGlobalPose(original);
            // If every legal hinge pose is blocked, retain its anchor and let the capped solver resolve contacts.
            return false;
        }
        return false;
    }
};
}
