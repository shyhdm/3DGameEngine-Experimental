#include "Rendering/Models/GlbImporter.h"
#include <iostream>
int main(int argc,char** argv)try{
 if(argc!=2)throw std::runtime_error("Expected GLB path");
 const auto road=engine::GlbImporter::Load(std::filesystem::path(argv[1]));
 if(road.parts.size()!=3||road.nodes.size()!=1)throw std::runtime_error("Unexpected road hierarchy");
 glm::vec3 low(1e9f),high(-1e9f);std::size_t triangles=0;
 for(const auto& p:road.parts){
  if(p.mesh->vertices.size()!=24||p.mesh->indices.size()!=36)throw std::runtime_error("Each road component must be a plain 12-triangle cuboid");
  if(p.material.roughness<.99f||p.material.metallic!=0.f)throw std::runtime_error("Road must be matte and nonmetallic");
  for(const auto& v:p.mesh->vertices){low=glm::min(low,v.position);high=glm::max(high,v.position);if(!std::isfinite(v.texCoord.x)||!std::isfinite(v.texCoord.y))throw std::runtime_error("Bad UV");}
  for(std::size_t i=0;i<p.mesh->indices.size();i+=3){const auto& a=p.mesh->vertices.at(p.mesh->indices[i]);const auto& b=p.mesh->vertices.at(p.mesh->indices[i+1]);const auto& c=p.mesh->vertices.at(p.mesh->indices[i+2]);
   const auto n=glm::cross(b.position-a.position,c.position-a.position);if(glm::dot(n,a.normal+b.normal+c.normal)<=1e-9f)throw std::runtime_error("Degenerate/reversed road face");++triangles;}
 }
 if(triangles!=36||std::abs((high-low).x-12)>1e-5||std::abs((high-low).y-.14f)>1e-5||std::abs((high-low).z-8.12f)>1e-5)throw std::runtime_error("Road dimensions/topology mismatch");
 for(int k=1;k<3;++k){glm::vec3 lo(1e9f),hi(-1e9f);for(const auto& v:road.parts[k].mesh->vertices){lo=glm::min(lo,v.position);hi=glm::max(hi,v.position);}
  if(std::abs((hi-lo).z-.12f)>1e-5||std::abs((hi-lo).y-.14f)>1e-5||std::abs(lo.y+.10f)>1e-5||std::abs(hi.y-.04f)>1e-5)throw std::runtime_error("Black edge must wrap above and below the road");}
 glm::vec2 uvLow(1e9f),uvHigh(-1e9f);for(const auto& v:road.parts.front().mesh->vertices){uvLow=glm::min(uvLow,v.texCoord);uvHigh=glm::max(uvHigh,v.texCoord);}
 if(glm::length(uvHigh-uvLow-glm::vec2(1.5f,1.f))>1e-5)throw std::runtime_error("Expected enlarged 8m texture repeat");
 if(!road.parts.front().material.images[0]||road.parts.front().material.images[0]->size()<1000)throw std::runtime_error("Missing embedded road texture");
 if(road.parts.front().material.mappings[0].wrapS!=10497||road.parts.front().material.mappings[0].wrapT!=10497)throw std::runtime_error("Road UV must repeat");
 for(int k=1;k<3;++k)if(road.parts[k].material.images[0]||glm::max(road.parts[k].color.x,glm::max(road.parts[k].color.y,road.parts[k].color.z))>.15f)throw std::runtime_error("Road edges must be untextured black cuboids");
 std::cout<<"PASS: engine GLB importer, one model with three 12-triangle cuboids, textured road and two black edges, 36 correctly wound triangles, 12m x 8m road, 12cm wide wraparound black edges, enlarged 8m texture repeat; no engine window.\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
