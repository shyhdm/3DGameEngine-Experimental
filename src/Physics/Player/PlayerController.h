#pragma once
#include "Physics/PhysicsWorld/PhysicsWorld.h"
#include <characterkinematic/PxControllerManager.h>
#include <characterkinematic/PxCapsuleController.h>
namespace engine {
struct PlayerControllerSettings {
 float radius=.35f,height=1.8f,speed=5,jumpHeight=1.2f,gravity=-PhysicsDefaults::gravity,slopeLimit=45,stepOffset=.3f,skinWidth=.04f,eyeHeight=1.6f,sensitivity=.12f;
 float density=10,proxyScale=.8f,volumeGrowth=1.5f,invisibleWallHeight=0,queryJumpHeight=0,minMoveDistance=.00001f;int climbingMode=1,nonWalkableMode=1;bool slopeLimitEnabled=true,customGravityEnabled=false;
 bool operator==(const PlayerControllerSettings&)const=default;
 void validate()const {
  const float values[]={radius,height,speed,jumpHeight,gravity,slopeLimit,stepOffset,skinWidth,eyeHeight,sensitivity,density,proxyScale,volumeGrowth,invisibleWallHeight,queryJumpHeight,minMoveDistance};for(float v:values)if(!std::isfinite(v))throw std::invalid_argument("控制器参数必须为有限数值");
  if(radius<.05f||radius>10||height<radius*2+.01f||height>30||speed<0||speed>100||jumpHeight<0||jumpHeight>20||gravity<.1f||gravity>100||slopeLimit<0||slopeLimit>89||stepOffset<0||stepOffset>height||skinWidth<.005f||skinWidth>radius*.5f||eyeHeight<.05f||eyeHeight>height||sensitivity<.01f||sensitivity>2||density<=0||density>10000||proxyScale<.1f||proxyScale>1||volumeGrowth<1||volumeGrowth>5||invisibleWallHeight<0||invisibleWallHeight>100||queryJumpHeight<0||queryJumpHeight>100||minMoveDistance<0||minMoveDistance>1||climbingMode<0||climbingMode>1||nonWalkableMode<0||nonWalkableMode>1)throw std::invalid_argument("控制器参数范围不正确：高度须大于两倍半径，台阶不超过高度，皮肤宽度不超过半径的一半");
 }
};
class PlayerController final {
public:
 PlayerController(PhysicsWorld& world,const PlayerControllerSettings& settings,glm::vec3 center,glm::vec3 scale={1,1,1}):state_(world.state_){configure(settings,center,scale);}
 const PlayerControllerSettings& settings()const{return settings_;}
 glm::vec3 position()const{const auto p=controller_->getPosition();return {float(p.x),float(p.y),float(p.z)};}
 void setPosition(glm::vec3 p){controller_->setPosition({p.x,p.y,p.z});verticalSpeed_=0;grounded_=false;}
 bool grounded()const{return grounded_;}
 float gravity()const{return settings_.customGravityEnabled?settings_.gravity:-state_->scene->getGravity().y;}
 void resetMotion(){verticalSpeed_=0;grounded_=false;}
 float yaw=-90,pitch=0;
 void configure(const PlayerControllerSettings& settings,glm::vec3 center,glm::vec3 scale){
  settings.validate();if(glm::any(glm::lessThanEqual(scale,glm::vec3(.01f))))throw std::invalid_argument("玩家缩放必须大于0.01");
  const float radius=settings.radius*std::max(scale.x,scale.z),height=settings.height*scale.y;
  if(height<=2*radius+.001f)throw std::invalid_argument("玩家缩放后的总高必须大于两倍半径");
  auto& manager=state_->playerControllers();
  auto material=physics_detail::Owner<physx::PxMaterial>(state_->context->physics->createMaterial(.5f,.5f,0));
  physx::PxCapsuleControllerDesc desc;desc.material=material.get();desc.radius=radius;desc.height=height-2*radius;desc.position={center.x,center.y,center.z};desc.upDirection={0,1,0};desc.slopeLimit=settings.slopeLimitEnabled?std::cos(glm::radians(settings.slopeLimit)):0;desc.stepOffset=std::min(settings.stepOffset*scale.y,height);desc.contactOffset=settings.skinWidth*std::max(scale.x,scale.z);desc.climbingMode=static_cast<physx::PxCapsuleClimbingMode::Enum>(settings.climbingMode);desc.nonWalkableMode=static_cast<physx::PxControllerNonWalkableMode::Enum>(settings.nonWalkableMode);desc.maxJumpHeight=settings.queryJumpHeight;desc.invisibleWallHeight=settings.invisibleWallHeight;desc.density=settings.density;desc.scaleCoeff=settings.proxyScale;desc.volumeGrowth=settings.volumeGrowth;
  if(!desc.isValid())throw std::invalid_argument("无效的角色控制器形状");auto* controller=static_cast<physx::PxCapsuleController*>(manager.createController(desc));if(!controller)throw std::runtime_error("Cannot create capsule character controller");
  controller_.reset(controller);material_=std::move(material);settings_=settings;scale_=scale;height_=height;resetMotion();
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
  auto center=position();center.y+=(settings.height-settings_.height)*scale_.y*.5f;
  configure(settings,center,scale_);
 }
 void setEnabled(bool enabled){auto* a=controller_->getActor();if(enabled&&!a->getScene())state_->scene->addActor(*a);else if(!enabled&&a->getScene())state_->scene->removeActor(*a);}
 physx::PxRigidDynamic* actor()const{return controller_->getActor();}
 glm::vec3 eye()const{return position()+glm::vec3(0,-height_*.5f+std::min(settings_.eyeHeight*scale_.y,height_-.03f),0);}
 void move(glm::vec2 input,bool jump,float dt,bool sprint=false){
  if(!std::isfinite(dt)||dt<=0)return;dt=std::min(dt,.1f);const float length=glm::length(input);if(length>1)input/=length;
  const float angle=glm::radians(yaw);const glm::vec3 forward{std::cos(angle),0,std::sin(angle)},right{-std::sin(angle),0,std::cos(angle)};
  const float acceleration=gravity();
  if(jump&&grounded_)verticalSpeed_=std::sqrt(2*std::max(0.f,acceleration)*settings_.jumpHeight);
  const int count=std::max(1,int(std::ceil(dt*60)));const float step=dt/count;
  for(int i=0;i<count;++i){verticalSpeed_-=acceleration*step;const auto delta=(forward*input.y+right*input.x)*settings_.speed*(sprint?1.5f:1.f)*step+glm::vec3(0,verticalSpeed_*step,0);const auto flags=controller_->move({delta.x,delta.y,delta.z},settings_.minMoveDistance,step,physx::PxControllerFilters());grounded_=flags.isSet(physx::PxControllerCollisionFlag::eCOLLISION_DOWN);if(grounded_&&verticalSpeed_<0)verticalSpeed_=-1;if(flags.isSet(physx::PxControllerCollisionFlag::eCOLLISION_UP)&&verticalSpeed_>0)verticalSpeed_=0;}
 }
 std::shared_ptr<const ModelData> surface()const{
  auto data=std::make_shared<ModelData>(ModelBuilder::Create(ModelType::Capsule));for(auto& vertex:data->vertices){auto& p=vertex.position;p.x*=2*settings_.radius;p.z*=2*settings_.radius;const float sign=p.y>=0?1.f:-1.f;p.y=(p.y-sign*.5f)*2*settings_.radius+sign*(settings_.height*.5f-settings_.radius);}return data;
 }
 glm::vec3 viewPosition()const{
  const float angle=glm::radians(yaw);return eye()+glm::vec3(std::cos(angle),0,std::sin(angle))*(settings_.radius*std::max(scale_.x,scale_.z)+.02f);
 }
private:
 std::shared_ptr<physics_detail::WorldState> state_;
 physics_detail::Owner<physx::PxMaterial> material_;
 physics_detail::Owner<physx::PxCapsuleController> controller_;PlayerControllerSettings settings_;glm::vec3 scale_{1};float height_=1.8f,verticalSpeed_=0;bool grounded_=false;
};
} // namespace engine
