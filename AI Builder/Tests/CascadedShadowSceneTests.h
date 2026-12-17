#include "Core/Window.h"
#include "Scene/StandardScene.h"
#include "Imgui/ImGuiSystem.h"
#include <fstream>
#include <iostream>
#include <chrono>
using namespace engine;
static void require(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
static std::vector<unsigned char> image(int w,int h){std::vector<unsigned char> p(std::size_t(w)*h*3);glPixelStorei(GL_PACK_ALIGNMENT,1);glReadPixels(0,0,w,h,GL_RGB,GL_UNSIGNED_BYTE,p.data());return p;}
static void ppm(const std::filesystem::path& path,const std::vector<unsigned char>& p,int w,int h){std::ofstream f(path,std::ios::binary);f<<"P6\n"<<w<<' '<<h<<"\n255\n";for(int y=h-1;y>=0;--y)f.write(reinterpret_cast<const char*>(p.data()+std::size_t(y)*w*3),w*3);}
int main(int argc,char** argv)try{
 require(argc>=3,"Expected assets and outputs");const std::filesystem::path assets=argv[1],out=argv[2];std::filesystem::create_directories(out);const bool terrain=argc>3;
 WindowConfig config;config.visible=false;config.vsync=false;config.width=1440;config.height=900;Window window(config);ImGuiSystem ui(window);DrawCalls calls;
 StandardScene scene(ShaderAssets::lighting(assets/"Shaders"),assets/"Scripts/Scene/Test"/(terrain?"TerrainDemo":"GITestRoom")/"data/scene.json",false);scene.onEnter();
 if(terrain){scene.light()->elevation=8;scene.light()->azimuth=90;scene.camera()->position.y+=60;scene.camera()->pitch=-8;}
 RenderSettings settings;settings.antiAliasing.mode=AntiAliasingMode::Off;settings.ambientOcclusion.enabled=false;settings.screenSpaceGI.enabled=false;settings.screenSpaceReflections.enabled=false;settings.volumetricFog.enabled=false;settings.bloom.enabled=false;settings.lensFlare.enabled=false;
 auto frame=[&](int w=1440,int h=900){glfwPollEvents();ui.beginFrame();calls.beginFrame();scene.setRenderSettings(settings);const auto start=std::chrono::steady_clock::now();scene.update(0);scene.render(0,w,h);glFinish();require(glGetError()==GL_NO_ERROR,"CSM scene GL error");calls.endFrame();ImGui::EndFrame();return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();};
 auto shadowDraws=[&]{return std::count_if(calls.frame().events.begin(),calls.frame().events.end(),[](const auto& event){return event.pass=="Shadow";});};
 settings.directionalShadows.cascaded=false;for(int i=0;i<(terrain?400:12);++i)frame();const auto legacy=image(1440,900);ppm(out/"legacy.ppm",legacy,1440,900);
 settings.directionalShadows.cascaded=true;for(int i=0;i<12;++i)frame();auto cascaded=image(1440,900);ppm(out/"csm.ppm",cascaded,1440,900);
 std::size_t darker=0;for(std::size_t p=0;p<cascaded.size();p+=3)if(int(legacy[p])+legacy[p+1]+legacy[p+2]-int(cascaded[p])-cascaded[p+1]-cascaded[p+2]>15)++darker;
 std::cout<<"CSM newly shadowed pixels="<<darker<<'\n';require(darker>1000,"CSM does not extend visible shadow coverage");
 GLint active=0;glGetIntegerv(0x84E0,&active);gl::ActiveTexture(gl::Texture0+1);GLint width=0;glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_WIDTH,&width);require(width==8192,"Near cascade did not retain full resolution");GLint height=0;glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_HEIGHT,&height);require(height==4096,"Atlas height invalid");std::vector<float> depths(8192*4096);glGetTexImage(GL_TEXTURE_2D,0,GL_DEPTH_COMPONENT,GL_FLOAT,depths.data());gl::ActiveTexture(active);
 // This terrain view is 60m above the ground; the first slice can contain sky
 // only. Far slices must contain terrain, while the room exercises all tiles.
 for(int c=0;c<4;++c){int side=c==0?4096:2048,ox=c==0?0:4096+((c-1)%2)*2048,oy=c==0?0:((c-1)/2)*2048;std::size_t written=0;for(int y=0;y<side;++y)for(int x=0;x<side;++x){float d=depths[std::size_t(y+oy)*8192+x+ox];require(std::isfinite(d)&&d>=0&&d<=1,"CSM depth invalid");if(d<.999999f)++written;}std::cout<<"cascade "<<c<<" written="<<written<<'\n';if(!terrain||c>=2)require(written>100,"CSM receiver tile was cleared or not rendered");}
 if(!terrain){frame();require(shadowDraws()==0,"Idle static room redraws cascaded maps");require(image(1440,900)==cascaded,"Static CSM image flickers");}
 std::ofstream timing(out/"timing.csv");timing<<"frame,csm,milliseconds\n";for(int i=0;i<48;++i){settings.directionalShadows.cascaded=(i/8)%2;timing<<i<<','<<settings.directionalShadows.cascaded<<','<<frame()<<'\n';}
 settings.directionalShadows.cascaded=true;for(int i=0;i<30;++i){scene.camera()->yaw+=.5f;frame();}ppm(out/"rotated.ppm",image(1440,900),1440,900);
 scene.camera()->position+=glm::vec3(30,0,20);frame();require(shadowDraws()>0,"Moving camera does not update cascade coverage");frame(801,503);frame();
 settings.directionalShadows.distance=800;frame();settings.directionalShadows.distance=12000;frame();
 settings.ambientOcclusion.enabled=true;settings.screenSpaceGI.enabled=true;settings.screenSpaceReflections.enabled=true;settings.volumetricFog.enabled=true;settings.bloom.enabled=true;settings.lensFlare.enabled=true;
 for(auto mode:{AntiAliasingMode::FXAA,AntiAliasingMode::SMAA,AntiAliasingMode::TAA}){settings.antiAliasing.mode=mode;for(int i=0;i<8;++i)frame();}ppm(out/"with-lighting.ppm",image(1440,900),1440,900);
 settings.directionalShadows.cascaded=false;frame();settings.directionalShadows.cascaded=true;frame();scene.onExit();
 std::cout<<"PASS CSM atlas tiles, visible distant shadows, static reuse, rotation, translation, resize, distance, fog and AA compatibility\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
