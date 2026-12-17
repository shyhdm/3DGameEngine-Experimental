#include "Core/Window.h"
#include "Scene/StandardScene.h"
#include "Imgui/ImGuiSystem.h"
#include <fstream>
#include <iostream>
#include <chrono>
#include <cmath>
using namespace engine;
static void require(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
static std::vector<unsigned char> colorImage(int w,int h){std::vector<unsigned char> p(std::size_t(w)*h*3);glPixelStorei(GL_PACK_ALIGNMENT,1);glReadPixels(0,0,w,h,GL_RGB,GL_UNSIGNED_BYTE,p.data());return p;}
static void ppm(const std::filesystem::path& path,const std::vector<unsigned char>& data,int w,int h){std::ofstream f(path,std::ios::binary);f<<"P6\n"<<w<<' '<<h<<"\n255\n";for(int y=h-1;y>=0;--y)f.write(reinterpret_cast<const char*>(data.data()+std::size_t(y)*w*3),w*3);}
static std::vector<float> aoImage(int w,int h){
    GLint active=0;glGetIntegerv(0x84E0,&active);gl::ActiveTexture(gl::Texture0+26);GLint texture=0,tw=0,th=0;glGetIntegerv(GL_TEXTURE_BINDING_2D,&texture);require(texture!=0,"AO texture missing");glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_WIDTH,&tw);glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_HEIGHT,&th);require(w==tw&&h==th,"AO target size mismatch");
    std::vector<float> p(std::size_t(w)*h);glGetTexImage(GL_TEXTURE_2D,0,GL_RED,GL_FLOAT,p.data());gl::ActiveTexture(active);for(float v:p)require(std::isfinite(v)&&v>=0&&v<=1,"AO value outside [0,1]");return p;
}
static void equalColor(const std::vector<unsigned char>& a,const std::vector<unsigned char>& b,const char* message){require(a.size()==b.size(),"Image size mismatch");int maxError=0;for(std::size_t i=0;i<a.size();++i)maxError=std::max(maxError,std::abs(int(a[i])-int(b[i])));std::cout<<message<<" max_byte_error="<<maxError<<'\n';require(maxError<=1,message);}
int main(int argc,char** argv)try{
    require(argc>=3,"Expected Assets and output directories");const std::filesystem::path assets=argv[1],out=argv[2];std::filesystem::create_directories(out);
    WindowConfig config;config.visible=false;config.vsync=false;config.width=1440;config.height=900;Window window(config);ImGuiSystem ui(window);DrawCalls calls;
    std::cout<<"GPU "<<glGetString(GL_RENDERER)<<'\n';
    const bool terrain=argc>3&&std::string(argv[3])=="terrain";StandardScene scene(ShaderAssets::lighting(assets/"Shaders"),assets/"Scripts/Scene/Test"/(terrain?"TerrainDemo":"GITestRoom")/"data/scene.json",false);scene.onEnter();
    RenderSettings settings;settings.screenSpaceGI.enabled=false;settings.rayTracing=false;settings.volumetricFog.enabled=false;settings.bloom.enabled=false;settings.lensFlare.enabled=false;
    auto frame=[&](bool enabled,int w=1440,int h=900){
        glfwPollEvents();ui.beginFrame();calls.beginFrame();settings.ambientOcclusion.enabled=enabled;scene.setRenderSettings(settings);
        const auto start=std::chrono::steady_clock::now();scene.update(0);scene.render(0,w,h);glFinish();const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
        require(glGetError()==GL_NO_ERROR,"OpenGL error rendering AO");calls.endFrame();ImGui::EndFrame();return ms;
    };
    if(terrain){
        for(int i=0;i<500;++i)frame(false);
        frame(true);aoImage(1440,900);
        require(std::any_of(calls.frame().events.begin(),calls.frame().events.end(),[](const auto& e){return e.pass=="AODepth";}),"Terrain did not run AO depth prepass");
        std::ofstream timings(out/"terrain-frame-times.csv");timings<<"frame,ao,milliseconds\n";
        for(int i=0;i<320;++i){const bool enabled=(i/16)%4==1||(i/16)%4==2;const double ms=frame(enabled);timings<<i<<','<<enabled<<','<<ms<<'\n';}
        for(int i=0;i<20;++i){scene.camera()->yaw+=1;frame(true);aoImage(1440,900);}
        std::cout<<"PASS large terrain AO depth batching, finite output and camera rotation\n";scene.onExit();return 0;
    }
    for(int i=0;i<24;++i)frame(false);auto off=colorImage(1440,900);ppm(out/"ao-off.ppm",off,1440,900);
    frame(true);frame(true);auto on=colorImage(1440,900);ppm(out/"ao-on.ppm",on,1440,900);auto ao=aoImage(1440,900);
    const auto [lo,hi]=std::minmax_element(ao.begin(),ao.end());double sum=0;std::size_t dark=0;for(float v:ao){sum+=v;if(v<.95f)++dark;}
    std::cout<<"AO min="<<*lo<<" max="<<*hi<<" mean="<<sum/ao.size()<<" contact_pixels="<<dark<<'\n';require(*lo<.9f&&*hi>.99f&&sum/ao.size()>.7&&dark>500,"AO did not produce localized contact shading");
    std::vector<unsigned char> gray(ao.size()*3);for(std::size_t i=0;i<ao.size();++i)for(int c=0;c<3;++c)gray[i*3+c]=static_cast<unsigned char>(std::round(ao[i]*255));ppm(out/"ao-visibility.ppm",gray,1440,900);
    // Isolated ceiling patch must not acquire depth-quantization stripes.
    for(int y=20;y<100;++y)for(int x=500;x<940;++x)require(ao[std::size_t(899-y)*1440+x]>.995f,"Flat ceiling developed false AO");
    frame(true);auto repeat=aoImage(1440,900);require(ao==repeat,"Static AO flickers between frames");
    settings.ambientOcclusion.strength=0;frame(true);equalColor(off,colorImage(1440,900),"Zero strength preserves baseline");settings.ambientOcclusion.strength=1.5f;
    settings.lighting().environmentStrength=0;frame(false);auto direct=colorImage(1440,900);frame(true);equalColor(direct,colorImage(1440,900),"AO preserves direct lighting");settings.lighting().environmentStrength=.6f;
    for(const auto& object:scene.objects())if(object->meshRenderer)object->meshRenderer->material.unlit=true;
    frame(false);auto unlit=colorImage(1440,900);frame(true);equalColor(unlit,colorImage(1440,900),"AO preserves unlit materials");
    for(const auto& object:scene.objects())if(object->meshRenderer){object->meshRenderer->material.unlit=false;object->meshRenderer->material.alphaMode=1;object->meshRenderer->material.opacity=0;}
    frame(true);auto cutout=aoImage(1440,900);require(std::all_of(cutout.begin(),cutout.end(),[](float v){return v>.999f;}),"Alpha-cutout geometry incorrectly occludes AO");
    for(const auto& object:scene.objects())if(object->meshRenderer){object->meshRenderer->material.alphaMode=2;object->meshRenderer->material.opacity=.4f;}
    frame(true);auto transparent=aoImage(1440,900);require(std::all_of(transparent.begin(),transparent.end(),[](float v){return v>.999f;}),"Transparent geometry incorrectly occludes AO");
    for(const auto& object:scene.objects())if(object->meshRenderer){object->meshRenderer->material.alphaMode=0;object->meshRenderer->material.opacity=1;}
    for(int quality=0;quality<3;++quality){settings.ambientOcclusion.quality=quality;frame(true,801,503);aoImage(801,503);}settings.ambientOcclusion.quality=1;
    for(int i=0;i<16;++i)frame(true);
    std::ofstream timings(out/"frame-times.csv");timings<<"frame,ao,milliseconds\n";
    for(int i=0;i<320;++i){const bool enabled=(i/16)%4==1||(i/16)%4==2;const double ms=frame(enabled);timings<<i<<','<<enabled<<','<<ms<<'\n';}
    // Rotate at the same position: the depth prepass and AO must track the view.
    for(int i=0;i<20;++i){scene.camera()->yaw+=1;frame(true);aoImage(1440,900);}
    std::cout<<"PASS AO contact shading, stable output, zero strength, direct/unlit preservation, alpha cutouts, transparency, resize, quality modes and camera rotation\n";
    settings.rayTracing=true;
    if(scene.rayTracingHardwareSupported()){
        const auto started=std::chrono::steady_clock::now();
        do{frame(true,480,300);require(std::chrono::duration<double>(std::chrono::steady_clock::now()-started).count()<120,"Ray compatibility warmup timed out");}while(!scene.rayTracingHardwareActive());
        require(std::none_of(calls.frame().events.begin(),calls.frame().events.end(),[](const auto& e){return e.pass=="AODepth"||e.pass.starts_with("AO ");}),"Screen-space AO runs on top of active ray lighting");
        std::cout<<"PASS active hardware ray lighting bypasses screen-space AO\n";
    }
    scene.onExit();return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}


