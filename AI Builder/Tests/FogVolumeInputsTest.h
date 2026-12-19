#include "Rendering/Effects/FogVolumeInputs.h"
#include "Rendering/Graphics/RenderSettingsLayers.h"
#include <iostream>
#include <stdexcept>
using namespace engine;
int main(){
 int checks=0;const auto require=[&](bool x){++checks;if(!x)throw std::runtime_error("Fog input cache invalidation mismatch");};
 VolumetricFogSettings settings;std::vector<PunctualLightData> lights(2);std::array<glm::vec4,16> info{};std::array<glm::mat4,16> matrices{};
 DirectionalCascades cascades;const auto base=FogVolumeInputs::capture(1440,900,glm::mat4(1),glm::mat4(1),glm::vec3(0),glm::vec3(0,1,0),glm::vec3(3),glm::mat4(1),1,settings,lights,info,matrices,2,&cascades,17);
 RenderSettings scene;
 const auto defaults=scene.volumetricFog;
 using Codec=RenderSettingsCodec;
 require(defaults.sunScatter==16.f&&defaults.skyInfluence==.15f&&defaults.density==.003f);
 RenderSettingsLayers layers;
 layers.activate(Codec::Json{{"volumetricFog",{{"sunScatter",2.f}}}});
 require(layers.effective.volumetricFog.sunScatter==2.f);
 layers.activate(Codec::Json::object());
 require(layers.effective.volumetricFog==defaults);
 Codec::apply(scene,Codec::Json{{"volumetricFog",{{"sunScatter",24.f}}}});
 require(scene.volumetricFog.density==defaults.density&&scene.volumetricFog.sunScatter==24.f);
 scene.volumetricFog.localScatter=4.f;scene.volumetricFog.skyInfluence=.25f;scene.volumetricFog.ambientScatter=.5f;
 RenderSettings restored;
 Codec::apply(restored.volumetricFog,Codec::encode(scene.volumetricFog));
 require(restored.volumetricFog==scene.volumetricFog);
 Codec::apply(restored.volumetricFog,Codec::Json{{"density",.01f}});
 require(restored.volumetricFog.sunScatter==24.f&&restored.volumetricFog.localScatter==4.f);
 require(base==base);require(base==FogVolumeInputs::capture(1440,900,glm::mat4(1),glm::mat4(1),glm::vec3(0),glm::vec3(0,1,0),glm::vec3(3),glm::mat4(1),1,settings,lights,info,matrices,2,&cascades,17));
 const auto different=[&](auto change){auto next=base;change(next);require(next!=base);};
 different([](auto& x){++x.fogRadianceMap;});
 different([](auto& x){x.settings.referenceFogSampling=true;});
 different([](auto& x){x.settings.adaptiveSunScatter=false;});
 different([](auto& x){x.settings.sunScatter-=.5f;});
 different([](auto& x){x.settings.localScatter-=.5f;});
 different([](auto& x){x.settings.ambientScatter-=.5f;});
 different([](auto& x){x.settings.skyInfluence-=.5f;});

 different([](auto& x){++x.environmentRevision;});
 different([](auto& x){x.environmentStrength+=.1f;});
 different([](auto& x){++x.width;});different([](auto& x){++x.height;});different([](auto& x){++x.shadow;});different([](auto& x){++x.localShadow;});different([](auto& x){++x.shadowRevision;});different([](auto& x){++x.cascadeCount;});
 for(int c=0;c<4;++c){different([&](auto& x){x.splits[c]+=.001f;});different([&](auto& x){x.biasScales[c]+=.001f;});
  for(int r=0;r<4;++r){different([&](auto& x){x.projection[c][r]+=.001f;});different([&](auto& x){x.view[c][r]+=.001f;});different([&](auto& x){x.lightSpace[c][r]+=.001f;});
   for(int i=0;i<4;++i)different([&](auto& x){x.matrices[i][c][r]+=.001f;});
   for(int i=0;i<2;++i)different([&](auto& x){x.shadowMatrices[i][c][r]+=.001f;});
  }
 }
 for(int c=0;c<3;++c){different([&](auto& x){x.camera[c]+=.000001f;});different([&](auto& x){x.sun[c]+=.000001f;});different([&](auto& x){x.radiance[c]+=.000001f;});different([&](auto& x){x.settings.albedo[c]+=.001f;});}
 different([](auto& x){x.settings.enabled=false;});different([](auto& x){x.settings.density+=.001f;});different([](auto& x){x.settings.anisotropy+=.001f;});different([](auto& x){x.settings.distance+=.001f;});different([](auto& x){x.settings.heightFalloff+=.001f;});different([](auto& x){x.settings.baseHeight+=.001f;});
 for(int i=0;i<2;++i)for(int c=0;c<4;++c){different([&](auto& x){x.shadowInfo[i][c]+=.001f;});for(int r=0;r<4;++r)different([&](auto& x){x.lights[i][c][r]+=.001f;});}
 different([](auto& x){x.lights.pop_back();});
 for(int field=0;field<12;++field){auto changed=lights;auto& l=changed[0];switch(field){case 0:l.position.x+=1;break;case 1:l.direction.y+=1;break;case 2:l.color.z+=1;break;case 3:l.intensity+=1;break;case 4:l.range+=1;break;case 5:l.radius+=1;break;case 6:l.innerCos+=1;break;case 7:l.outerCos+=1;break;case 8:l.type=2;break;case 9:changed.resize(1);break;case 10:changed.clear();break;case 11:std::swap(changed[0],changed[1]);changed[0].position.x+=1;break;}
  require(base!=FogVolumeInputs::capture(1440,900,glm::mat4(1),glm::mat4(1),glm::vec3(0),glm::vec3(0,1,0),glm::vec3(3),glm::mat4(1),1,settings,changed,info,matrices,2,&cascades,17));
 }
 std::cout<<"PASS: "<<checks<<" exact fog cache input/lighting/shadow-content invalidation checks, no window\n";
}
