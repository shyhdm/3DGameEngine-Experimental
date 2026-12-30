// Included after Scene. Runtime type changes retain object identity and assembly bonds.
namespace engine {
// Aggregate the active physics representation, never a dormant conversion cache.
inline int Scene::physicsStaticState(const Object& source,std::size_t node) const {
    if(source.assembly&&node<source.assembly->parts().size())return source.assembly->parts()[node].isStatic()?1:0;
    int state=-2;const auto include=[&](bool value){if(state==-2)state=value?1:0;else if(state!=(value?1:0))state=-1;};
    const auto collect=[&](const Object& object){
        if(object.assembly){include(object.body->GetProperties().isStatic);for(const auto& part:object.assembly->parts())include(part.isStatic());}
        else if(object.softBody)include(object.softBody->IsStatic());else if(object.body)include(object.body->GetProperties().isStatic);
    };
    collect(source);for(auto* child:descendants(source.id()))collect(*child);return state;
}
inline void Scene::setPhysicsStatic(Object& source,bool value,std::size_t node) {
    if(node!=noNode){if(!source.assembly||node>=source.assembly->parts().size())throw std::invalid_argument("Invalid assembly node.");source.assembly->setNodeStatic(node,value);return;}
    auto targets=descendants(source.id());targets.insert(targets.begin(),&source);
    for(auto* object:targets){if(object->meshRenderer&&(object->meshRenderer->groundSlab||object->meshRenderer->terrainEnabled))continue;
        if(object->assembly)object->assembly->setStatic(value);else if(object->softBody)object->softBody->SetStatic(value);else if(object->body)object->body->SetStatic(value);
    }
    syncFixedJoints();
}
inline int Scene::physicalType(const Object& source,std::size_t node) const {
    if(source.assembly&&node<source.assembly->parts().size())return source.assembly->parts()[node].soft?1:breakable(source,node)?2:0;
    int result=-2;const auto include=[&](int value){if(value==-2)return;if(result==-2)result=value;else if(result!=value)result=-1;};
    const auto collect=[&](const Object& object){if(object.assembly){for(std::size_t i=0;i<object.assembly->parts().size();i++)include(object.assembly->parts()[i].soft?1:breakable(object,i)?2:0);}else include(object.softBody?1:object.body?(breakable(object)?2:0):-2);};
    collect(source);for(auto* child:descendants(source.id()))collect(*child);
    return result;
}
inline void Scene::makeRigid(Object& object,std::unique_ptr<RigidBody> preserved) {
    if(!object.softBody)return;
    auto* world=editorPhysicsWorld();if(!world)throw std::runtime_error("Physics world unavailable.");
    auto soft=object.softBody;soft->RefreshRigidPose();soft->RefreshCpuGeometry();
    const auto pose=object.transform();const float mass=soft->GetMass();const bool isStatic=soft->IsStatic();
    auto current=soft->capture();glm::vec3 velocity(0);
    for(auto v:current.velocity)velocity+=glm::vec3(v.x,v.y,v.z);
    if(!current.velocity.empty())velocity/=float(current.velocity.size());
    // Discard deformation, not topology or attachment metadata. Keeping the dormant
    // FEM actor in its rest shape also prevents old dents returning on the next switch.
    if(object.softRestState){
        const auto& rest=*object.softRestState;
        current.simulation=rest.simulation;current.velocity=rest.velocity;current.collision=rest.collision;current.rest=rest.rest;
        current.rotation=rest.rotation;current.scale=rest.scale;current.mass=rest.mass;
        current.centerAnchors=rest.centerAnchors;current.isStatic=rest.isStatic;
        soft->restore(current);soft->SetTransform(pose.position,pose.rotationDegrees,pose.scale);
        soft->SetMass(mass);soft->SetStatic(isStatic);soft->SetVelocity(velocity);
    }
    const bool keep=bool(preserved);
    std::shared_ptr<ModelData> model;
    if(keep||!object.rigidCollision)
        model=object.meshRenderer->importedModel?std::make_shared<ModelData>(*object.meshRenderer->importedModel):std::make_shared<ModelData>(ModelBuilder::Create(object.meshRenderer->model));
    RigidBodyDesc desc;
    if(object.rigidCollision){
        desc=*object.rigidCollision;
        // Match RigidBody::replacement for a static triangle mesh made dynamic.
        if(desc.triangleCollision&&!isStatic){desc.triangleCollision=false;desc.shape=BodyShape::ConvexMesh;}
    }else if(!keep){
        // Native soft objects and legacy files have no rigid collision recipe.
        auto collision=model;
        if(!object.meshRenderer->importedModel&&object.meshRenderer->model==ModelType::Plane){
            collision=std::make_shared<ModelData>(ModelBuilder::Create(ModelType::Box));for(auto& v:collision->vertices)v.position.y=v.position.y*.12f-.06f;
        }
        desc.shape=BodyShape::ConvexMesh;desc.generation.mode=CollisionMode::SingleConvex;
        desc.collisionIndices=collision->indices;
        for(const auto& v:collision->vertices)desc.collisionVertices.push_back(v.position);
    }
    desc.position=pose.position;desc.rotation=glm::quat(glm::radians(pose.rotationDegrees));desc.size=pose.scale;desc.isStatic=isStatic;
    if(object.rigidParameters){desc.staticFriction=object.rigidParameters->staticFriction;desc.restitution=object.rigidParameters->restitution;}
    desc.dynamicFriction=soft->GetPhysicalMaterial().getDynamicFriction();if(!object.rigidParameters)desc.staticFriction=desc.dynamicFriction;
    auto rigid=keep?std::move(preserved):std::make_unique<RigidBody>(*world,desc);
    if(!keep&&!desc.isStatic){rigid->SetMass(soft->GetMass());rigid->SetDamping(soft->GetActor().getLinearDamping(),object.rigidParameters?object.rigidParameters->angularDamping:PhysicsDefaults::angularDamping);
        auto state=soft->capture();glm::vec3 velocity(0);for(auto v:state.velocity)velocity+=glm::vec3(v.x,v.y,v.z);if(!state.velocity.empty())rigid->SetVelocity(velocity/float(state.velocity.size()));}
    const auto initialRigid=Object::fromMatrix(rigid->GetMatrix());
    if(keep){
        const auto local=glm::inverse(rigid->GetMatrix())*pose.matrix();
        const auto normal=glm::transpose(glm::inverse(glm::mat3(local)));
        const auto transform=[&](auto& vertices){for(auto& v:vertices){v.position=glm::vec3(local*glm::vec4(v.position,1));v.normal=glm::normalize(normal*v.normal);if(glm::length(glm::vec3(v.tangent))>0)v.tangent=glm::vec4(glm::normalize(glm::mat3(local)*glm::vec3(v.tangent)),v.tangent.w);}};
        transform(model->vertices);for(auto& part:model->parts){auto mesh=std::make_shared<ModelData>(*part.mesh);transform(mesh->vertices);part.mesh=mesh;}
    }
    object.rigidSourceTransform=initialRigid;
    object.rigidSourceTransform.scale=rigid->GetProperties().scale;
    auto renderer=std::make_unique<MeshRenderer>(*object.meshRenderer);
    if(keep){renderer->model=ModelType::Imported;renderer->importedModel=model;}
    renderer->animationPose.reset();
    object.softSourceTransform=object.transform();object.softSourceRenderer=std::make_shared<MeshRenderer>(*object.meshRenderer);
    // Bind before removing the FEM actor so the current hinge frame is available.
    soft->SetRigidReplacement(rigid.get());soft->SetSceneEnabled(false);
    object.softSource=soft;object.softBody.reset();object.body=std::move(rigid);object.meshRenderer=std::move(renderer);
    object.body->SetSceneEnabled(true);object.rigidCollision.reset();
}
inline void Scene::makeSoft(Object& object) {
    if(object.softBody||!object.body)return;
    auto* world=editorPhysicsWorld();if(!world||!world->UsesGpu())throw std::runtime_error("Soft bodies require GPU physics.");
    if(object.meshRenderer&&(object.meshRenderer->groundSlab||object.meshRenderer->terrainEnabled))throw std::runtime_error("Ground and terrain must remain rigid.");
    if(!object.softSource&&object.meshRenderer&&object.meshRenderer->importedModel){convertToSoft(object);return;}
    const auto properties=object.body->GetProperties();
    const auto collision=object.body->captureCollision();
    if(object.softSource) {
        auto soft=object.softSource;const auto old=object.softSourceTransform;
        auto target=Object::fromMatrix(object.body->GetMatrix()*glm::inverse(object.rigidSourceTransform.matrix())*old.matrix());
        // Keep exact axis equality for sphere/capsule geometry across repeated rotations.
        if(old.scale==object.rigidSourceTransform.scale)target.scale=properties.scale;
        soft->SetRigidReplacement(nullptr);
        soft->SetTransform(target.position,target.rotationDegrees,target.scale);
        soft->SetStatic(properties.isStatic);if(!properties.isStatic&&properties.mass>0)soft->SetMass(properties.mass);
        soft->SetDynamicFriction(properties.dynamicFriction);soft->SetLinearDamping(properties.linearDamping);
        soft->SetVelocity(properties.velocity);
        auto restored=std::make_unique<MeshRenderer>(*object.meshRenderer);restored->model=object.softSourceRenderer->model;restored->importedModel=object.softSourceRenderer->importedModel;
        object.rigidParameters=properties;object.rigidCollision=collision;
        object.body.reset();object.meshRenderer=std::move(restored);object.softBody=std::move(soft);
        object.softSource.reset();object.softSourceRenderer.reset();object.softBody->SetSceneEnabled(true);return;
    }
    if(!object.meshRenderer)throw std::runtime_error("Object has no convertible mesh.");
    auto soft=std::make_shared<SoftBody>(*world,object.meshRenderer->model,properties.position,properties.velocity,1.f,properties.mass,4);
    soft->SetTransform(properties.position,properties.rotationDegrees,properties.scale);if(properties.mass>0)soft->SetMass(properties.mass);
    soft->SetStatic(properties.isStatic);soft->SetDynamicFriction(properties.dynamicFriction);soft->SetLinearDamping(properties.linearDamping);
    object.softRestState=std::make_shared<SoftBody::Snapshot>(soft->capture());
    object.rigidParameters=properties;object.rigidCollision=collision;
    object.body.reset();object.softBody=std::move(soft);
}
inline void Scene::setPhysicsType(Object& source,bool soft,std::size_t node) {
    if(soft&&(!editorPhysicsWorld()||!editorPhysicsWorld()->UsesGpu()))throw std::runtime_error("Soft bodies require GPU physics.");
    if(source.assembly) {
        const auto count=source.assembly->parts().size();if(node!=noNode&&node>=count)throw std::invalid_argument("Invalid assembly node.");
        if(soft&&!source.assembly->hasSoftCache()){
            convertToSoft(source);
            for(std::size_t i=0;i<count;++i)if(node!=noNode&&i!=node)source.assembly->setPartSoft(i,false,true);
        }else for(std::size_t i=0;i<count;++i)if(node==noNode||i==node)source.assembly->setPartSoft(i,soft);
        source.assembly->rebindSoftCaches();
        if(node==noNode)source.specialData.erase("fracture");
        else if(source.specialData.contains("fracture")){
            auto& cfg=source.specialData["fracture"];cfg.erase("all");cfg.erase(std::to_string(source.assembly->parts()[node].node));
            if(cfg.empty())source.specialData.erase("fracture");
        }
        selectHierarchyObjects({source.id()},node);return;
    }
    auto targets=descendants(source.id());targets.insert(targets.begin(),&source);
    // Validate the whole selection before changing any actor.
    for(auto* target:targets)if(soft&&target->body&&target->meshRenderer){
        if(target->meshRenderer->groundSlab||target->meshRenderer->terrainEnabled)throw std::runtime_error("Ground and terrain must remain rigid.");
        if(target->meshRenderer->importedModel&&target->meshRenderer->importedModel->animation)throw std::runtime_error("Animated meshes cannot be soft bodies.");
    }
    const auto selected=source.id();
    for(auto* target:targets)if(target->assembly)setPhysicsType(*target,soft);else {
        if(soft)makeSoft(*target);else makeRigid(*target);
        target->specialData.erase("fracture");
    }
    selectHierarchyObjects({selected});
}
} // namespace engine
