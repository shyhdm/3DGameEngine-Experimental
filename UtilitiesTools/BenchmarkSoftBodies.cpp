#include "Core/Window.h"
#include "Scene/StandardScene.h"
#include "Imgui/ImGuiSystem.h"
#include <fstream>
#include <iostream>
#include <chrono>
#include <numeric>
using Clock=std::chrono::steady_clock;
double ms(Clock::duration d){return std::chrono::duration<double,std::milli>(d).count();}
void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
int main(int argc,char** argv)try{
 require(argc==3,"scratch and assets required");std::filesystem::path out=argv[1],assets=argv[2];std::filesystem::create_directories(out);
 engine::WindowConfig config;config.width=640;config.height=480;config.visible=false;config.vsync=false;engine::Window window(config);engine::ImGuiSystem ui(window);
 {std::ofstream(out/"bench.lua")<<"function on_start() end";}
 engine::StandardScene scene(engine::ShaderAssets::lighting(assets/"Shaders"),out/"bench.lua",true);scene.onEnter();const int count=128,columns=12,rows=11;scene.spawnPrefab("Ground",{0,0,0},24);
 for(int i=0;i<count;++i)scene.spawnSoftBody(engine::ModelType::Sphere,{(i%columns-(columns-1)*.5f)*1.4f,2.f,(i/columns-(rows-1)*.5f)*1.4f},{0,0,0},1,10);
 scene.camera()->position={14,12,20};scene.camera()->lookAt({0,1,0});
 engine::RenderSettings render;render.volumetricFog.enabled=false;render.bloom.enabled=false;render.lensFlare.enabled=false;render.rayTracing=false;scene.setRenderSettings(render);
 engine::DrawCalls calls;std::ofstream csv(out/"frames.csv");csv<<"frame,update_cpu_ms,render_cpu_ms,frame_wall_ms\n";
 std::vector<double> cpu,wall;
 for(int frame=0;frame<240;++frame){
  if(frame==60){
#ifdef OPTIMIZED_SOFT
   engine::SoftBody::resetReadbackStats();engine::SoftGpuBuffer::resetCounters();engine::SceneInstanceBatches::resetSoftBatchStats();
#endif
  }
  glfwPollEvents();ui.beginFrame();calls.beginFrame();const auto start=Clock::now();scene.update(1.f/60);const auto mid=Clock::now();glViewport(0,0,640,480);scene.render(0,640,480);const auto end=Clock::now();glFinish();const auto finish=Clock::now();
  if(frame>=60){cpu.push_back(ms(end-start));wall.push_back(ms(finish-start));csv<<frame<<','<<ms(mid-start)<<','<<ms(end-mid)<<','<<ms(finish-start)<<'\n';}
  if(frame==239){std::vector<unsigned char> pixels(640*480*4);glReadPixels(0,0,640,480,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());std::ofstream f(out/"render.rgba",std::ios::binary);f.write((const char*)pixels.data(),pixels.size());}
  calls.endFrame();ui.render();window.swapBuffers();
 }
 const auto mean=[](const auto& a){return std::accumulate(a.begin(),a.end(),0.)/a.size();};
 std::cout<<"128 spheres, 640x480, 180 measured frames; CPU avg ms="<<mean(cpu)<<"; wall avg ms="<<mean(wall)<<std::endl;
#ifdef OPTIMIZED_SOFT
 auto rb=engine::SoftBody::readbackStats();auto gpu=engine::SoftGpuBuffer::counters();auto batch=engine::SceneInstanceBatches::softBatchStats();
 std::cout<<"CPU readbacks="<<rb.calls<<" bytes="<<rb.bytes<<"; CUDA map calls="<<gpu.maps<<" copies="<<gpu.copies<<" GPU bytes="<<gpu.deviceBytes<<"; merged draws="<<batch.draws<<" source draws="<<batch.bodies<<std::endl;
 require(rb.calls==0,"Normal rendering still downloads soft geometry");require(batch.draws>0&&batch.bodies>=batch.draws*16,"Soft bodies were not merged");require(gpu.maps<=200,"GPU maps are still issued per object");
#endif
 return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<std::endl;return 1;}
