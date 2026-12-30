// RuntimeProbe member. The only actuator is the same pointer path as a viewport drag.
// Check occlusion before pressing so an unrelated object is never dragged.
void driveGrab(Scene& scene,int width,int height){
#ifdef ENGINE_BLAST
    const auto tick=scene.editorPhysicsWorld()->SimulationRevision();
    if(tick==impactLast_)return;
    impactLast_=tick;
    const auto root=previewIds_.front();
    auto& test=profile_.at("blast_test");
    auto& camera=*scene.camera();
    const auto eye=camera.position;
    auto ray=[&](glm::vec3 world,glm::vec3& dir){
        auto p=camera.projection(float(width)/height)*camera.view()*glm::vec4(world,1);
        return p.w>0&&MousePicker::MakeRay(camera,(p.x/p.w+1)*width*.5,(1-p.y/p.w)*height*.5,width,height,dir);
    };
    unsigned pieces=0;
    for(auto& o:scene.objects())if(o->fractureOrigin==root)++pieces;
    if(!grip_){
        if(impactLog_.size()>=test.value("shots",4u))return;
        bool preferBranch=impactLog_.size()==(test.value("branch",false)?1u:2u);
        std::vector<Object*> candidates;
        for(auto& o:scene.objects())if((o->id()==root||o->fractureOrigin==root)&&o->body&&scene.breakable(*o))
            candidates.push_back(o.get());
        std::sort(candidates.begin(),candidates.end(),[&](Object* a,Object* b){
            auto x=a->body->GetProperties().mass,y=b->body->GetProperties().mass;
            return preferBranch?x<y:x>y;
        });
        for(auto* o:candidates){
            auto* actor=o->body->GetActor();auto box=actor->getWorldBounds(1.f);
            auto c=box.getCenter(),e=box.getExtents();
            for(float x:{0.f,.45f,-.45f,.75f,-.75f})for(float y:{0.f,.45f,-.45f,.75f,-.75f}){
                glm::vec3 dir;
                if(!ray({c.x+x*e.x,c.y+y*e.y,c.z},dir))continue;
                physx::PxRaycastBuffer hit;
                if(!scene.editorPhysicsWorld()->GetScene().raycast({eye.x,eye.y,eye.z},{dir.x,dir.y,dir.z},100,hit)
                   ||!hit.hasBlock||hit.block.actor!=actor)continue;
                grabPoint_=eye+dir*hit.block.distance;
                scene.surfacePointer(0,eye,dir,true,true);
                grabHeld_=true;
                probe::require(scene.manipulatingObject()&&scene.selectedObject()==o,"Mouse failed to pick intended fragment");
                grip_=o->id();grabStart_=tick;
                auto& state=scene.fractureStates.at(grip_);
                impactLog_.push_back({{"id",grip_},{"step",tick-impactStart_},{"before",pieces},{"generation",state.generation},
                    {"mass",o->body->GetProperties().mass},{"chunks",state.actor?NvBlastActorGetGraphNodeCount(state.actor,nullptr):unsigned(state.asset->pieces.size())},
                    {"height",0.f},{"down",0.f},{"lowest",100.f},{"contact",0.f},{"held_split",false}});
                return;
            }
        }
        return;
    }
    auto& log=impactLog_.back();
    auto age=tick-grabStart_;
    auto* o=scene.findObject(grip_);
    if(o&&o->body){
        auto p=o->body->GetProperties();
        log["height"]=std::max(log.at("height").get<float>(),p.position.y);
        log["down"]=std::max(log.at("down").get<float>(),-p.velocity.y);
        if(age>=29)log["lowest"]=std::min(log.at("lowest").get<float>(),o->body->GetActor()->getWorldBounds(1.f).minimum.y);
        auto it=scene.fractureStates.find(grip_);
        if(it!=scene.fractureStates.end())log["contact"]=std::max(log.at("contact").get<float>(),it->second.pending.speed);
    }
    if(grabHeld_){
        if(!o||age>=50){
            log["held_split"]=!o;
            log["release"]=tick-impactStart_;
            scene.surfacePointer(0,{},{},false,false);grabHeld_=false;
        }else{
            glm::vec3 dir,point=grabPoint_;
            point.y=age<28?test.value("lift",2.3f):-.55f;
            if(ray(point,dir))scene.surfacePointer(0,eye,dir,false,true);
            else if(MousePicker::MakeRay(camera,width*.5,age<28?1:height-1,width,height,dir))
                scene.surfacePointer(0,eye,dir,false,true);
        }
    }
    if(age>=56){
        log["after"]=pieces;log["split"]=!o;grip_=0;
    }
#endif
}
