#pragma once
#include "Rendering/Models/ModelImporter.h"
#include <glm/gtc/matrix_transform.hpp>
#include <functional>
namespace engine {
// Immutable imported resources are shared; playback and joint palettes belong to one instance.
class AnimationPose final {
public:
 std::shared_ptr<const ModelData> source;
 std::vector<std::shared_ptr<ModelData>> meshes;
 std::vector<glm::mat4> transforms;
 std::vector<bool> animatedParts;
 float time=0;
 explicit AnimationPose(std::shared_ptr<const ModelData> data):source(std::move(data)) {
  std::vector<bool> animatedNodes(source->animation?source->animation->nodes.size():0,false);
  if(source->animation)for(const auto& clip:source->animation->clips)for(const auto& track:clip.tracks)animatedNodes.at(track.node)=true;
  for(const auto& part:source->parts){
   bool animated=part.skin>=0;
   if(source->animation)for(int node=static_cast<int>(part.sourceNode);node>=0;node=source->animation->nodes.at(node).parent)if(animatedNodes.at(node)){animated=true;break;}
   animatedParts.push_back(animated);
   meshes.push_back(std::make_shared<ModelData>(*part.mesh));transforms.push_back(part.transform);}
 }
 bool update(const AnimatorSettings& settings,float dt) {
  if(!source->animation||source->animation->clips.empty())return false;
  const auto& data=*source->animation;const auto index=std::clamp(settings.clip,0,int(data.clips.size())-1);const auto& clip=data.clips[index];
  bool dirty=!initialized_;
  if(index!=clip_){time=0;clip_=index;dirty=true;}
  if(seek_!=settings.seekSerial){time=std::clamp(settings.seek,0.f,clip.duration);seek_=settings.seekSerial;dirty=true;}
  if(settings.playing&&dt>0&&settings.speed>0&&clip.duration>0){const auto previous=time;time+=dt*settings.speed;if(settings.loop)time=std::fmod(time,clip.duration);else time=std::min(time,clip.duration);dirty|=time!=previous;}
  if(!dirty)return false;
  auto nodes=data.nodes;
  for(const auto& track:clip.tracks){const auto value=sample(track,time);auto& n=nodes.at(track.node);if(track.path==AnimationTrack::Path::Translation)n.translation=glm::vec3(value);else if(track.path==AnimationTrack::Path::Scale)n.scale=glm::vec3(value);else n.rotation=glm::normalize(glm::quat(value.w,value.x,value.y,value.z));}
  std::vector<glm::mat4> worlds(nodes.size());std::vector<bool> done(nodes.size());
  std::function<const glm::mat4&(std::size_t)> world=[&](std::size_t i)->const glm::mat4& {if(!done.at(i)){const auto& n=nodes[i];const auto local=n.matrix?n.rest:glm::translate(glm::mat4(1),n.translation)*glm::mat4_cast(n.rotation)*glm::scale(glm::mat4(1),n.scale);worlds[i]=(n.parent<0?glm::mat4(1):world(n.parent))*local;done[i]=true;}return worlds[i];};
  for(std::size_t i=0;i<nodes.size();++i)world(i);
  for(std::size_t i=0;i<meshes.size();++i){const auto& part=source->parts[i];if(!animatedParts[i])continue;transforms[i]=source->animationTransform*worlds.at(part.sourceNode);auto& mesh=*meshes[i];std::vector<glm::mat4> palette;
   if(part.skin>=0){const auto& skin=data.skins.at(part.skin);const auto inverse=glm::inverse(worlds.at(part.sourceNode));for(std::size_t j=0;j<skin.joints.size();++j)palette.push_back(inverse*worlds.at(skin.joints[j])*skin.inverseBind[j]);}
   if(mesh.jointPalette!=palette){mesh.jointPalette=std::move(palette);++mesh.poseRevision;}
  }
  initialized_=true;return true;
 }
 static glm::vec4 sample(const AnimationTrack& t,float time) {
  const bool cubic=t.interpolation=="CUBICSPLINE";const auto value=[&](std::size_t i){return t.values.at(cubic?3*i+1:i);};
  if(time<=t.times.front())return value(0);if(time>=t.times.back())return value(t.times.size()-1);
  const auto right=std::size_t(std::upper_bound(t.times.begin(),t.times.end(),time)-t.times.begin());const auto left=right-1;const float duration=t.times[right]-t.times[left],u=(time-t.times[left])/duration;
  if(t.interpolation=="STEP")return value(left);
  if(cubic){const float u2=u*u,u3=u2*u;auto v=(2*u3-3*u2+1)*value(left)+(u3-2*u2+u)*duration*t.values[3*left+2]+(-2*u3+3*u2)*value(right)+(u3-u2)*duration*t.values[3*right];return t.path==AnimationTrack::Path::Rotation?glm::normalize(v):v;}
  if(t.path==AnimationTrack::Path::Rotation){auto a=value(left),b=value(right);auto q=glm::slerp(glm::quat(a.w,a.x,a.y,a.z),glm::quat(b.w,b.x,b.y,b.z),u);return {q.x,q.y,q.z,q.w};}
  return glm::mix(value(left),value(right),u);
 }
private:
 bool initialized_=false;int clip_=-1;std::uint64_t seek_=std::numeric_limits<std::uint64_t>::max();
};
}
