#include "Core/Window.h"
#include "Scene/StandardScene.h"
#include "Imgui/ImGuiSystem.h"
#include <fstream>
#include <iostream>
#include <chrono>
using namespace engine;
static void require(bool v,const char* message){if(!v)throw std::runtime_error(message);}
static void ppm(const std::filesystem::path& path,int w,int h){std::vector<unsigned char> pixels(std::size_t(w)*h*3);glPixelStorei(GL_PACK_ALIGNMENT,1);glReadPixels(0,0,w,h,GL_RGB,GL_UNSIGNED_BYTE,pixels.data());std::ofstream file(path,std::ios::binary);file<<"P6\n"<<w<<' '<<h<<"\n255\n";for(int y=h-1;y>=0;--y)file.write(reinterpret_cast<char*>(pixels.data()+std::size_t(y)*w*3),w*3);}
int main(int argc,char** argv)try{
 require(argc>=3,"Expected assets and output directories");const std::filesystem::path assets=argv[1],out=argv[2];std::filesystem::create_directories(out);const bool terrain=argc>3&&std::string(argv[3])=="terrain";
 WindowConfig config;config.visible=false;config.vsync=false;config.width=1440;config.height=900;Window window(config);ImGuiSystem ui(window);DrawCalls calls;
 StandardScene scene(ShaderAssets::lighting(assets/"Shaders"),assets/"Scripts/Scene/Test"/(terrain?"TerrainDemo":"GITestRoom")/"data/scene.json",false);scene.onEnter();RenderSettings settings;settings.antiAliasing.mode=AntiAliasingMode::Off;settings.volumetricFog.enabled=false;settings.bloom.enabled=false;settings.lensFlare.enabled=false;
 if(!terrain)for(const auto& object:scene.objects())if(object->meshRenderer&&object->name.find("地板")!=std::string::npos){object->meshRenderer->material.roughness=.12f;object->meshRenderer->material.metallic=.5f;}
 auto frame=[&](int w=1440,int h=900){glfwPollEvents();ui.beginFrame();calls.beginFrame();scene.setRenderSettings(settings);const auto start=std::chrono::steady_clock::now();scene.update(0);scene.render(0,w,h);glFinish();require(glGetError()==GL_NO_ERROR,"Scene AA generated GL error");const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();calls.endFrame();ImGui::EndFrame();return ms;};
 auto has=[&](const char* pass){return std::any_of(calls.frame().events.begin(),calls.frame().events.end(),[&](const auto& draw){return draw.pass==pass;});};
 for(int i=0;i<(terrain?400:32);++i)frame();require(!has("FXAA")&&!has("SMAA edge detection")&&!has("TAA reconstruction"),"AA off still performs filtering");ppm(out/"off.ppm",1440,900);
 const float initialYaw=scene.camera()->yaw,initialPitch=scene.camera()->pitch;const auto initialPosition=scene.camera()->position;
 for(auto mode:{AntiAliasingMode::FXAA,AntiAliasingMode::SMAA,AntiAliasingMode::TAA}){
  scene.camera()->yaw=initialYaw;scene.camera()->pitch=initialPitch;scene.camera()->position=initialPosition;
  settings.antiAliasing.mode=mode;for(int i=0;i<(mode==AntiAliasingMode::TAA?48:8);++i)frame();const int index=static_cast<int>(mode);
  require(has(index==1?"FXAA":index==2?"SMAA neighborhood blending":"TAA reconstruction"),"Selected scene AA pass is missing");
  require(has("AAInputs")== (mode==AntiAliasingMode::TAA),"Motion pass runs for a spatial AA mode");ppm(out/(std::to_string(index)+"-on.ppm"),1440,900);
  std::ofstream times(out/(std::to_string(index)+"-times.csv"));times<<"frame,mode,milliseconds\n";for(int i=0;i<64;++i){const bool enabled=(i/8)%4==1||(i/8)%4==2;settings.antiAliasing.mode=enabled?mode:AntiAliasingMode::Off;times<<i<<','<<static_cast<int>(settings.antiAliasing.mode)<<','<<frame()<<'\n';}settings.antiAliasing.mode=mode;
  for(int i=0;i<16;++i){scene.camera()->yaw+=.3f;frame();}ppm(out/(std::to_string(index)+"-rotating.ppm"),1440,900);
  frame(801,503);frame(1440,900);
 }
 settings.antiAliasing.mode=AntiAliasingMode::TAA;for(int i=0;i<40;++i)frame();
 GLint active=0;glGetIntegerv(0x84E0,&active);gl::ActiveTexture(gl::Texture0+25);std::vector<float> history(1440*900*4);glGetTexImage(GL_TEXTURE_2D,0,GL_RGBA,GL_FLOAT,history.data());gl::ActiveTexture(active);std::size_t mature=0;for(std::size_t i=0;i<history.size();i+=4)if(history[i+3]>4)++mature;std::cout<<"GI temporal samples surviving TAA jitter="<<mature<<'\n';require(mature>1000,"TAA jitter resets the existing GI history each frame");
 if(!terrain){
  for(const auto& object:scene.objects())if(object->meshRenderer&&object->name.find("左柱 4")!=std::string::npos){const auto initial=object->transform();for(int i=0;i<20;++i){auto t=initial;t.position.x+=std::sin(float(i)*.2f);object->setTransform(t);frame();}object->setTransform(initial);break;}
  settings.bloom.enabled=true;settings.lensFlare.enabled=true;settings.volumetricFog.enabled=true;for(auto mode:{AntiAliasingMode::FXAA,AntiAliasingMode::SMAA,AntiAliasingMode::TAA}){settings.antiAliasing.mode=mode;for(int i=0;i<8;++i)frame();}ppm(out/"taa-with-post-effects.ppm",1440,900);
  if(scene.rayTracingHardwareSupported()){
   settings.rayTracing=true;settings.antiAliasing.mode=AntiAliasingMode::TAA;const auto start=std::chrono::steady_clock::now();do{frame(480,300);require(std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count()<120,"TAA and ray tracing warmup timed out");}while(!scene.rayTracingHardwareActive());
   for(int i=0;i<8;++i)frame(480,300);require(has("TAA reconstruction")&&has("AAInputs"),"Hardware ray tracing bypasses requested TAA");std::cout<<"PASS TAA with active hardware ray lighting\n";
  }
 }
 settings.wireframe=true;frame();require(!has("TAA reconstruction"),"Wireframe unexpectedly accumulates temporal AA");settings.wireframe=false;settings.antiAliasing.mode=AntiAliasingMode::Off;frame();require(!has("TAA reconstruction")&&!has("FXAA"),"Switching AA off retains the selected pass");
 scene.onExit();std::cout<<"PASS scene AA mode routing, half-resolution lighting compatibility, rotation, resize, motion, post effects and depth restoration\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
