#include "Rendering/RayTracing/RayTerrainRevision.h"
#include "Rendering/RayTracing/RayGeometrySlots.h"
#include "Rendering/RayTracing/RayTerrainWeightImage.h"
#include "Rendering/RayTracing/RayTextureBudget.h"
#include "Rendering/RayTracing/RayTextureImage.h"
#include <iostream>
using namespace engine;
static void require(bool v,const char* m){if(!v)throw std::runtime_error(m);}
int main()try{
 auto topology=std::make_shared<Mesh>();topology->setProceduralDraw({},{});
 Mesh mesh;auto draw=std::make_shared<TerrainDrawData>();draw->topology=topology;mesh.setTerrainDraw(draw);
 int refresh=0;mesh.setProceduralDraw({},[&]{++refresh;});
 auto revision=rayTerrainTopologyRevision(mesh),pose=rayTerrainPoseRevision(mesh),software=mesh.geometryRevision();
 RayGeometryCache<int,int> cache;cache.put(1,revision,42,4);
 for(int i=0;i<1000;++i){
  mesh.setProceduralDraw({},[&]{++refresh;});
  require(rayTerrainTopologyRevision(mesh)==revision,"Terrain parameter update invalidated GPU topology");
  require(rayTerrainPoseRevision(mesh)!=pose,"Parameter update failed to schedule GPU pose update");
  require(mesh.geometryRevision()!=software,"Software geometry must still refresh baked UV/color/shape");
  require(refresh==0,"Revision checks unexpectedly sampled CPU terrain vertices");
  pose=rayTerrainPoseRevision(mesh);software=mesh.geometryRevision();
 }
 auto restored=cache.take(1,rayTerrainTopologyRevision(mesh));require(restored&&*restored==42,"Topology cache cannot survive edge/morph updates");
 mesh.invalidateProceduralPose();require(rayTerrainTopologyRevision(mesh)==revision&&rayTerrainPoseRevision(mesh)!=pose,"Camera morph must refit, not rebuild");
 topology->setProceduralDraw({},{});require(rayTerrainTopologyRevision(mesh)!=revision,"Actual topology change must rebuild");
 const auto beforeResource=rayTerrainTopologyRevision(mesh);++draw->resource;require(rayTerrainTopologyRevision(mesh)!=beforeResource,"Replaced terrain resource reused stale geometry");
 Mesh ordinary;ordinary.setProceduralDraw({},{});require(rayTerrainTopologyRevision(ordinary)==ordinary.geometryRevision(),"Non-terrain revision changed");
 for(int size:{1,33,129})for(auto rgba:{std::array<std::uint8_t,4>{0,0,0,0},std::array<std::uint8_t,4>{0,0,0,255},std::array<std::uint8_t,4>{34,77,128,16}}){
  std::vector<std::uint8_t> pixels(std::size_t(size)*size*4);for(std::size_t i=0;i<pixels.size();++i)pixels[i]=rgba[i%4];
  auto uniform=uniformTerrainWeight(pixels);require(uniform&&*uniform==rgba,"Uniform weight lost original RGBA bytes");
  if(size>1){pixels[5]^=1;require(!uniformTerrainWeight(pixels),"Nonuniform paint was incorrectly collapsed");}
 }
 require(!uniformTerrainWeight({}),"Empty weight image accepted");
 require(!RayTextureBudget::compactTextures(100,100,100,4,true),"New texture must not clear scene geometry");
 require(!RayTextureBudget::compactTextures(1000,250,1000,24,true),"Exact descriptor capacity must fit");
 require(RayTextureBudget::compactTextures(1000,250,1000,25,true),"Descriptor overflow not reclaimed");
 require(RayTextureBudget::compactTextures(401,100,401,0,true),"Retired texture growth is unbounded");
 RayTextureImage texture;texture.source=(std::uint64_t(1)<<40)+42;require(texture.source>UINT32_MAX,"Texture identity truncated");
 std::cout<<"PASS: 1000 parameter changes preserve GPU terrain topology/cache, update pose, retain software invalidation; camera morph refit and real topology rebuild; no CPU vertex sampling; exact uniform/nonuniform weights, bounded descriptor cache, 64-bit texture identities; no engine window.\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
