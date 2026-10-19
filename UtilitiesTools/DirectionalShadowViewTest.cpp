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
 std::cout<<"PASS "<<cases<<" fixed-density views; original depth, camera following and texel stability\n";
 return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
