#include "Scene/TerrainDefinition.h"
#include "Editor/SceneArchiveCodec.h"
#include "Physics/RigidBody/HeightFieldCollision.h"
#include "Rendering/TerrainLod.h"
#include <iostream>
using namespace engine;
int main()try{
 int checks=0;const auto require=[&](bool x){++checks;if(!x)throw std::runtime_error("Terrain resolution limit regression");};
 require(TerrainMaximumResolution==2049&&TerrainMaximumIntervals==2048);
 for(int n:{17,1025,2049}){TerrainData t(n);require(t.heights.size()==std::size_t(n)*n&&t.colors.size()==t.heights.size()&&t.surfaces.size()==t.heights.size());}
 for(int n:{16,2050}){bool rejected=false;try{TerrainData t(n);}catch(const std::invalid_argument&){rejected=true;}require(rejected);}
 TerrainData maximum(TerrainMaximumResolution);maximum.heights[maximum.index(2048,2048)]=7.f;
 require(maximum.sample(.5f,.5f)==7.f);
 std::vector<physx::PxHeightFieldSample> samples;
 require(HeightFieldCollision::resample(maximum,1.f,0.f,samples));
 require(samples.size()==TerrainMaximumSamples&&samples.back().height==7);samples.clear();samples.shrink_to_fit();
 maximum.visibleBounds={.5f-1.f/2048,.5f-1.f/2048,.5f,.5f};
 const auto grid=maximum.baseGrid();require(grid.vertices.size()==4&&grid.indices.size()==6&&grid.vertices.back().y==7.5f);
 const auto patch=buildTerrainPatch(maximum,2047,2047,2048,2048,1,{1,1,1,1});require(patch.vertices.size()==4&&patch.indices.size()==6);
 TerrainGenerator generator(nlohmann::json{{"type","rolling_hills"},{"seed",1},{"sample_spacing",.125},{"layers",nlohmann::json::array({{{"wavelength",10},{"amplitude",0}}})}});
 require(generator.resolution(256)==2049);bool rejected=false;try{generator.resolution(512);}catch(const std::invalid_argument&){rejected=true;}require(rejected);
 TerrainDefinition definition;definition.resolution=2049;require(definition.cells()==2048);
 SceneArchiveCodec codec;const nlohmann::json packed={{"size",TerrainMaximumSamples},{"runs",nlohmann::json::array({{TerrainMaximumSamples,.25f}})}};
 const auto decoded=codec.decode<TerrainSamples<float>>(packed);require(decoded.size()==TerrainMaximumSamples&&decoded[TerrainMaximumSamples-1]==.25f);
 require(codec.encode(decoded)==packed);
 auto tooLarge=packed;tooLarge["size"]=TerrainMaximumSamples+1;rejected=false;try{codec.decode<TerrainSamples<float>>(tooLarge);}catch(const std::exception&){rejected=true;}require(rejected);
 std::cout<<"PASS: "<<checks<<" no-window terrain limit checks: 2049 data/edge topology, full collision resampling, generator/LOD size, max-size sample archive roundtrip and invalid bounds rejection.\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
