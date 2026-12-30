#pragma once
#include "Scene/Scene.h"
#include "Scene/Prefab.h"
#include <optional>
#include <map>

namespace engine {
// Data-only checkpoints: resources stay shared; history never keeps live actors or joints.
class EditorState final {
public:
    using Json=nlohmann::json;
    template<glm::length_t N,class T,glm::qualifier Q> static Json vector(const glm::vec<N,T,Q>& v) {
        Json r=Json::array();for(glm::length_t i=0;i<N;++i)r.push_back(v[i]);return r;
    }
    static Json matrix(const glm::mat4& m){Json r=Json::array();for(int i=0;i<4;++i)r.push_back(vector(m[i]));return r;}
    static Json collision(const CollisionSettings& c){return Json::array({int(c.mode),c.maxVertices,c.maxHulls,c.quality});}
    static Json properties(const RigidBody::Properties& p) {
        return Json::array({vector(p.position),vector(p.rotationDegrees),vector(p.scale),vector(p.velocity),vector(p.angularVelocity),p.mass,p.staticFriction,p.dynamicFriction,p.restitution,p.linearDamping,p.angularDamping,p.isStatic});
    }
    static Json material(const MaterialSettings& m) {
        Json images=Json::array();for(const auto& i:m.images)images.push_back(reinterpret_cast<std::uintptr_t>(i.get()));
        Json mappings=Json::array();for(const auto& map:m.mappings)mappings.push_back(Json::array({map.uv,vector(map.offset),vector(map.scale),map.rotation,map.wrapS,map.wrapT,map.minFilter,map.magFilter,reinterpret_cast<std::uintptr_t>(map.animation.get())}));
        Json extraTextures=Json::array();for(const auto& p:m.extraTextures)extraTextures.push_back(p.generic_string());
        return Json::array({mappings,extraTextures,m.id,m.name,images,m.metallicChannel,m.roughnessChannel,m.doubleSided,
            m.texture.generic_string(),m.normalTexture.generic_string(),m.metallicTexture.generic_string(),m.roughnessTexture.generic_string(),m.aoTexture.generic_string(),m.emissiveTexture.generic_string(),
            vector(m.emissiveColor),m.normalScale,m.aoStrength,m.emissiveStrength,vector(m.tiling),m.groundRepeatMeters,m.wettability,m.metallic,m.roughness,m.ambient,m.diffuse,m.clearcoat,m.clearcoatRoughness,m.clearcoatNormalScale,m.opacity,m.alphaCutoff,m.sheenRoughness,m.specularFactor,m.anisotropy,m.anisotropyRotation,m.iridescence,m.iridescenceIor,m.iridescenceThicknessMin,m.iridescenceThicknessMax,m.transmission,m.ior,m.thickness,m.attenuationDistance,m.dispersion,m.diffuseTransmission,m.retroreflection,m.jelly,m.diamond,m.declaredEffects,m.volumeScatter,m.scatterAnisotropy,vector(m.multiscatterColor),vector(m.sheenColor),vector(m.specularColor),vector(m.attenuationColor),vector(m.diffuseTransmissionColor),m.alphaMode,m.unlit});
    }
    static Json slot(const MaterialSlot& s){return Json::array({material(s.material),vector(s.color),vector(s.surface)});}
    static Json physics(const PrefabPhysics& p) {
        return Json::array({p.isStatic,p.soft,p.fracture,collision(p.collision),p.density,p.mass,p.staticFriction,p.dynamicFriction,p.restitution,p.linearDamping,p.angularDamping,vector(p.velocity),vector(p.angularVelocity),p.lowerDegrees,p.upperDegrees});
    }
    static Json prefab(const Prefab& p) {
        Json nodes=Json::array(),slots=Json::array();for(const auto& n:p.nodePhysics)nodes.push_back(physics(n));for(const auto& s:p.materialSlots)slots.push_back(slot(s));
        Json fabric=Json::object();
        if(p.cloth){
            fabric["cloth"]=p.cloth->id;
            for(const auto& f:clothFields)fabric[f.key]=p.fabric.*f.member;
        }
        return Json::array({p.name,p.modelName,p.templateId,int(p.model),int(p.collision),vector(p.color),vector(p.initialScale),vector(p.surface),material(p.material),p.groundSlab,p.isStatic,p.density,p.maxVertices,physics(p.physics),nodes,slots,p.parameterModel,p.disableMultiSelection,p.deformableSurface,p.tension,p.pressure,p.volumeConstraint,p.surfaceDamping,p.linearDamping,p.collisionLoss,p.filmStiffness,p.gasDensity,fabric});
    }
    struct Body {
        std::weak_ptr<physics_detail::WorldState> world;
        RigidBodyDesc desc;
        RigidBody::Properties values,dynamicMemory;
        ConvexDecomposition::Job job;
        CollisionSettings requested;
        bool enabled=true;
        Json key;
    };
    static Body body(const RigidBody& b) {
        Body r;r.world=b.state_;r.desc=b.sourceDesc_;r.values=b.GetProperties();r.dynamicMemory=b.dynamicMemory_;r.job=b.collisionJob_;r.requested=b.requestedCollision_;r.enabled=b.actor_->getScene()!=nullptr;
        r.desc.position=r.values.position;r.desc.size=r.values.scale;r.desc.isStatic=r.values.isStatic;
        const auto q=b.actor_->getGlobalPose().q;r.desc.rotation={q.w,q.x,q.y,q.z};
        r.desc.staticFriction=r.values.staticFriction;r.desc.dynamicFriction=r.values.dynamicFriction;r.desc.restitution=r.values.restitution;
        r.key=Json::array({properties(r.values),collision(b.collisionSettings()),int(r.desc.shape),r.desc.createCollisionShape,vector(r.desc.collisionOffset),
            reinterpret_cast<std::uintptr_t>(r.desc.generatedHulls.get()),reinterpret_cast<std::uintptr_t>(r.desc.authoredHulls.get()),reinterpret_cast<std::uintptr_t>(r.desc.terrain.get())});
        return r;
    }
    static std::unique_ptr<RigidBody> restoreBody(const Body& s,PhysicsWorld* world) {
        // History must not retain obsolete GPU worlds after compute-mode changes.
        const auto fallback=world?std::shared_ptr<physics_detail::WorldState>{}:s.world.lock();
        if(!world&&!fallback)throw std::runtime_error("The physics world for this edit no longer exists.");
        auto r=world?std::make_unique<RigidBody>(*world,s.desc):std::unique_ptr<RigidBody>(new RigidBody(fallback,s.desc));
        r->SetSceneEnabled(false);r->dynamicMemory_=s.dynamicMemory;r->collisionJob_=s.job;r->requestedCollision_=s.requested;
        const auto& p=s.values;
        if(!p.isStatic){if(p.mass>0)r->SetMass(p.mass);r->SetDamping(p.linearDamping,p.angularDamping);r->SetVelocity(p.velocity);r->SetAngularVelocity(p.angularVelocity);}
        r->displayRotation_=p.rotationDegrees;r->displayOrientation_=s.desc.rotation;r->displayRotationValid_=true;
        return r;
    }
    static Json hinge(const std::optional<HingeJointDesc>& d) {
        if(!d)return nullptr;const auto f=[](const HingeFrame& f){return Json::array({vector(f.position),vector(f.axis),vector(f.reference)});};
        return Json::array({f(d->parent),f(d->child),d->lowerDegrees,d->upperDegrees,d->connectedCollision});
    }
    struct Part {
        std::size_t node;
        std::string name,fixedParent;
        glm::mat4 meshTransform,restTransform;
        glm::quat restRotation;
        Body rigidBody;
        std::optional<HingeJointDesc> joint,restHinge;
        std::shared_ptr<SoftBody> softCache;std::shared_ptr<const SoftBody::Snapshot> softRest;std::optional<SoftBody::Snapshot> softState;bool soft=false;
    };
    struct Assembly {PhysicsWorld* world=nullptr;std::vector<Part> parts;std::shared_ptr<SoftBody> anchor;std::optional<SoftBody::Snapshot> anchorState;};
#ifdef ENGINE_BLAST
    struct Damage {
        Scene::BreakState state;
        std::optional<fracture::Family::Snapshot> native;
        explicit Damage(const Scene::BreakState& live):state(live){
            if(live.actor&&live.family)native=live.family->save(live.actor);
            state.actor=nullptr;state.family.reset();state.pending={};
            // Replaying an edit must not inject the impact that produced it again.
            for(auto& [node,member]:state.members)member.pending={};
        }
        Scene::BreakState restore()const{
            auto copy=state;
            if(native){
                copy.family=std::make_shared<fracture::Family>(*native);
                copy.actor=copy.family->first;
            }
            return copy;
        }
    };
#endif
    struct ObjectData {
        Object::Id fractureOrigin=0;
        bool separating=false;
#ifdef ENGINE_BLAST
        std::shared_ptr<const Damage> damage;
#endif
        Object::Id id=0,parentId=0,fixedBaseId=0;std::size_t index=0;std::string name,persistentId,specialType,particleGenerator;Transform transform;bool disableMultiSelection=false;
        Json specialData=Json::object();bool specialBox=false;
        std::optional<BatchGeneratorSettings> batchGenerator;
        std::optional<MeshRenderer> mesh;
        std::optional<SceneCamera> camera;
        std::optional<DirectionalLight> light;
        std::optional<PointLight> pointLight;
        std::optional<SpotLight> spotLight;
        std::optional<PlayerControllerSettings> player;std::optional<PlayerMotionState> playerMotion;std::optional<PlayerViewState> playerView;
        std::optional<Body> rigidBody;
        std::shared_ptr<SoftBody> softBody,softSource;
        std::shared_ptr<MeshRenderer> softSourceRenderer;
        Transform softSourceTransform,rigidSourceTransform;
        std::optional<RigidBody::Properties> rigidParameters;
        std::shared_ptr<const RigidBodyDesc> rigidCollision;
        std::shared_ptr<const SoftBody::Snapshot> softRestState;
        std::optional<SoftBody::Snapshot> softSourceState;
        std::optional<SoftBody::Snapshot> softState;
        std::optional<Assembly> assembly;
        Json key;
    };
    static ObjectData object(const Object& o,std::size_t index=0,bool buildKey=true,const Scene* history=nullptr) {
        ObjectData r;r.parentId=o.parentId_;r.fixedBaseId=o.fixedBaseId;r.id=o.id();r.index=index;r.name=o.name;r.persistentId=o.persistentId;r.transform=o.transform_;r.disableMultiSelection=o.disableMultiSelection_;
        r.fractureOrigin=o.fractureOrigin;r.separating=o.separatingFromParent;
#ifdef ENGINE_BLAST
        if(history&&o.specialData.contains("fracture")){
            auto it=history->fractureStates.find(o.id());
            if(it!=history->fractureStates.end())r.damage=std::make_shared<Damage>(it->second);
        }
#endif
        r.batchGenerator=o.batchGenerator;r.specialType=o.specialType;r.particleGenerator=o.particleGenerator;r.specialData=o.specialData;r.specialBox=o.specialBox;
        Json mesh=nullptr,camera=nullptr,light=nullptr,parts=Json::array();
        if(o.meshRenderer) {
            r.mesh=*o.meshRenderer;if(o.player)r.mesh->importedModel.reset();r.mesh->animationPose.reset();r.mesh->groundGpu.reset();r.mesh->terrainGpu.reset();r.mesh->terrainLodGpu.reset();r.mesh->terrainGpuSource.reset();const auto& m=*r.mesh;if(buildKey){Json slots=Json::array();for(const auto& s:m.materialSlots)slots.push_back(slot(s));
            mesh=Json::array({int(m.model),vector(m.color),vector(m.surface),material(m.material),m.modelLabel,reinterpret_cast<std::uintptr_t>(m.importedModel.get()),slots,m.groundSlab,m.terrainEnabled,m.terrainLodEnabled,m.terrainOwner,Json::array({m.terrainDimensions.x,m.terrainDimensions.y}),reinterpret_cast<std::uintptr_t>(m.terrain.get()),Json::array({m.animator.clip,m.animator.playing,m.animator.loop,m.animator.speed,m.animator.seek,m.animator.seekSerial})});}
        }
        if(buildKey&&o.meshRenderer){mesh.push_back(reinterpret_cast<std::uintptr_t>(o.meshRenderer->terrainDefinition.get()));mesh.push_back(o.meshRenderer->terrainLodStrength);}
        if(o.camera){r.camera=*o.camera;const auto& c=*r.camera;camera=Json::array({vector(c.position),c.yaw,c.pitch,c.roll,c.fieldOfView,c.nearPlane,c.farPlane,c.moveSpeed,c.fastMultiplier,c.mouseSensitivity,c.debugGrid});}
        if(o.light){r.light=*o.light;const auto& l=*r.light;light=Json::array({l.azimuth,l.elevation,vector(l.color),l.intensity,l.angularDiameter});}
        Json point=nullptr,spot=nullptr;
        if(o.pointLight){r.pointLight=*o.pointLight;const auto& l=*r.pointLight;point=Json::array({vector(l.color),l.intensity,l.range,l.enabled,l.debugGrid,l.unlimitedRange,l.radius});}
        if(o.spotLight){r.spotLight=*o.spotLight;const auto& l=*r.spotLight;spot=Json::array({vector(l.color),l.intensity,l.range,l.enabled,l.debugGrid,l.innerDegrees,l.outerDegrees,l.unlimitedRange,l.radius});}
        if(o.player){r.player=o.player->settings();r.playerView=PlayerViewState{o.player->yaw,o.player->pitch,o.player->thirdPerson()};if(o.player->freeRigid())r.playerMotion=PlayerMotionState{o.player->velocity(),o.player->angularVelocity()};r.transform=o.transform();if(r.mesh)r.mesh->importedModel.reset();}
        r.rigidParameters=o.rigidParameters;r.rigidCollision=o.rigidCollision;r.softRestState=o.softRestState;
        if(o.body)r.rigidBody=body(*o.body);
        if(o.softSource){r.softSource=o.softSource;r.softSourceRenderer=o.softSourceRenderer;r.softSourceTransform=o.softSourceTransform;r.rigidSourceTransform=o.rigidSourceTransform;r.softSourceState=o.softSource->capture();}
        if(o.softBody){r.softBody=o.softBody;r.softState=o.softBody->capture();r.transform=o.transform();}
        if(o.assembly) {
            r.assembly=Assembly{&o.assembly->world_,{}};r.assembly->anchor=o.assembly->softAnchor_;if(r.assembly->anchor)r.assembly->anchorState=r.assembly->anchor->capture();
            for(const auto& p:o.assembly->parts_) {
                auto joint=p.hinge;if(joint&&p.joint){joint->lowerDegrees=p.joint->lowerDegrees();joint->upperDegrees=p.joint->upperDegrees();}
                r.assembly->parts.push_back({p.node,p.name,p.fixedParent,p.meshTransform,p.restTransform,p.restRotation,body(*p.body),joint,p.restHinge});
                auto& saved=r.assembly->parts.back();saved.softCache=p.softCache;saved.softRest=p.softRest;saved.soft=p.soft;if(p.softCache)saved.softState=p.softCache->capture();
                parts.push_back(Json::array({p.node,p.name,p.fixedParent,matrix(p.meshTransform),r.assembly->parts.back().rigidBody.key,hinge(joint),matrix(p.restTransform),hinge(p.restHinge),p.soft,p.softCache?p.softCache->GetMass():0,p.softCache?p.softCache->GetBaseStiffness():0,p.softCache?vector(p.softCache->GetPosition()):Json(nullptr),p.softCache?vector(p.softCache->GetRotation()):Json(nullptr),p.softCache?vector(p.softCache->GetScaleXYZ()):Json(nullptr),p.softCache?p.softCache->IsStatic():false,p.softCache?p.softCache->GetActor().getLinearDamping():0,p.softCache?p.softCache->GetPhysicalMaterial().getDynamicFriction():0,p.softCache?p.softCache->GetPhysicalMaterial().getPoissons():0,p.softCache?p.softCache->GetPhysicalMaterial().getElasticityDamping():0,p.softCache?saved.softState->hingeLimits:std::vector<std::pair<float,float>>{}}));
            }
        }
        if(!buildKey)return r;

        r.key=Json::array({reinterpret_cast<std::uintptr_t>(r.softBody.get()),r.softBody?r.softBody->GetMass():0,r.softBody?r.softBody->IsStatic():false,r.softBody?r.softBody->GetBaseStiffness():0,r.softBody?r.softBody->GetPhysicalMaterial().getPoissons():0,r.softBody?r.softBody->GetActor().getLinearDamping():0,r.softBody?r.softBody->GetPhysicalMaterial().getDynamicFriction():0,r.softBody?r.softBody->GetPhysicalMaterial().getElasticityDamping():0,r.disableMultiSelection,r.parentId,r.fixedBaseId,r.name,vector(r.transform.position),vector(r.transform.rotationDegrees),vector(r.transform.scale),mesh,camera,light,point,spot,r.rigidBody?r.rigidBody->key:Json(nullptr),parts});
        r.key.push_back(Json::array({r.specialType,r.particleGenerator,r.specialData,r.specialBox,reinterpret_cast<std::uintptr_t>(r.rigidCollision.get())}));
        if(r.batchGenerator)r.key.push_back(Json::array({r.batchGenerator->prefab,r.batchGenerator->count}));
        if(r.player){const auto& p=*r.player;r.key.push_back(Json::array({p.radius,p.height,p.speed,p.jumpHeight,p.gravity,p.slopeLimit,p.stepOffset,p.skinWidth,p.eyeHeight,p.sensitivity,p.density,p.proxyScale,p.volumeGrowth,p.invisibleWallHeight,p.queryJumpHeight,p.minMoveDistance,p.climbingMode,p.nonWalkableMode,p.slopeLimitEnabled,p.customGravityEnabled,p.physicsMode}));}
        if(r.playerView)r.key.push_back(Json::array({r.playerView->yaw,r.playerView->pitch,r.playerView->thirdPerson}));
        if(r.playerMotion)r.key.push_back(Json::array({vector(r.playerMotion->velocity),vector(r.playerMotion->angularVelocity)}));
        if(r.softState)r.key.push_back(r.softState->hingeLimits);if(r.softSourceState)r.key.push_back(r.softSourceState->hingeLimits);
        return r;
    }
    static std::unique_ptr<Object> instantiateObject(Scene& scene,const ObjectData& data,Object::Id restoredId=0) {
        const auto* s=&data;const auto id=restoredId?restoredId:data.id;
        auto next=std::make_unique<Object>(s->name);next->persistentId=s->persistentId;next->id_=id;next->parentId_=s->parentId;next->fixedBaseId=s->fixedBaseId;next->transform_=s->transform;next->disableMultiSelection_=s->disableMultiSelection;
        next->batchGenerator=s->batchGenerator;next->specialType=s->specialType;next->particleGenerator=s->particleGenerator;next->specialData=s->specialData;next->specialBox=s->specialBox;
        auto* world=scene.editorPhysicsWorld();if(!world&&s->assembly)world=s->assembly->world;
        if(s->mesh){next->meshRenderer=std::make_unique<MeshRenderer>(*s->mesh);
            if(auto* current=scene.findObject(id);current&&current->meshRenderer&&current->meshRenderer->importedModel==s->mesh->importedModel)next->meshRenderer->animationPose=current->meshRenderer->animationPose;
        }
        if(s->camera){next->camera=std::make_unique<SceneCamera>(*s->camera);next->camera->reset();}
        if(s->light)next->light=std::make_unique<DirectionalLight>(*s->light);
        if(s->pointLight)next->pointLight=std::make_unique<PointLight>(*s->pointLight);
        if(s->spotLight)next->spotLight=std::make_unique<SpotLight>(*s->spotLight);
        if(s->player){if(!world)throw std::runtime_error("Player physics unavailable");next->player=std::make_unique<PlayerController>(*world,*s->player,s->transform.position,s->transform.scale);next->player->setRotation(s->transform.rotationDegrees);next->player->yaw=next->player->freeRigid()?-90.f:-s->transform.rotationDegrees.y-90.f;if(s->playerView){next->player->yaw=s->playerView->yaw;next->player->pitch=s->playerView->pitch;next->player->setThirdPerson(s->playerView->thirdPerson);}if(next->meshRenderer)next->meshRenderer->importedModel=next->player->surface();if(s->playerMotion)next->player->setVelocity(s->playerMotion->velocity,s->playerMotion->angularVelocity);next->player->setEnabled(false);}

        next->rigidParameters=s->rigidParameters;next->rigidCollision=s->rigidCollision;next->softRestState=s->softRestState;
        if(s->rigidBody)next->body=restoreBody(*s->rigidBody,world);
        if(auto* current=scene.findObject(id);current&&current->softSource)current->softSource->SetRigidReplacement(nullptr);
        if(s->softSource){next->softSource=s->softSource;next->softSourceRenderer=s->softSourceRenderer;next->softSourceTransform=s->softSourceTransform;next->rigidSourceTransform=s->rigidSourceTransform;next->softSource->restore(*s->softSourceState);}
        if(s->softBody){next->softBody=s->softBody;next->softBody->restore(*s->softState);}
        if(s->assembly) {
            next->assembly=std::unique_ptr<PrefabAssembly>(new PrefabAssembly(*world,*next->body));
            for(const auto& p:s->assembly->parts) {
                PrefabAssembly::Part part;part.node=p.node;part.name=p.name;part.fixedParent=p.fixedParent;part.meshTransform=p.meshTransform;
                part.restTransform=p.restTransform;part.restRotation=p.restRotation;part.hinge=p.joint;part.restHinge=p.restHinge;
                part.body=restoreBody(p.rigidBody,world);next->assembly->parts_.push_back(std::move(part));
            }
            if(!s->assembly->anchor)next->assembly->rebuildJoints();
        }
        if(next->meshRenderer)next->meshRenderer->updateRoad(next->transform().scale);
        return next;
    }
    static void restoreSoftAssembly(Object& object,const ObjectData& data) {
        const auto* s=&data;
        if(s->assembly&&s->assembly->anchor){auto& assembly=*object.assembly;assembly.softAnchor_=s->assembly->anchor;assembly.softAnchor_->restore(*s->assembly->anchorState);
            for(std::size_t i=0;i<s->assembly->parts.size();++i){const auto& saved=s->assembly->parts[i];auto& part=assembly.parts_[i];part.softCache=saved.softCache;part.softRest=saved.softRest;part.soft=saved.soft;if(part.softCache)part.softCache->restore(*saved.softState);}assembly.rebindSoftCaches();}
    }
    static void restoreObject(Scene& scene,Object::Id id,const std::optional<ObjectData>& s,bool preserveParticles=false) {
        if(!s){scene.destroyObject(id);return;}
        auto next=instantiateObject(scene,*s,id);
        next->fractureOrigin=s->fractureOrigin;next->separatingFromParent=s->separating;
#ifdef ENGINE_BLAST
        std::optional<Scene::BreakState> damage;
        if(s->damage)damage=s->damage->restore();
        if(next->fractureOrigin)next->forEachCollisionBody([](RigidBody& body){fracture::protectDebris(body);});
#endif
        // End interaction before releasing any actors referenced by the editor.
        scene.selectObject(nullptr);
        Object* restored=nullptr;
        if(auto* existing=scene.findObject(id)) {
            existing->assembly.reset();if(existing->softBody&&existing->softBody!=next->softBody)existing->softBody->SetSceneEnabled(false);
            // Property history replaces the object, but generation has its own history entry.
            if(preserveParticles&&!existing->particleGenerator.empty()&&existing->particleGenerator==next->particleGenerator)
                next->specialRuntime=std::move(existing->specialRuntime);
            *existing=std::move(*next);restored=existing;
        } else {
            const auto pos=std::min(s->index,scene.objects_.size());restored=next.get();scene.objects_.insert(scene.objects_.begin()+pos,std::move(next));
        }
#ifdef ENGINE_BLAST
        if(damage)scene.fractureStates.insert_or_assign(id,std::move(*damage));
        else scene.fractureStates.erase(id);
        if(restored->separatingFromParent){
            auto* parent=scene.findObject(restored->fractureOrigin);
            if(parent&&parent->assembly&&!parent->assembly->parts().empty()){
                auto family=parent->assembly->parts().front().body->collisionFamily();
                if(family)restored->forEachCollisionBody([&](RigidBody& body){body.applyFamilyFilter(family,true);});
            }
        }
#endif
        restoreSoftAssembly(*restored,*s);
        scene.resolveParents();if(restored->softSource){restored->softSource->SetSceneEnabled(false);restored->softSource->SetRigidReplacement(restored->body.get(),true);}restored->setSceneEnabled(true);scene.restoreSpecialObject(*restored);
    }
    struct SceneData {std::vector<Scene::SelectionItem> selectionItems;std::vector<Object::Id> selectedIds;std::map<Object::Id,ObjectData> objects;Object::Id selected=0,activeCamera=0,activeLight=0;std::size_t node=Scene::noNode;std::pair<Object::Id,Object::Id> defaults;};
    static SceneData selection(Scene& scene) {
        SceneData r;r.selectionItems=scene.selectionItems();r.selectedIds=scene.selectedIds();if(auto* o=scene.selectedObject())r.selected=o->id();r.node=scene.selectedNode();r.activeCamera=scene.activeCameraId_;r.activeLight=scene.activeLightId_;r.defaults=scene.editorDefaults();return r;
    }
    static SceneData scene(Scene& scene) {
        SceneData r;r.selectionItems=scene.selectionItems();r.selectedIds=scene.selectedIds();if(auto* o=scene.selectedObject())r.selected=o->id();r.node=scene.selectedNode();r.activeCamera=scene.activeCameraId_;r.activeLight=scene.activeLightId_;r.defaults=scene.editorDefaults();
        std::size_t i=0;for(const auto& o:scene.objects())r.objects.emplace(o->id(),object(*o,i++));return r;
    }
    static void restoreSelection(Scene& scene,const SceneData& s) {
        scene.selectObject(nullptr);
        if(!s.selectionItems.empty())scene.selectHierarchyItems(s.selectionItems);else if(!s.selectedIds.empty())scene.selectHierarchyObjects(s.selectedIds,s.node);
        else if(s.selected)scene.selectHierarchyObjects({s.selected},s.node);
        scene.activeCameraId_=s.activeCamera;scene.activeLightId_=s.activeLight;
    }
    static void restoreScene(Scene& scene,const SceneData& s) {
        while(scene.objectCount())scene.destroyObject(scene.objectAt(0)->id());
        for(const auto& [id,object]:s.objects)restoreObject(scene,id,object);
        restoreSelection(scene,s);scene.restoreEditorDefaults(s.defaults);
    }
    struct PrefabCache {std::vector<Prefab> entries,overrides;};
    static PrefabCache prefabCache(){return {Prefab::entries(),Prefab::overrides_};}
    static void restorePrefabCache(const PrefabCache& s){Prefab::entries()=s.entries;Prefab::overrides_=s.overrides;}
    static Json cacheKey(const PrefabCache& s){Json r=Json::array();for(const auto& p:s.entries)r.push_back(prefab(p));return r;}
};
}
