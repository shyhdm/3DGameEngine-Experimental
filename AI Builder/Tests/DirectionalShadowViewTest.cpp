#include "Rendering/DirectionalShadowView.h"
#include <iostream>
#include <stdexcept>
void require(bool v,const char* m){if(!v)throw std::runtime_error(m);}
int main()try{
 using namespace engine;
 unsigned cases=0;
 for(auto position:{glm::vec3(0,2,5),glm::vec3(5000,100,-4000)})
 for(auto forward:{glm::vec3(0,0,-1),glm::vec3(1,.4f,0),glm::vec3(0,0,1)})
 for(auto sun:{glm::vec3(0,1,0),glm::vec3(.4f,1,.3f),glm::vec3(0,-1,0)}){
  const auto view=glm::lookAtRH(position,position+forward,glm::vec3(0,1,0));
  const auto shadow=directionalShadowView(view,sun,4096);
  const auto rows=glm::transpose(shadow);
  require(std::abs(glm::length(glm::vec3(rows[0]))-1.f/18)<1e-7f,"shadow width changed");
  require(std::abs(glm::length(glm::vec3(rows[1]))-1.f/18)<1e-7f,"shadow height changed");
  require(std::abs(glm::length(glm::vec3(rows[2]))-2.f/99)<1e-7f,"shadow depth/bias scale changed");
  const auto center=glm::inverse(glm::dmat4(view))*glm::dvec4(0,0,-12,1);
  const auto projected=glm::dmat4(shadow)*center;
  require(std::abs(projected.x)<.001&&std::abs(projected.y)<.001,"shadow does not follow camera view");
  const auto camera=glm::dmat4(shadow)*glm::dvec4(position,1);
  require(std::abs(camera.x)<1&&std::abs(camera.y)<1,"near camera lost shadow coverage");
  ++cases;
 }
 const auto a=directionalShadowView(glm::lookAtRH(glm::vec3(0,2,5),glm::vec3(0,2,4),glm::vec3(0,1,0)),{0,1,0},4096);
 const auto b=directionalShadowView(glm::lookAtRH(glm::vec3(.000001f,2,5),glm::vec3(.000001f,2,4),glm::vec3(0,1,0)),{0,1,0},4096);
 require(a==b,"sub-texel camera movement changes shadow grid");

 unsigned cascadeCases=0;
 for(auto position:{glm::vec3(0,2,5),glm::vec3(5000,100,-4000)})
 for(auto forward:{glm::vec3(0,0,-1),glm::vec3(1,.4f,0),glm::vec3(0,0,1)})
 for(auto sun:{glm::vec3(0,1,0),glm::vec3(.4f,1,.3f),glm::vec3(0,-1,0)})
 for(float farPlane:{150.f,70000.f}){
  auto view=glm::lookAtRH(position,position+forward,glm::vec3(0,1,0));auto projection=glm::perspectiveRH_NO(glm::radians(72.f),1.6f,.03f,farPlane);
  auto cascades=directionalCascades(view,projection,sun,.03f,farPlane,4000,4096);
  require(cascades.count==4,"four cascades missing");require(cascades.splits.w<=farPlane&&cascades.splits.w<=4000,"distance is not bounded");
  const auto inverse=glm::inverse(glm::dmat4(projection)),inverseView=glm::inverse(glm::dmat4(view));
  auto legacyNear=directionalShadowView(view,sun,4096);
  const auto nearRows=glm::transpose(cascades.matrices[0]),oldRows=glm::transpose(legacyNear);
  require(nearRows[0]==oldRows[0]&&nearRows[1]==oldRows[1],"Legacy near footprint/texel density was not preserved");
  require(std::abs(glm::length(glm::vec3(nearRows[0]))-1.f/18)<1e-7,"Near density depends on far shadow distance");
  const auto receiver25=glm::inverse(glm::dmat4(view))*glm::dvec4(0,0,-25,1);
  const auto near25=glm::dmat4(cascades.matrices[0])*receiver25;
  require(std::abs(near25.x)<.93&&std::abs(near25.y)<.93&&std::abs(near25.z)<1,"25m center-view receiver lost full near coverage");
  const auto changed=directionalCascades(view,glm::perspectiveRH_NO(glm::radians(100.f),2.4f,.03f,farPlane),sun,.03f,farPlane,20000,4096);
  const auto changedRows=glm::transpose(changed.matrices[0]);require(changedRows[0]==nearRows[0]&&changedRows[1]==nearRows[1],"Lens or far distance alters near shadow precision");
  for(int c=1;c<4;++c){
   const float begin=c>1?cascades.splits[c-1]-(cascades.splits[c-1]-(c>1?cascades.splits[c-2]:.03f))*.1f:.03f,end=cascades.splits[c];
   require(end>begin,"cascade intervals unordered");
   for(double depth:{double(begin),double(end)})for(int y:{-1,1})for(int x:{-1,1}){
    auto ray=inverse*glm::dvec4(x,y,-1,1);ray/=ray.w;auto point=inverseView*glm::dvec4(glm::dvec3(ray)*(depth/-ray.z),1);
    auto q=glm::dmat4(cascades.matrices[c])*point;
    require(std::abs(q.x)<1&&std::abs(q.y)<1&&std::abs(q.z)<1,"cascade clips a receiver or blend overlap");
    // Off-screen casters upstream of the same receiver must also be included.
    point+=glm::dvec4(glm::normalize(glm::dvec3(sun))*500.,0);q=glm::dmat4(cascades.matrices[c])*point;
    require(std::abs(q.x)<1&&std::abs(q.y)<1&&std::abs(q.z)<1,"off-screen upstream caster clipped");
   }
  }
  auto legacy=directionalCascades(view,projection,sun,.03f,farPlane,4000,4096,false);require(legacy.count==1&&legacy.matrices[0]==directionalShadowView(view,sun,4096),"legacy map changed");
  ++cascadeCases;
 }
 std::cout<<"PASS "<<cascadeCases<<" cascaded frusta, legacy near XY identity, far receiver/blend coverage, 500m upstream casters and fallback\n";
 std::cout<<"PASS "<<cases<<" fixed-density views; original depth, camera following and texel stability\n";
 return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
