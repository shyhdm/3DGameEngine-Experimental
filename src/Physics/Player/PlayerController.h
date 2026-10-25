#pragma once
#include "Physics/PhysicsWorld/PhysicsWorld.h"
#include <characterkinematic/PxControllerManager.h>
#include <characterkinematic/PxCapsuleController.h>
#include <array>
namespace engine {
struct PlayerViewState {float yaw=-90,pitch=0;bool thirdPerson=false;};
struct PlayerMotionState {glm::vec3 velocity{},angularVelocity{};};
struct PlayerControllerSettings {
 float radius=.35f,height=1.8f,speed=5,jumpHeight=1.2f,gravity=-PhysicsDefaults::gravity,slopeLimit=45,stepOffset=.3f,skinWidth=.04f,eyeHeight=1.6f,sensitivity=.12f;
 float density=10,proxyScale=.8f,volumeGrowth=1.5f,invisibleWallHeight=0,queryJumpHeight=0,minMoveDistance=.00001f;int climbingMode=1,nonWalkableMode=1,physicsMode=0;bool slopeLimitEnabled=true,customGravityEnabled=false;
 bool operator==(const PlayerControllerSettings&)const=default;
 void validate()const {
  const float values[]={radius,height,speed,jumpHeight,gravity,slopeLimit,stepOffset,skinWidth,eyeHeight,sensitivity,density,proxyScale,volumeGrowth,invisibleWallHeight,queryJumpHeight,minMoveDistance};for(float v:values)if(!std::isfinite(v))throw std::invalid_argument("控制器参数必须为有限数值");
  if(radius<.05f||radius>10||height<radius*2+.01f||height>30||speed<0||speed>100||jumpHeight<0||jumpHeight>20||gravity<.1f||gravity>100||slopeLimit<0||slopeLimit>89||stepOffset<0||stepOffset>height||skinWidth<.005f||skinWidth>radius*.5f||eyeHeight<.05f||eyeHeight>height||sensitivity<.01f||sensitivity>2||density<=0||density>10000||proxyScale<.1f||proxyScale>1||volumeGrowth<1||volumeGrowth>5||invisibleWallHeight<0||invisibleWallHeight>100||queryJumpHeight<0||queryJumpHeight>100||minMoveDistance<0||minMoveDistance>1||climbingMode<0||climbingMode>1||nonWalkableMode<0||nonWalkableMode>1||physicsMode<0||physicsMode>1)throw std::invalid_argument("控制器参数范围不正确：高度须大于两倍半径，台阶不超过高度，皮肤宽度不超过半径的一半");
 }
};
class PlayerController final {
public:
 PlayerController(PhysicsWorld& world,const PlayerControllerSettings& settings,glm::vec3 center,glm::vec3 scale={1,1,1}):state_(world.state_){configure(settings,center,scale);pushContacts_.attach(*state_->context->physics);}
 const PlayerControllerSettings& settings()const{return settings_;}
 bool freeRigid()const{return settings_.physicsMode==1;}
 bool thirdPerson()const{return thirdPerson_;}
 void setThirdPerson(bool enabled){thirdPerson_=enabled;}
 glm::vec3 position()const{if(dynamic_){const auto p=dynamic_->getGlobalPose().p;return {p.x,p.y,p.z};}const auto p=controller_->getPosition();return {float(p.x),float(p.y),float(p.z)};}
 glm::quat orientation()const{if(!dynamic_)return glm::quat(glm::radians(glm::vec3(0,-yaw-90.f,0)));const auto q=dynamic_->getGlobalPose().q;return {q.w,q.x,q.y,q.z};}
 glm::vec3 rotationDegrees()const{return freeRigid()?glm::degrees(glm::eulerAngles(orientation())):glm::vec3(0,-yaw-90.f,0);}
 void setRotation(glm::vec3 degrees){if(dynamic_){auto p=dynamic_->getGlobalPose();const auto q=glm::quat(glm::radians(degrees));p.q={q.x,q.y,q.z,q.w};dynamic_->setGlobalPose(p);havePreviousPose_=renderReady_=false;}}
 void turnLocalYaw(float degrees){
  if(!std::isfinite(degrees)||degrees==0)return;
  if(dynamic_){auto pose=dynamic_->getGlobalPose();pose.q=(pose.q*physx::PxQuat(-glm::radians(degrees),physx::PxVec3(0,1,0))).getNormalized();dynamic_->setGlobalPose(pose);const auto turn=glm::angleAxis(-glm::radians(degrees),glm::vec3(0,1,0));if(havePreviousPose_)previousRotation_=glm::normalize(previousRotation_*turn);if(renderReady_)renderRotation_=glm::normalize(renderRotation_*turn);}
  else yaw=std::remainder(yaw+degrees,360.f);
 }
 glm::vec3 velocity()const{if(!dynamic_)return {horizontalVelocity_.x,grounded_?0.f:verticalSpeed_,horizontalVelocity_.z};const auto v=dynamic_->getLinearVelocity();return {v.x,v.y,v.z};}
 glm::vec3 angularVelocity()const{if(!dynamic_)return {};const auto v=dynamic_->getAngularVelocity();return {v.x,v.y,v.z};}
 void setVelocity(glm::vec3 v,glm::vec3 w={}){if(dynamic_){dynamic_->setLinearVelocity({v.x,v.y,v.z});dynamic_->setAngularVelocity({w.x,w.y,w.z});}}
 void setPosition(glm::vec3 p){if(dynamic_){auto pose=dynamic_->getGlobalPose();pose.p={p.x,p.y,p.z};dynamic_->setGlobalPose(pose);}else controller_->setPosition({p.x,p.y,p.z});verticalSpeed_=0;horizontalVelocity_={};pushContacts_.clear();grounded_=false;havePreviousPose_=renderReady_=false;jumpBalanceTime_=landingGrace_=0;jumpAirborne_=false;}
 bool grounded()const{return grounded_;}
 float gravity()const{return settings_.customGravityEnabled?settings_.gravity:-state_->scene->getGravity().y;}
 void stopInput(){if(dynamic_&&uprightRequested_)brakingTime_=.8f;drive_={};jumpRequested_=uprightRequested_=false;sprint_=false;stepTime_=0;}
 bool stepping()const{return stepTime_>0;}
 void resetMotion(){verticalSpeed_=0;horizontalVelocity_={};pushContacts_.clear();grounded_=false;stopInput();havePreviousPose_=renderReady_=false;}
 float yaw=-90,pitch=0;
 void configure(const PlayerControllerSettings& requested,glm::vec3 center,glm::vec3 scale){
  requested.validate();auto settings=requested;
  // Keep forced descent for both legacy scene values; horizontal collision is solved before gravity.
  settings.nonWalkableMode=1;if(glm::any(glm::lessThanEqual(scale,glm::vec3(.01f))))throw std::invalid_argument("玩家缩放必须大于0.01");
  const float radius=settings.radius*std::max(scale.x,scale.z),height=settings.height*scale.y;
  if(height<=2*radius+.001f)throw std::invalid_argument("玩家缩放后的总高必须大于两倍半径");
  const bool enabled=!actor()||bool(actor()->getScene());
  const bool hadActor=actor()!=nullptr;const auto previousVelocity=velocity();
  const bool switching=hadActor&&settings.physicsMode!=settings_.physicsMode;
  const float fallingSpeed=dynamic_?velocity().y:verticalSpeed_;float nextYaw=yaw,nextPitch=pitch;
  if(switching){
   if(settings.physicsMode==1)nextYaw=-90.f;
   else {const float y=glm::radians(yaw),p=glm::radians(pitch);const auto direction=orientation()*glm::vec3(std::cos(y)*std::cos(p),std::sin(p),std::sin(y)*std::cos(p));nextYaw=glm::degrees(std::atan2(direction.z,direction.x));nextPitch=glm::degrees(std::asin(std::clamp(direction.y,-1.f,1.f)));}
  }
  if(settings.physicsMode==1){
   auto& physics=*state_->context->physics;const bool retain=bool(dynamic_);const auto rotation=orientation();const auto v=velocity(),w=angularVelocity();
   physics_detail::Owner<physx::PxMaterial> material(physics_detail::Require(physics.createMaterial(PhysicsDefaults::staticFriction,PhysicsDefaults::dynamicFriction,PhysicsDefaults::restitution)));
   physics_detail::Owner<physx::PxRigidDynamic> body(physics_detail::Require(physics.createRigidDynamic(physx::PxTransform({center.x,center.y,center.z},{rotation.x,rotation.y,rotation.z,rotation.w}))));
   auto* shape=physx::PxRigidActorExt::createExclusiveShape(*body,physx::PxCapsuleGeometry(radius,(height-2*radius)*.5f),*material);if(!shape)throw std::runtime_error("Cannot create player capsule collision");
   shape->setLocalPose(physx::PxTransform(physx::PxQuat(physx::PxHalfPi,physx::PxVec3(0,0,1))));shape->setContactOffset(settings.skinWidth*std::max(scale.x,scale.z));
   physx::PxRigidBodyExt::updateMassAndInertia(*body,settings.density);body->setLinearDamping(PhysicsDefaults::linearDamping);body->setAngularDamping(PhysicsDefaults::angularDamping);body->setRigidBodyFlag(physx::PxRigidBodyFlag::eENABLE_CCD,true);body->setSolverIterationCounts(8,2);
   if(retain){body->setLinearVelocity({v.x,v.y,v.z});body->setAngularVelocity({w.x,w.y,w.z});}else if(switching)body->setLinearVelocity({previousVelocity.x,previousVelocity.y,previousVelocity.z});
   controller_.reset();dynamic_=std::move(body);material_=std::move(material);settings_=settings;scale_=scale;height_=height;resetMotion();yaw=nextYaw;pitch=nextPitch;if(switching){balanceLatched_=false;brakingTime_=0;jumpBalanceTime_=landingGrace_=0;jumpAirborne_=false;}if(enabled)state_->scene->addActor(*dynamic_);return;
  }
  auto& manager=state_->playerControllers();
  auto material=physics_detail::Owner<physx::PxMaterial>(state_->context->physics->createMaterial(.5f,.5f,0));
  physx::PxCapsuleControllerDesc desc;desc.reportCallback=&pushContacts_;desc.material=material.get();desc.radius=radius;desc.height=height-2*radius;desc.position={center.x,center.y,center.z};desc.upDirection={0,1,0};desc.slopeLimit=settings.slopeLimitEnabled?std::cos(glm::radians(settings.slopeLimit)):0;desc.stepOffset=std::min(settings.stepOffset*scale.y,height);desc.contactOffset=settings.skinWidth*std::max(scale.x,scale.z);desc.climbingMode=static_cast<physx::PxCapsuleClimbingMode::Enum>(settings.climbingMode);desc.nonWalkableMode=static_cast<physx::PxControllerNonWalkableMode::Enum>(settings.nonWalkableMode);desc.maxJumpHeight=settings.queryJumpHeight;desc.invisibleWallHeight=settings.invisibleWallHeight;desc.density=settings.density;desc.scaleCoeff=settings.proxyScale;desc.volumeGrowth=settings.volumeGrowth;
  if(!desc.isValid())throw std::invalid_argument("无效的角色控制器形状");auto* controller=static_cast<physx::PxCapsuleController*>(manager.createController(desc));if(!controller)throw std::runtime_error("Cannot create capsule character controller");
  dynamic_.reset();controller_.reset(controller);material_=std::move(material);settings_=settings;scale_=scale;height_=height;resetMotion();yaw=nextYaw;pitch=nextPitch;if(hadActor)horizontalVelocity_={previousVelocity.x,0,previousVelocity.z};if(switching){verticalSpeed_=fallingSpeed;balanceLatched_=false;brakingTime_=0;jumpBalanceTime_=landingGrace_=0;jumpAirborne_=false;}if(!enabled)setEnabled(false);
 }
 // Property edits keep the foot plane fixed; explicit transform/restore still use configure's center.
 float minimumHeight(float radius)const{return std::max(2*radius+.01f,(2*radius*std::max(scale_.x,scale_.z)+.002f)/scale_.y);}
 float maximumRadius()const{return std::max(settings_.radius,std::min({10.f,(settings_.height-.011f)*.5f,(height_-.002f)/(2*std::max(scale_.x,scale_.z))}));}
 void editSettings(PlayerControllerSettings settings){
  settings.radius=std::clamp(std::isfinite(settings.radius)?settings.radius:settings_.radius,.05f,maximumRadius());
  settings.height=std::clamp(std::isfinite(settings.height)?settings.height:settings_.height,minimumHeight(settings.radius),30.f);
  if(settings.height!=settings_.height){settings.eyeHeight=std::min(settings.eyeHeight,settings.height-.03f);settings.stepOffset=std::min(settings.stepOffset,settings.height);}
  settings.skinWidth=std::clamp(settings.skinWidth,.005f,settings.radius*.5f);
  settings.eyeHeight=std::clamp(settings.eyeHeight,.05f,settings.height);settings.stepOffset=std::clamp(settings.stepOffset,0.f,settings.height);
  auto center=position();
  if(freeRigid()&&settings.physicsMode==0){const auto up=orientation()*glm::vec3(0,1,0);const float r=settings_.radius*std::max(scale_.x,scale_.z);center.y+=settings.height*scale_.y*.5f-r-(height_*.5f-r)*std::abs(up.y);}
  else center+=(freeRigid()?orientation()*glm::vec3(0,1,0):glm::vec3(0,1,0))*((settings.height-settings_.height)*scale_.y*.5f);
  configure(settings,center,scale_);
 }
 void setEnabled(bool enabled){auto* a=actor();if(enabled&&!a->getScene())state_->scene->addActor(*a);else if(!enabled&&a->getScene())state_->scene->removeActor(*a);}
 physx::PxRigidDynamic* actor()const{return dynamic_?dynamic_.get():controller_?controller_->getActor():nullptr;}
 glm::vec3 eye()const{return position()+(freeRigid()?orientation():glm::quat(1,0,0,0))*glm::vec3(0,-height_*.5f+std::min(settings_.eyeHeight*scale_.y,height_-.03f),0);}
 void move(glm::vec2 input,bool jump,float dt,bool sprint=false,bool upright=false){
  if(!std::isfinite(dt)||dt<=0)return;dt=std::min(dt,.1f);const float length=glm::length(input);if(length>1)input/=length;
  if(dynamic_){const bool active=upright||jump||length>0;if(active){balanceLatched_=true;brakingTime_=0;}else if(uprightRequested_)brakingTime_=.8f;drive_=input;jumpRequested_|=jump;uprightRequested_=active;sprint_=sprint;return;}
  const float angle=glm::radians(yaw);const glm::vec3 forward{std::cos(angle),0,std::sin(angle)},right{-std::sin(angle),0,std::cos(angle)};
  const float acceleration=gravity();
  const bool launching=jump&&grounded_;const auto target=(forward*input.y+right*input.x)*settings_.speed*(sprint?1.5f:1.f);
  if(length>0||(grounded_&&!launching))horizontalVelocity_=target;
  if(launching){verticalSpeed_=std::sqrt(2*std::max(0.f,acceleration)*settings_.jumpHeight);grounded_=false;}
  const int count=std::max(1,int(std::ceil(dt*60)));const float step=dt/count;
  for(int i=0;i<count;++i){
   pushContacts_.velocity={horizontalVelocity_.x,0,horizontalVelocity_.z};pushContacts_.window=dt;
   verticalSpeed_-=acceleration*step;const auto before=position();const auto horizontal=horizontalVelocity_*step;physx::PxControllerCollisionFlags flags;
   const auto moveNative=[&](physx::PxVec3 delta){return controller_->move(delta,settings_.minMoveDistance,step,physx::PxControllerFilters());};
   const bool rising=verticalSpeed_>0;const float nativeStep=controller_->getStepOffset();
   if(rising)flags|=moveNative({0,verticalSpeed_*step,0});
   if(glm::length(horizontal)>settings_.minMoveDistance){
    // Forced-slide retries discard XZ motion. Solve XZ with climb prevention, then keep the forced gravity pass.
    controller_->setNonWalkableMode(physx::PxControllerNonWalkableMode::ePREVENT_CLIMBING);
    if(rising)controller_->setStepOffset(0);
    flags|=moveNative({horizontal.x,0,horizontal.z});
    controller_->setStepOffset(nativeStep);controller_->setNonWalkableMode(physx::PxControllerNonWalkableMode::ePREVENT_CLIMBING_AND_FORCE_SLIDING);
   }
   if(!rising)flags|=moveNative({0,verticalSpeed_*step,0});
   grounded_=flags.isSet(physx::PxControllerCollisionFlag::eCOLLISION_DOWN);
   if(flags.isSet(physx::PxControllerCollisionFlag::eCOLLISION_SIDES)){const auto moved=(position()-before)/step;horizontalVelocity_={moved.x,0,moved.z};}
   if(grounded_&&verticalSpeed_<0)verticalSpeed_=-1;
   if(flags.isSet(physx::PxControllerCollisionFlag::eCOLLISION_UP)&&verticalSpeed_>0)verticalSpeed_=0;
  }

 }
 // Called once per actual physics tick, including when the player has no view/input.
 void simulate(float dt){
  if(!dynamic_){pushContacts_.apply(actor()->getMass()/std::pow(settings_.proxyScale,3.f)*60.f*dt,dt);return;}
  if(!dynamic_->getScene())return;
  previousPosition_=position();previousRotation_=orientation();havePreviousPose_=true;renderReady_=false;
  if(settings_.customGravityEnabled){const auto g=state_->scene->getGravity();dynamic_->addForce({-g.x,-settings_.gravity-g.y,-g.z},physx::PxForceMode::eACCELERATION);}
  struct GroundFilter final:physx::PxQueryFilterCallback{const physx::PxRigidActor* self;explicit GroundFilter(const physx::PxRigidActor* a):self(a){}physx::PxQueryHitType::Enum preFilter(const physx::PxFilterData&,const physx::PxShape* s,const physx::PxRigidActor* a,physx::PxHitFlags&)override{return a==self||!s->getFlags().isSet(physx::PxShapeFlag::eSIMULATION_SHAPE)?physx::PxQueryHitType::eNONE:physx::PxQueryHitType::eBLOCK;}physx::PxQueryHitType::Enum postFilter(const physx::PxFilterData&,const physx::PxQueryHit&,const physx::PxShape*,const physx::PxRigidActor*)override{return physx::PxQueryHitType::eBLOCK;}} filter(dynamic_.get());
  physx::PxShape* shape=nullptr;dynamic_->getShapes(&shape,1);physx::PxSweepHit supports[32];physx::PxSweepBuffer hit(supports,32);const physx::PxQueryFilterData query(physx::PxQueryFlag::eSTATIC|physx::PxQueryFlag::eDYNAMIC|physx::PxQueryFlag::ePREFILTER|physx::PxQueryFlag::eNO_BLOCK);
  state_->scene->sweep(shape->getGeometry(),dynamic_->getGlobalPose()*shape->getLocalPose(),{0,-1,0},.08f,hit,physx::PxHitFlag::eDEFAULT|physx::PxHitFlag::eMTD,query,&filter);
  const float slopeCosine=std::cos(glm::radians(settings_.slopeLimit));grounded_=false;
  for(physx::PxU32 i=0;i<hit.getNbTouches();++i){const auto& normal=hit.getTouch(i).normal;if(normal.y>.35f&&(!settings_.slopeLimitEnabled||normal.y+1e-5f>=slopeCosine))grounded_=true;}
  const auto driveDirection=movementDirection();
  const bool stepAssist=assistStep(driveDirection,dt,*shape,filter,slopeCosine);
  const auto restrictUphill=[&](glm::vec3 value){
   if(!settings_.slopeLimitEnabled||stepAssist)return value;
   for(physx::PxU32 i=0;i<hit.getNbTouches();++i){const auto n=hit.getTouch(i).normal;if(n.y<=1e-4f||n.y+1e-5f>=slopeCosine)continue;const glm::vec3 uphill=glm::normalize(glm::vec3(-n.x,0,-n.z));const float component=glm::dot(value,uphill);if(component>0)value-=uphill*component;}
   return value;
  };
  landingGrace_=std::max(0.f,landingGrace_-dt);jumpBalanceTime_=std::max(0.f,jumpBalanceTime_-dt);
  if(jumpBalanceTime_>0){
   if(!grounded_)jumpAirborne_=true;
   if(jumpAirborne_&&grounded_&&velocity().y<=0){jumpBalanceTime_=0;jumpAirborne_=false;landingGrace_=.2f;balanceLatched_=true;if(!uprightRequested_)brakingTime_=.8f;}
  }
  if(jumpRequested_&&grounded_){const float g=std::max(0.f,gravity()),speed=std::sqrt(2*g*settings_.jumpHeight);dynamic_->addForce({0,std::max(0.f,speed-dynamic_->getLinearVelocity().y),0},physx::PxForceMode::eVELOCITY_CHANGE);if(speed>.01f){jumpBalanceTime_=2*speed/std::max(.1f,g)+.75f;jumpAirborne_=false;balanceLatched_=true;landingGrace_=0;}}
  jumpRequested_=false;bool jumpRecovery=jumpBalanceTime_>0||landingGrace_>0;
  const auto up=orientation()*glm::vec3(0,1,0);const auto w=angularVelocity();
  if(!uprightRequested_){
   if(jumpRecovery&&(up.y<std::cos(glm::radians(55.f))||glm::length(w)>8.f)){jumpBalanceTime_=landingGrace_=brakingTime_=0;jumpAirborne_=false;balanceLatched_=false;jumpRecovery=false;}
   if(!grounded_)brakingTime_=0;
   if(!jumpRecovery&&brakingTime_<=0&&(up.y<std::cos(glm::radians(35.f))||glm::length(w)>3.f))balanceLatched_=false;
   if(!balanceLatched_||(!grounded_&&!jumpRecovery))return;
   if(brakingTime_>0&&grounded_&&jumpBalanceTime_<=0){const auto v=velocity();const float gain=landingGrace_>0?8.f:10.f,maximum=landingGrace_>0?14.f:20.f;auto brake=-glm::vec3(v.x,0,v.z)*(gain/(1.f+gain*dt));const float magnitude=glm::length(brake);if(magnitude>maximum)brake*=maximum/magnitude;dynamic_->addForce({brake.x,0,brake.z},physx::PxForceMode::eACCELERATION);brakingTime_=std::max(0.f,brakingTime_-dt);}
  }
  auto axis=glm::cross(up,glm::vec3(0,1,0));const float length=glm::length(axis),dot=std::clamp(up.y,-1.f,1.f);axis=length>1e-5f?axis/length:(dot<0?glm::vec3(1,0,0):glm::vec3(0));const float stiffness=landingGrace_>0?80.f:uprightRequested_||jumpBalanceTime_>0?80.f:100.f,damping=landingGrace_>0?20.f:uprightRequested_||jumpBalanceTime_>0?16.f:20.f;auto torque=axis*(std::atan2(length,dot)*stiffness)-w*damping;const float t=glm::length(torque),limit=150.f;if(t>limit)torque*=limit/t;dynamic_->addTorque({torque.x,torque.y,torque.z},physx::PxForceMode::eACCELERATION);
  if(glm::length(drive_)>0){const auto target=restrictUphill(driveDirection*settings_.speed*(sprint_?1.5f:1.f));auto acceleration=restrictUphill((target-glm::vec3(velocity().x,0,velocity().z))*12.f);const float magnitude=glm::length(acceleration);if(magnitude>60)acceleration*=60/magnitude;dynamic_->addForce({acceleration.x,0,acceleration.z},physx::PxForceMode::eACCELERATION);}
 }
 std::shared_ptr<const ModelData> surface()const{
  auto data=std::make_shared<ModelData>(ModelBuilder::Create(ModelType::Capsule));for(auto& vertex:data->vertices){auto& p=vertex.position;p.x*=2*settings_.radius;p.z*=2*settings_.radius;const float sign=p.y>=0?1.f:-1.f;p.y=(p.y-sign*.5f)*2*settings_.radius+sign*(settings_.height*.5f-settings_.radius);}return data;
 }
 glm::vec3 visualPosition()const{return dynamic_&&renderReady_?renderPosition_:position();}
 glm::quat visualOrientation()const{return dynamic_&&renderReady_?renderRotation_:orientation();}
 void updateRenderPose(float alpha){
  if(!dynamic_)return;if(!havePreviousPose_){previousPosition_=position();previousRotation_=orientation();}
  alpha=std::clamp(alpha,0.f,1.f);renderPosition_=glm::mix(previousPosition_,position(),alpha);renderRotation_=glm::normalize(glm::slerp(previousRotation_,orientation(),alpha));renderReady_=true;
 }
 glm::vec3 renderViewPosition()const{return visualPosition()+visualOrientation()*glm::vec3(0,-height_*.5f+std::min(settings_.eyeHeight*scale_.y,height_-.03f),-settings_.radius*std::max(scale_.x,scale_.z)-.02f);}
 glm::vec3 thirdPersonPosition(glm::vec3 forward,glm::vec3 up)const{
  const auto pivot=visualPosition()+visualOrientation()*glm::vec3(0,-height_*.5f+std::min(settings_.eyeHeight*scale_.y,height_-.03f),0);
  const auto offset=(-forward*3.5f+up*.35f)*std::max(1.f,height_/1.8f);const float distance=glm::length(offset);const auto direction=offset/distance;
  struct CameraFilter final:physx::PxQueryFilterCallback{
   const physx::PxRigidActor* self;explicit CameraFilter(const physx::PxRigidActor* a):self(a){}
   physx::PxQueryHitType::Enum preFilter(const physx::PxFilterData&,const physx::PxShape* s,const physx::PxRigidActor* a,physx::PxHitFlags&)override{return a==self||!s->getFlags().isSet(physx::PxShapeFlag::eSIMULATION_SHAPE)?physx::PxQueryHitType::eNONE:physx::PxQueryHitType::eBLOCK;}
   physx::PxQueryHitType::Enum postFilter(const physx::PxFilterData&,const physx::PxQueryHit&,const physx::PxShape*,const physx::PxRigidActor*)override{return physx::PxQueryHitType::eBLOCK;}
  } filter(actor());
  physx::PxSweepBuffer hit;const physx::PxQueryFilterData query(physx::PxQueryFlag::eSTATIC|physx::PxQueryFlag::eDYNAMIC|physx::PxQueryFlag::ePREFILTER);
  state_->scene->sweep(physx::PxSphereGeometry(.15f),physx::PxTransform(physx::PxVec3(pivot.x,pivot.y,pivot.z)),{direction.x,direction.y,direction.z},distance,hit,physx::PxHitFlag::eDEFAULT,query,&filter);
  return pivot+direction*(hit.hasBlock?std::max(0.f,hit.block.distance-.03f):distance);
 }
 glm::vec3 viewPosition()const{
  const float localEye=-height_*.5f+std::min(settings_.eyeHeight*scale_.y,height_-.03f);
  return position()+orientation()*glm::vec3(0,localEye,-settings_.radius*std::max(scale_.x,scale_.z)-.02f);
 }
private:
 glm::vec3 movementDirection()const{
  const float angle=glm::radians(yaw);auto f=orientation()*glm::vec3(std::cos(angle),0,std::sin(angle));f.y=0;const float length=glm::length(f);f=length>1e-4f?f/length:glm::vec3(std::cos(angle),0,std::sin(angle));return f*drive_.y+glm::vec3(-f.z,0,f.x)*drive_.x;
 }
 bool assistStep(glm::vec3 movement,float dt,const physx::PxShape& shape,physx::PxQueryFilterCallback& filter,float slopeCosine){
  stepTime_=std::max(0.f,stepTime_-dt);const float length=glm::length(movement),limit=settings_.stepOffset*scale_.y;const auto up=orientation()*glm::vec3(0,1,0);
  if(length<1e-4f||limit<=0||jumpRequested_||up.y<.75f||velocity().y>2.5f){stepTime_=0;return false;}
  const auto direction=movement/length;if(stepTime_>0&&glm::dot(direction,stepDirection_)<.5f)stepTime_=0;
  const float radius=settings_.radius*std::max(scale_.x,scale_.z);const float foot=position().y-radius-(height_*.5f-radius)*std::abs(up.y);
  const physx::PxQueryFilterData blockQuery(physx::PxQueryFlag::eSTATIC|physx::PxQueryFlag::eDYNAMIC|physx::PxQueryFlag::ePREFILTER);
  const physx::PxVec3 forward(direction.x,0,direction.z);physx::PxRaycastBuffer front;
  const float reach=radius+std::max(.1f,settings_.speed*(sprint_?1.5f:1.f)*dt);
  if((grounded_||stepTime_>0)&&state_->scene->raycast({position().x,foot+.025f,position().z},forward,reach,front,physx::PxHitFlag::eDEFAULT,blockQuery,&filter)&&front.hasBlock&&std::abs(front.block.normal.y)<.2f){
   const auto landing=front.block.position+forward*.1f;physx::PxRaycastBuffer top;
   if(state_->scene->raycast({landing.x,foot+limit+.05f,landing.z},{0,-1,0},limit+.1f,top,physx::PxHitFlag::eDEFAULT,blockQuery,&filter)&&top.hasBlock){
    const float rise=top.block.position.y-foot;
    if(rise>.01f&&rise<=limit+.001f&&top.block.normal.y>.35f&&(!settings_.slopeLimitEnabled||top.block.normal.y+1e-5f>=slopeCosine)){stepGoal_=top.block.position.y;stepDirection_=direction;stepTime_=.35f;}
   }
  }
  if(stepTime_<=0)return false;
  const float remaining=stepGoal_+.015f-foot;if(remaining<=.007f||remaining>limit+.025f){stepTime_=0;return false;}
  auto destination=dynamic_->getGlobalPose()*shape.getLocalPose();destination.p.y+=remaining;destination.p+=forward*std::max(.1f,radius*.4f);
  physx::PxOverlapHit overlapHit;physx::PxOverlapBuffer overlap(&overlapHit,1);const physx::PxQueryFilterData touchQuery(physx::PxQueryFlag::eSTATIC|physx::PxQueryFlag::eDYNAMIC|physx::PxQueryFlag::ePREFILTER|physx::PxQueryFlag::eNO_BLOCK);
  state_->scene->overlap(shape.getGeometry(),destination,overlap,touchQuery,&filter);
  bool blocked=overlap.getNbAnyHits()>0;
  // The same input also restores upright posture: reserve that full height, not only the current leaning shape.
  auto upright=destination;upright.p.y=stepGoal_+.015f+height_*.5f;upright.q=physx::PxQuat(physx::PxHalfPi,physx::PxVec3(0,0,1));physx::PxOverlapBuffer standing(&overlapHit,1);state_->scene->overlap(shape.getGeometry(),upright,standing,touchQuery,&filter);blocked|=standing.getNbAnyHits()>0;
  physx::PxSweepHit ceilingHits[16];physx::PxSweepBuffer ceiling(ceilingHits,16);state_->scene->sweep(shape.getGeometry(),dynamic_->getGlobalPose()*shape.getLocalPose(),{0,1,0},remaining,ceiling,physx::PxHitFlag::eDEFAULT|physx::PxHitFlag::eMTD,touchQuery,&filter);
  for(physx::PxU32 i=0;i<ceiling.getNbTouches();++i)blocked|=ceiling.getTouch(i).normal.y<-.1f;
  if(blocked){stepTime_=0;return false;}
  const float targetSpeed=std::min(1.8f,remaining*10.f);const float acceleration=std::clamp((targetSpeed-velocity().y)*30.f+gravity(),-40.f,60.f);dynamic_->addForce({0,acceleration,0},physx::PxForceMode::eACCELERATION);return true;
 }
 // Collect unique dynamic targets across native up/side/down passes, then spend one impulse budget.
 struct PushContacts final:physx::PxUserControllerHitReport,physx::PxDeletionListener{
  PushContacts()=default;PushContacts(const PushContacts&)=delete;PushContacts& operator=(const PushContacts&)=delete;
  struct Contact{physx::PxRigidDynamic* body=nullptr;physx::PxVec3 point{},direction{};float impulse=0;};
  std::array<Contact,8> targets{};unsigned count=0;physx::PxVec3 velocity{};float window=0,remaining=0;physx::PxPhysics* physics=nullptr;
  ~PushContacts(){if(physics)physics->unregisterDeletionListener(*this);}
  void attach(physx::PxPhysics& value){physics=&value;physics->registerDeletionListener(*this,physx::PxDeletionEventFlag::eUSER_RELEASE,false);}
  void clear(){count=0;remaining=0;velocity=physx::PxVec3(0);}
  void onRelease(const physx::PxBase* object,void*,physx::PxDeletionEventFlag::Enum)override{for(unsigned i=0;i<count;)if(static_cast<const physx::PxBase*>(targets[i].body)==object)targets[i]=targets[--count];else ++i;}
  void onShapeHit(const physx::PxControllerShapeHit& hit)override{
   if(!hit.shape||!hit.shape->getFlags().isSet(physx::PxShapeFlag::eSIMULATION_SHAPE)||std::abs(hit.dir.y)>.01f||hit.worldNormal.y>.5f)return;
   auto* body=hit.actor?hit.actor->is<physx::PxRigidDynamic>():nullptr;
   if(!body||body->getRigidBodyFlags().isSet(physx::PxRigidBodyFlag::eKINEMATIC)||!body->getScene())return;
   physx::PxVec3 direction(-hit.worldNormal.x,0,-hit.worldNormal.z);const float length=direction.magnitude();if(length<1e-5f)return;direction/=length;
   const physx::PxVec3 point(float(hit.worldPos.x),float(hit.worldPos.y),float(hit.worldPos.z));
   const float closing=(velocity-physx::PxRigidBodyExt::getVelocityAtPos(*body,point)).dot(direction);if(closing<=0)return;
   remaining=std::max(remaining,window);const float impulse=body->getMass()*closing;unsigned i=0;for(;i<count;++i)if(targets[i].body==body)break;
   if(i==count){if(count==targets.size())return;++count;targets[i]={body,body->getGlobalPose().transformInv(point),direction,impulse};}
   else if(impulse>targets[i].impulse)targets[i]={body,body->getGlobalPose().transformInv(point),direction,impulse};
  }
  void onControllerHit(const physx::PxControllersHit&)override{}
  void onObstacleHit(const physx::PxControllerObstacleHit&)override{}
  void apply(float budget,float dt){
   if(!count){remaining=0;return;}if(remaining<=0)return;float total=0;
   for(unsigned i=0;i<count;++i){auto& hit=targets[i];const float closing=(velocity-physx::PxRigidBodyExt::getVelocityAtPos(*hit.body,hit.body->getGlobalPose().transform(hit.point))).dot(hit.direction);hit.impulse=!hit.body->getScene()||hit.body->getRigidBodyFlags().isSet(physx::PxRigidBodyFlag::eKINEMATIC)?0.f:hit.body->getMass()*std::max(0.f,closing);total+=hit.impulse;}
   const float scale=total>budget?budget/total:1.f;
   for(unsigned i=0;i<count;++i){const auto& hit=targets[i];if(hit.impulse>0)physx::PxRigidBodyExt::addForceAtPos(*hit.body,hit.direction*(hit.impulse*scale),hit.body->getGlobalPose().transform(hit.point),physx::PxForceMode::eIMPULSE,true);}
   remaining-=dt;if(remaining<=1e-6f)count=0;
  }
 };
 bool balanceLatched_=false,jumpAirborne_=false;float brakingTime_=0,jumpBalanceTime_=0,landingGrace_=0;
 bool thirdPerson_=false;
 glm::vec3 horizontalVelocity_{};
 float stepTime_=0,stepGoal_=0;glm::vec3 stepDirection_{};
 bool havePreviousPose_=false,renderReady_=false;glm::vec3 previousPosition_{},renderPosition_{};glm::quat previousRotation_{1,0,0,0},renderRotation_{1,0,0,0};
 std::shared_ptr<physics_detail::WorldState> state_;
 PushContacts pushContacts_;
 physics_detail::Owner<physx::PxMaterial> material_;
 physics_detail::Owner<physx::PxRigidDynamic> dynamic_;
 glm::vec2 drive_{};bool jumpRequested_=false,uprightRequested_=false,sprint_=false;
 physics_detail::Owner<physx::PxCapsuleController> controller_;PlayerControllerSettings settings_;glm::vec3 scale_{1};float height_=1.8f,verticalSpeed_=0;bool grounded_=false;
};
} // namespace engine
