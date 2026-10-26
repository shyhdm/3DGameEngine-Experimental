#include "Rendering/RayTracing/HdrTransmissionGeometry.h"
#include "Rendering/Graphics/RenderSettingsLayers.h"
#include <fstream>
#include <iostream>
#include <sstream>
#include <random>
#include <stdexcept>
using namespace engine;
void require(bool v){if(!v)throw std::runtime_error("HDR convex geometry regression");}
int main(int argc,char** argv){
 require(argc==3);
 RenderSettings defaults;require(!defaults.rayParameters.sampleHDR);
 RenderSettingsCodec::apply(defaults,nlohmann::json{{"rayParameters",{{"samples",8}}}});require(!defaults.rayParameters.sampleHDR);
 defaults.rayParameters.sampleHDR=true;auto json=RenderSettingsCodec::encode(defaults);RenderSettings loaded;RenderSettingsCodec::apply(loaded,json);require(loaded==defaults);
 RenderSettingsLayers layers;layers.activate(nlohmann::json::object());layers.effective.rayParameters.sampleHDR=true;layers.commitEdits();require(layers.global.rayParameters.sampleHDR);
 layers.activate(nlohmann::json{{"rayParameters",{{"sampleHDR",false}}}});require(!layers.effective.rayParameters.sampleHDR&&layers.global.rayParameters.sampleHDR);
 layers.activate(nlohmann::json::object());require(layers.effective.rayParameters.sampleHDR);

 std::ifstream in(argv[1]);std::vector<glm::vec3> vertices;std::vector<glm::vec4> packed;std::string line;
 while(std::getline(in,line)){std::istringstream row(line);std::string kind;row>>kind;if(kind=="v"){glm::vec3 p;row>>p.x>>p.y>>p.z;vertices.push_back(p);}else if(kind=="f"){std::vector<int> face;std::string token;while(row>>token)face.push_back(std::stoi(token)-1);for(std::size_t j=1;j+1<face.size();++j){const auto start=packed.size();packed.resize(start+16);packed[start]=glm::vec4(vertices[face[0]],0);packed[start+1]=glm::vec4(vertices[face[j]],0);packed[start+2]=glm::vec4(vertices[face[j+1]],0);}}}
 for(std::size_t i=0;i<packed.size();i+=16){auto n=glm::normalize(glm::cross(glm::vec3(packed[i+1]-packed[i]),glm::vec3(packed[i+2]-packed[i])));for(int v=0;v<3;++v)packed[i+3+v]=glm::vec4(n,0);}
 auto smooth=packed;smooth[3]=glm::vec4(glm::normalize(glm::vec3(smooth[3])+glm::vec3(.3f,.2f,.1f)),0);require(hdrConvexPlanes(smooth).empty());
 // A generic cube with UV/normal seams is recognized without any asset label.
 std::vector<glm::vec4> cube;const glm::vec3 cv[]={{-1,-1,-1},{1,-1,-1},{1,1,-1},{-1,1,-1},{-1,-1,1},{1,-1,1},{1,1,1},{-1,1,1}};
 const int faces[][4]={{0,3,2,1},{4,5,6,7},{0,1,5,4},{3,7,6,2},{0,4,7,3},{1,2,6,5}};
 for(auto& f:faces)for(int triangle=0;triangle<2;++triangle){auto start=cube.size();cube.resize(start+16);const int ids[]={f[0],f[triangle+1],f[triangle+2]};for(int v=0;v<3;++v)cube[start+v]=glm::vec4(cv[ids[v]],0);auto n=glm::normalize(glm::cross(cv[ids[1]]-cv[ids[0]],cv[ids[2]]-cv[ids[0]]));for(int v=0;v<3;++v)cube[start+3+v]=glm::vec4(n,0);}
 require(hdrConvexPlanes(cube).size()==6);
 auto concave=cube;for(std::size_t i=0;i<concave.size();i+=16)for(int v=0;v<3;++v)if(glm::vec3(concave[i+v])==cv[0])concave[i+v]=glm::vec4(.2f,.2f,.2f,0);require(hdrConvexPlanes(concave).empty());
 HdrConvexGeometryCache cache;int calls=0;
 const auto build=[&]{++calls;return hdrConvexPlanes(packed);};
 for(int frame=0;frame<1000;++frame){const auto& value=cache.get(&packed,1,build);require(!value.empty());}
 require(calls==1);cache.get(&packed,2,build);require(calls==2);
 int rejected=0;int other=0;for(int frame=0;frame<1000;++frame)require(cache.get(&other,1,[&]{++rejected;return std::vector<glm::vec4>{};}).empty());require(rejected==1);
 auto open=packed;open.resize(open.size()-16);require(hdrConvexPlanes(open).empty());
 auto reversed=packed;std::swap(reversed[0],reversed[1]);require(hdrConvexPlanes(reversed).empty());
 auto duplicate=packed;duplicate.insert(duplicate.end(),packed.begin(),packed.begin()+16);require(hdrConvexPlanes(duplicate).empty());
 auto disconnected=packed;const auto original=disconnected.size();disconnected.insert(disconnected.end(),packed.begin(),packed.end());for(std::size_t i=original;i<disconnected.size();i+=16)for(int v=0;v<3;++v)disconnected[i+v].x+=10;require(hdrConvexPlanes(disconnected).empty());
 std::vector<glm::vec4> excessive(2049*16);require(hdrConvexPlanes(excessive).empty());
 auto planes=hdrConvexPlanes(packed);require(planes.size()>=4);
 auto facets=convexFacetTriangles(packed,planes);require(facets.size()==planes.size()+packed.size()/16);
 std::vector<bool> mapped(packed.size()/16,false);
 for(std::size_t i=0;i<planes.size();++i)for(std::size_t j=0;j<std::size_t(facets[i].y);++j){const auto triangle=std::size_t(facets[std::size_t(facets[i].x)+j].x);const auto first=triangle*16;require(first<packed.size()&&!mapped[triangle]);mapped[triangle]=true;auto n=glm::normalize(glm::cross(glm::vec3(packed[first+1]-packed[first]),glm::vec3(packed[first+2]-packed[first])));require(glm::dot(n,glm::vec3(planes[i]))>.999999f);}
 for(bool value:mapped)require(value);
 auto varied=packed;varied[2].w=1;varied[15].x=.1f;require(convexFacetTriangles(varied,planes)==facets);
 auto material=packed;material[9].w=1;require(convexFacetTriangles(material,planes).empty());
 std::ofstream out(argv[2]);out.precision(9);for(auto p:planes)out<<p.x<<' '<<p.y<<' '<<p.z<<' '<<p.w<<'\n';
 glm::vec3 center(0);for(auto p:vertices)center+=p;center/=float(vertices.size());
 std::mt19937 rng(1971);std::uniform_real_distribution<float> value(-1,1);
 for(int sample=0;sample<5000;++sample){auto ray=glm::normalize(glm::vec3(value(rng),value(rng),value(rng)));float convex=1e30f,triangles=1e30f;
  for(auto p:planes){float denom=glm::dot(glm::vec3(p),ray);if(denom>1e-8f)convex=std::min(convex,(p.w-glm::dot(glm::vec3(p),center))/denom);}
  for(std::size_t i=0;i<packed.size();i+=16){auto a=glm::vec3(packed[i]),e=glm::vec3(packed[i+1])-a,f=glm::vec3(packed[i+2])-a,q=glm::cross(ray,f);float det=glm::dot(e,q);if(std::abs(det)<1e-8f)continue;auto delta=center-a;float u=glm::dot(delta,q)/det;if(u<0||u>1)continue;auto z=glm::cross(delta,e);float v=glm::dot(ray,z)/det,t=glm::dot(f,z)/det;if(v>=0&&u+v<=1&&t>0)triangles=std::min(triangles,t);}
  require(std::abs(convex-triangles)<.0001f);
 }
 require(hdrConvexPlanes({}).empty());auto broken=packed;broken[0].x=std::numeric_limits<float>::quiet_NaN();require(hdrConvexPlanes(broken).empty());
 std::cout<<"PASS "<<argv[1]<<": "<<planes.size()<<" shared facets, 5000 independent triangle/plane checks; cached success/rejection, revision invalidation, open/reversed/disconnected/invalid rejection\n";
}
