#include "Core/Window.h"
#include "Rendering/Effects/AmbientOcclusion.h"
#include "Rendering/Effects/ScreenSpaceGI.h"
#include "Rendering/Effects/ScreenSpaceReflections.h"
#include <glm/gtc/matrix_transform.hpp>
#include <iostream>
using namespace engine;
static void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
template<class Effect,class Settings> void check(Effect& effect,Settings& settings,const char* label){
 const auto projection=glm::perspective(glm::radians(72.f),801.f/503,.03f,150.f);
 for(const auto extent:{glm::ivec2(801,503),glm::ivec2(800,500),glm::ivec2(1,1),glm::ivec2(801,503)})for(int quality:{0,1,2,1,0,2}){
  settings.quality=quality;glViewport(3,5,77,55);effect.prepare(extent.x,extent.y,projection,settings,[]{});
  GLint viewport[4];glGetIntegerv(GL_VIEWPORT,viewport);require(viewport[0]==3&&viewport[1]==5&&viewport[2]==77&&viewport[3]==55,"Sampling allocation changed the caller viewport");
  GLint active,binding;glGetIntegerv(0x84E0,&active);glGetIntegerv(GL_TEXTURE_BINDING_2D,&binding);glBindTexture(GL_TEXTURE_2D,effect.samplingTexture());GLint width,height;glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_WIDTH,&width);glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_HEIGHT,&height);glBindTexture(GL_TEXTURE_2D,binding);gl::ActiveTexture(active);
  require(width==(extent.x+1)/2&&height==(extent.y+1)/2,"Quality changed the fixed half-resolution GPU sampling extent");require(glGetError()==GL_NO_ERROR,"GL error switching quality or viewport");
  std::cout<<label<<" quality="<<quality<<" viewport="<<extent.x<<'x'<<extent.y<<" actual="<<width<<'x'<<height<<'\n';
 }
}
int main(int argc,char** argv)try{
 RenderSettings defaults;require(defaults.ambientOcclusion.enabled&&defaults.screenSpaceGI.enabled&&defaults.screenSpaceReflections.enabled,"Default AO, SSGI and SSR must be enabled");
 require(argc>=2,"Expected shader directory");WindowConfig config;config.visible=false;config.width=801;config.height=503;Window window(config);const std::filesystem::path shaders=argv[1];
 AmbientOcclusion ao(shaders/"AmbientOcclusion.glsl");AmbientOcclusionSettings a;check(ao,a,"AO");
 ScreenSpaceGI gi(shaders/"ScreenSpaceGI.glsl");ScreenSpaceGISettings g;check(gi,g,"GI");
 ScreenSpaceReflections ssr(shaders/"ScreenSpaceReflections.glsl");ScreenSpaceReflectionsSettings s;check(ssr,s,"SSR");
 std::cout<<"PASS fixed half resolution for all qualities, odd/even/minimum viewport sizes, raster defaults and GL state restoration\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
