#pragma once
#include "Physics/PhysicsWorld/PhysicsWorld.h"
#include <characterkinematic/PxControllerManager.h>
#include <characterkinematic/PxCapsuleController.h>
namespace engine {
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
 PlayerController(PhysicsWorld& world,const PlayerControllerSettings& settings,glm::vec3 center,glm::vec3 scale={1,1,1}):state_(world.state_){configure(settings,center,scale);}
 const PlayerControllerSettings& settings()const{return settings_;}
 bool freeRigid()const{return settings_.physicsMode==1;}
 glm::vec3 position()const{if(dynamic_){const auto p=dynamic_->getGlobalPose().p;return {p.x,p.y,p.z};}const auto p=controller_->getPosition();return {float(p.x),float(p.y),float(p.z)};}
 glm::quat orientation()const{if(!dynamic_)return glm::quat(glm::radians(glm::vec3(0,-yaw-90.f,0)));const auto q=dynamic_->getGlobalPose().q;return {q.w,q.x,q.y,q.z};}
 glm::vec3 rotationDegrees()const{return freeRigid()?glm::degrees(glm::eulerAngles(orientation())):glm::vec3(0,-yaw-90.f,0);}
 void setRotation(glm::vec3 degrees){if(dynamic_){auto p=dynamic_->getGlobalPose();const auto q=glm::quat(glm::radians(degrees));p.q={q.x,q.y,q.z,q.w};dynamic_->setGlobalPose(p);havePreviousPose_=renderReady_=false;}}
 void turnLocalYaw(float degrees){
  if(!std::isfinite(degrees)||degrees==0)return;
  if(dynamic_){auto pose=dynamic_->getGlobalPose();pose.q=(pose.q*physx::PxQuat(-glm::radians(degrees),physx::PxVec3(0,1,0))).getNormalized();dynamic_->setGlobalPose(pose);const auto turn=glm::angleAxis(-glm::radians(degrees),glm::vec3(0,1,0));if(havePreviousPose_)previousRotation_=glm::normalize(previousRotation_*turn);if(renderReady_)renderRotation_=glm::normalize(renderRotation_*turn);}
  else yaw=std::remainder(yaw+degrees,360.f);
 }
 glm::vec3 velocity()const{if(!dynamic_)return {};const auto v=dynamic_->getLinearVelocity();return {v.x,v.y,v.z};}
 glm::vec3 angularVelocity()const{if(!dynamic_)return {};const auto v=dynamic_->getAngularVelocity();return {v.x,v.y,v.z};}
 void setVelocity(glm::vec3 v,glm::vec3 w={}){if(dynamic_){dynamic_->setLinearVelocity({v.x,v.y,v.z});dynamic_->setAngularVelocity({w.x,w.y,w.z});}}
 void setPosition(glm::vec3 p){if(dynamic_){auto pose=dynamic_->getGlobalPose();pose.p={p.x,p.y,p.z};dynamic_->setGlobalPose(pose);}else controller_->setPosition({p.x,p.y,p.z});verticalSpeed_=0;grounded_=false;havePreviousPose_=renderReady_=false;}
 bool grounded()const{return grounded_;}
 float gravity()const{return settings_.customGravityEnabled?settings_.gravity:-state_->scene->getGravity().y;}
 void stopInput(){drive_={};jumpRequested_=uprightRequested_=false;sprint_=false;}
 void resetMotion(){verticalSpeed_=0;grounded_=false;stopInput();havePreviousPose_=renderReady_=false;}
 float yaw=-90,pitch=0;
 void configure(const PlayerControllerSettings& settings,glm::vec3 center,glm::vec3 scale){
  settings.validate();if(glm::any(glm::lessThanEqual(scale,glm::vec3(.01f))))throw std::invalid_argument("玩家缩放必须大于0.01");
  const float radius=settings.radius*std::max(scale.x,scale.z),height=settings.height*scale.y;
  if(height<=2*radius+.001f)throw std::invalid_argument("玩家缩放后的总高必须大于两倍半径");
  const bool enabled=!actor()||bool(actor()->getScene());
  const bool switching=actor()&&settings.physicsMode!=settings_.physicsMode;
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
   if(retain){body->setLinearVelocity({v.x,v.y,v.z});body->setAngularVelocity({w.x,w.y,w.z});}else if(switching)body->setLinearVelocity({0,fallingSpeed,0});
   controller_.reset();dynamic_=std::move(body);material_=std::move(material);settings_=settings;scale_=scale;height_=height;resetMotion();yaw=nextYaw;pitch=nextPitch;if(enabled)state_->scene->addActor(*dynamic_);return;
  }
  auto& manager=state_->playerControllers();
  auto material=physics_detail::Owner<physx::PxMaterial>(state_->context->physics->createMaterial(.5f,.5f,0));
  physx::PxCapsuleControllerDesc desc;desc.material=material.get();desc.radius=radius;desc.height=height-2*radius;desc.position={center.x,center.y,center.z};desc.upDirection={0,1,0};desc.slopeLimit=settings.slopeLimitEnabled?std::cos(glm::radians(settings.slopeLimit)):0;desc.stepOffset=std::min(settings.stepOffset*scale.y,height);desc.contactOffset=settings.skinWidth*std::max(scale.x,scale.z);desc.climbingMode=static_cast<physx::PxCapsuleClimbingMode::Enum>(settings.climbingMode);desc.nonWalkableMode=static_cast<physx::PxControllerNonWalkableMode::Enum>(settings.nonWalkableMode);desc.maxJumpHeight=settings.queryJumpHeight;desc.invisibleWallHeight=settings.invisibleWallHeight;desc.density=settings.density;desc.scaleCoeff=settings.proxyScale;desc.volumeGrowth=settings.volumeGrowth;
  if(!desc.isValid())throw std::invalid_argument("无效的角色控制器形状");auto* controller=static_cast<physx::PxCapsuleController*>(manager.createController(desc));if(!controller)throw std::runtime_error("Cannot create capsule character controller");
  dynamic_.reset();controller_.reset(controller);material_=std::move(material);settings_=settings;scale_=scale;height_=height;resetMotion();yaw=nextYaw;pitch=nextPitch;if(switching)verticalSpeed_=fallingSpeed;if(!enabled)setEnabled(false);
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
  if(dynamic_){drive_=input;jumpRequested_|=jump;uprightRequested_=upright||jump||length>0;sprint_=sprint;return;}
  const float angle=glm::radians(yaw);const glm::vec3 forward{std::cos(angle),0,std::sin(angle)},right{-std::sin(angle),0,std::cos(angle)};
  const float acceleration=gravity();
  if(jump&&grounded_)verticalSpeed_=std::sqrt(2*std::max(0.f,acceleration)*settings_.jumpHeight);
  const int count=std::max(1,int(std::ceil(dt*60)));const float step=dt/count;
  for(int i=0;i<count;++i){verticalSpeed_-=acceleration*step;const auto delta=(forward*input.y+right*input.x)*settings_.speed*(sprint?1.5f:1.f)*step+glm::vec3(0,verticalSpeed_*step,0);const auto flags=controller_->move({delta.x,delta.y,delta.z},settings_.minMoveDistance,step,physx::PxControllerFilters());grounded_=flags.isSet(physx::PxControllerCollisionFlag::eCOLLISION_DOWN);if(grounded_&&verticalSpeed_<0)verticalSpeed_=-1;if(flags.isSet(physx::PxControllerCollisionFlag::eCOLLISION_UP)&&verticalSpeed_>0)verticalSpeed_=0;}
 }
 // Called once per actual physics tick, including when the player has no view/input.
 void simulate(float dt){
  if(!dynamic_||!dynamic_->getScene())return;
  previousPosition_=position();previousRotation_=orientation();havePreviousPose_=true;renderReady_=false;
  if(settings_.customGravityEnabled){const auto g=state_->scene->getGravity();dynamic_->addForce({-g.x,-settings_.gravity-g.y,-g.z},physx::PxForceMode::eACCELERATION);}
  struct GroundFilter final:physx::PxQueryFilterCallback{const physx::PxRigidActor* self;explicit GroundFilter(const physx::PxRigidActor* a):self(a){}physx::PxQueryHitType::Enum preFilter(const physx::PxFilterData&,const physx::PxShape*,const physx::PxRigidActor* a,physx::PxHitFlags&)override{return a==self?physx::PxQueryHitType::eNONE:physx::PxQueryHitType::eBLOCK;}physx::PxQueryHitType::Enum postFilter(const physx::PxFilterData&,const physx::PxQueryHit&,const physx::PxShape*,const physx::PxRigidActor*)override{return physx::PxQueryHitType::eBLOCK;}} filter(dynamic_.get());
  physx::PxShape* shape=nullptr;dynamic_->getShapes(&shape,1);physx::PxSweepBuffer hit;const physx::PxQueryFilterData query(physx::PxQueryFlag::eSTATIC|physx::PxQueryFlag::eDYNAMIC|physx::PxQueryFlag::ePREFILTER);
  grounded_=state_->scene->sweep(shape->getGeometry(),dynamic_->getGlobalPose()*shape->getLocalPose(),{0,-1,0},.08f,hit,physx::PxHitFlag::eDEFAULT,query,&filter)&&hit.hasBlock&&hit.block.normal.y>.35f;
  if(jumpRequested_&&grounded_){const float speed=std::sqrt(2*std::max(0.f,gravity())*settings_.jumpHeight);dynamic_->addForce({0,std::max(0.f,speed-dynamic_->getLinearVelocity().y),0},physx::PxForceMode::eVELOCITY_CHANGE);}jumpRequested_=false;
  if(!uprightRequested_)return;
  const auto up=orientation()*glm::vec3(0,1,0);auto axis=glm::cross(up,glm::vec3(0,1,0));const float length=glm::length(axis),dot=std::clamp(up.y,-1.f,1.f);axis=length>1e-5f?axis/length:(dot<0?glm::vec3(1,0,0):glm::vec3(0));const auto w=angularVelocity();auto torque=axis*(std::atan2(length,dot)*80.f)-w*16.f;const float t=glm::length(torque);if(t>150)torque*=150/t;dynamic_->addTorque({torque.x,torque.y,torque.z},physx::PxForceMode::eACCELERATION);
  if(glm::length(drive_)>0){const float angle=glm::radians(yaw);auto f=orientation()*glm::vec3(std::cos(angle),0,std::sin(angle));f.y=0;const float forwardLength=glm::length(f);f=forwardLength>1e-4f?f/forwardLength:glm::vec3(std::cos(angle),0,std::sin(angle));const glm::vec3 r{-f.z,0,f.x};const auto target=(f*drive_.y+r*drive_.x)*settings_.speed*(sprint_?1.5f:1.f);auto acceleration=(target-glm::vec3(velocity().x,0,velocity().z))*12.f;const float magnitude=glm::length(acceleration);if(magnitude>60)acceleration*=60/magnitude;dynamic_->addForce({acceleration.x,0,acceleration.z},physx::PxForceMode::eACCELERATION);}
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
 glm::vec3 viewPosition()const{
  const float localEye=-height_*.5f+std::min(settings_.eyeHeight*scale_.y,height_-.03f);
  return position()+orientation()*glm::vec3(0,localEye,-settings_.radius*std::max(scale_.x,scale_.z)-.02f);
 }
private:
 bool havePreviousPose_=false,renderReady_=false;glm::vec3 previousPosition_{},renderPosition_{};glm::quat previousRotation_{1,0,0,0},renderRotation_{1,0,0,0};
 std::shared_ptr<physics_detail::WorldState> state_;
 physics_detail::Owner<physx::PxMaterial> material_;
 physics_detail::Owner<physx::PxRigidDynamic> dynamic_;
 glm::vec2 drive_{};bool jumpRequested_=false,uprightRequested_=false,sprint_=false;
 physics_detail::Owner<physx::PxCapsuleController> controller_;PlayerControllerSettings settings_;glm::vec3 scale_{1};float height_=1.8f,verticalSpeed_=0;bool grounded_=false;
};
} // namespace engine
