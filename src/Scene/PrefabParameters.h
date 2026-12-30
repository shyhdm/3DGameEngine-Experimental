#pragma once
#include "Scene/Components.h"
#include "Physics/RigidBody/RigidBody.h"
namespace engine {
struct PrefabPhysics {
    bool isStatic=false,soft=false,fracture=false;
    int type() const {return soft?1:fracture?2:0;}
    void setType(int value){soft=value==1;fracture=value==2;}
    CollisionSettings collision;
    float density=PhysicsDefaults::density,mass=0,staticFriction=PhysicsDefaults::staticFriction,dynamicFriction=PhysicsDefaults::dynamicFriction,restitution=PhysicsDefaults::restitution;
    float linearDamping=PhysicsDefaults::linearDamping,angularDamping=PhysicsDefaults::angularDamping;
    glm::vec3 velocity{0},angularVelocity{0};
    float lowerDegrees=-100,upperDegrees=0;
    void validate() const {
        collision.validate();
        const auto finite=[](float v){return std::isfinite(v);};
        for(float v:{density,mass,staticFriction,dynamicFriction,restitution,linearDamping,angularDamping,lowerDegrees,upperDegrees,velocity.x,velocity.y,velocity.z,angularVelocity.x,angularVelocity.y,angularVelocity.z})
            if(!finite(v))throw std::invalid_argument("Non-finite prefab physics parameter.");
        if(density<=0||mass<0||staticFriction<0||dynamicFriction<0||restitution<0||restitution>1||linearDamping<0||angularDamping<0||lowerDegrees<=-180||upperDegrees>=180||lowerDegrees>=upperDegrees)
            throw std::invalid_argument("Invalid prefab physics parameters.");
    }
    void apply(RigidBody& body) const {
        validate();body.SetMaterial(staticFriction,dynamicFriction,restitution);
        auto p=body.GetProperties();p.mass=mass;p.velocity=velocity;p.angularVelocity=angularVelocity;p.linearDamping=linearDamping;p.angularDamping=angularDamping;
        body.RememberDynamicProperties(p);
        if(!body.GetProperties().isStatic) {
            if(mass>0)body.SetMass(mass);
            body.SetDamping(linearDamping,angularDamping);body.SetVelocity(velocity);body.SetAngularVelocity(angularVelocity);
        }
    }
};
}
