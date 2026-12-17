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
static std::vector<float> reflectionImage(int w,int h){
    GLint active=0;glGetIntegerv(0x84E0,&active);gl::ActiveTexture(gl::Texture0+28);GLint texture=0,tw=0,th=0;glGetIntegerv(GL_TEXTURE_BINDING_2D,&texture);require(texture!=0,"Reflection texture missing");glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_WIDTH,&tw);glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_HEIGHT,&th);require(w==tw&&h==th,"Reflection target size mismatch");
    std::vector<float> p(std::size_t(w)*h*4);glGetTexImage(GL_TEXTURE_2D,0,GL_RGBA,GL_FLOAT,p.data());gl::ActiveTexture(active);for(float v:p)require(std::isfinite(v)&&v>=0&&v<=60000,"Reflection radiance invalid");return p;
}
static void equalColor(const std::vector<unsigned char>& a,const std::vector<unsigned char>& b,const char* message){require(a.size()==b.size(),"Image size mismatch");int error=0;for(std::size_t i=0;i<a.size();++i)error=std::max(error,std::abs(int(a[i])-int(b[i])));std::cout<<message<<" max_byte_error="<<error<<'\n';require(error<=1,message);}
static void stableReflection(const std::vector<float>& a,const std::vector<float>& b){
 double error=0;for(std::size_t i=0;i<a.size();i+=4){require(a[i+3]==b[i+3],"Static reflection intersection flickers");for(int c=0;c<3;++c)error+=std::abs(a[i+c]-b[i+c]);}
 require(error/(a.size()/4*3)<.01,"Static reflection radiance flickers");
}
int main(int argc,char** argv)try{
    require(argc>=3,"Expected Assets and output directories");const std::filesystem::path assets=argv[1],out=argv[2];std::filesystem::create_directories(out);
    WindowConfig config;config.visible=false;config.vsync=false;config.width=1440;config.height=900;Window window(config);ImGuiSystem ui(window);DrawCalls calls;
    std::cout<<"GPU "<<glGetString(GL_RENDERER)<<'\n';
    const bool terrain=argc>3&&std::string(argv[3])=="terrain";StandardScene scene(ShaderAssets::lighting(assets/"Shaders"),assets/"Scripts/Scene/Test"/(terrain?"TerrainDemo":"GITestRoom")/"data/scene.json",false);scene.onEnter();
    RenderSettings settings;settings.screenSpaceGI.enabled=false;settings.rayTracing=false;settings.volumetricFog.enabled=false;settings.bloom.enabled=false;settings.lensFlare.enabled=false;settings.ambientOcclusion.enabled=true;
    auto frame=[&](bool enabled,int w=1440,int h=900){
        glfwPollEvents();ui.beginFrame();calls.beginFrame();settings.screenSpaceReflections.enabled=enabled;scene.setRenderSettings(settings);
        const auto start=std::chrono::steady_clock::now();scene.update(0);if(terrain)for(const auto& object:scene.objects())if(object->meshRenderer){auto rough=[](MaterialSettings& m){m.roughness=1;m.roughnessTexture.clear();m.images[3].reset();};rough(object->meshRenderer->material);for(auto& slot:object->meshRenderer->materialSlots)rough(slot.material);}scene.render(0,w,h);glFinish();const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
        require(glGetError()==GL_NO_ERROR,"OpenGL error rendering reflections");calls.endFrame();ImGui::EndFrame();return ms;
    };
    auto hasReflections=[&]{return std::any_of(calls.frame().events.begin(),calls.frame().events.end(),[](const auto& e){return e.pass=="ReflectionInputs"||e.pass=="SSR trace";});};
    if(!terrain)for(const auto& object:scene.objects())if(object->meshRenderer&&object->name.find("地板")!=std::string::npos){object->meshRenderer->material.roughness=.12f;object->meshRenderer->material.metallic=.75f;}
    if(terrain)for(const auto& object:scene.objects())if(object->meshRenderer){auto& m=object->meshRenderer->material;m.roughness=1;m.roughnessTexture.clear();m.images[3].reset();}
    for(int i=0;i<(terrain?500:24);++i)frame(false);
    auto off=colorImage(1440,900);ppm(out/"reflection-off.ppm",off,1440,900);
    frame(true);if(terrain)require(!hasReflections(),"Explicit rough terrain incurs a full reflection pass");auto on=colorImage(1440,900);ppm(out/"reflection-on.ppm",on,1440,900);
    if(!terrain){
        require(hasReflections(),"Reflection input/trace passes missing");const auto signal=reflectionImage(1440,900);std::size_t hits=0,changed=0;for(std::size_t i=0;i<signal.size();i+=4)if(signal[i+3]>.25f)++hits;
        for(std::size_t i=0;i<on.size();i+=3)if(std::max({std::abs(int(on[i])-int(off[i])),std::abs(int(on[i+1])-int(off[i+1])),std::abs(int(on[i+2])-int(off[i+2]))})>5)++changed;
        std::cout<<"Reflection confident_pixels="<<hits<<" visible_changed_pixels="<<changed<<'\n';require(hits>1000&&changed>1000,"Local reflections are not visible in the final image");
        frame(true);stableReflection(signal,reflectionImage(1440,900));
        settings.screenSpaceReflections.strength=0;frame(true);equalColor(off,colorImage(1440,900),"Zero reflection strength preserves baseline");require(!hasReflections(),"Zero strength still traces reflections");settings.screenSpaceReflections.strength=1;
        std::vector<MaterialSettings> materials;for(const auto& object:scene.objects())if(object->meshRenderer)materials.push_back(object->meshRenderer->material);
        auto restore=[&]{std::size_t i=0;for(const auto& object:scene.objects())if(object->meshRenderer)object->meshRenderer->material=materials[i++];};
        for(const auto& object:scene.objects())if(object->meshRenderer)object->meshRenderer->material.unlit=true;
        frame(false);const auto unlit=colorImage(1440,900);frame(true);equalColor(unlit,colorImage(1440,900),"Reflections preserve unlit materials");require(!hasReflections(),"No eligible receiver still renders reflections");restore();
        for(const auto& object:scene.objects())if(object->meshRenderer){object->meshRenderer->material.roughness=1;object->meshRenderer->material.roughnessTexture.clear();object->meshRenderer->material.images[3].reset();}
        frame(false);const auto rough=colorImage(1440,900);frame(true);equalColor(rough,colorImage(1440,900),"Rough-only scene preserves IBL");require(!hasReflections(),"Rough-only scene still traces reflections");restore();
        for(const auto& object:scene.objects())if(object->meshRenderer){object->meshRenderer->material.alphaMode=1;object->meshRenderer->material.opacity=0;}
        frame(false);const auto discarded=colorImage(1440,900);frame(true);equalColor(discarded,colorImage(1440,900),"Discarded alpha cutouts do not reflect");restore();
        for(const auto& object:scene.objects())if(object->meshRenderer){object->meshRenderer->material.alphaMode=2;object->meshRenderer->material.opacity=.4f;}
        frame(false);const auto transparent=colorImage(1440,900);frame(true);equalColor(transparent,colorImage(1440,900),"Reflections preserve transparency");restore();
        for(int quality=0;quality<3;++quality){settings.screenSpaceReflections.quality=quality;frame(true,801,503);reflectionImage(801,503);}settings.screenSpaceReflections.quality=1;
    }
    if(!terrain){
        // User regression: a dielectric mirror floor, 100 m and high SSR, looking
        // toward the red wall. Quantized depth used to produce repeated gaps.
        const auto oldPosition=scene.camera()->position;const float oldYaw=scene.camera()->yaw,oldPitch=scene.camera()->pitch;const auto oldSSR=settings.screenSpaceReflections;const auto oldGI=settings.screenSpaceGI;
        std::vector<MaterialSettings> originals;for(const auto& o:scene.objects())if(o->meshRenderer){originals.push_back(o->meshRenderer->material);if(o->name.find("地板")!=std::string::npos){o->meshRenderer->material.roughness=0;o->meshRenderer->material.metallic=0;}}
        scene.camera()->position={.5f,2.2f,-10};scene.camera()->lookAt({-1,2,20});settings.screenSpaceGI.enabled=true;settings.screenSpaceReflections.distance=100;settings.screenSpaceReflections.maxRoughness=.9f;settings.screenSpaceReflections.quality=2;
        for(int warm=0;warm<64;++warm)frame(true);ppm(out/"mirror-floor-regression.ppm",colorImage(1440,900),1440,900);const auto mirror=reflectionImage(1440,900);double minimumRow=1;
        for(int y=680;y<800;++y){double row=0;for(int x=600;x<800;++x)row+=mirror[(std::size_t(899-y)*1440+x)*4+3];minimumRow=std::min(minimumRow,row/200);}
        std::cout<<"Mirror floor minimum row confidence="<<minimumRow<<'\n';require(minimumRow>.98,"Periodic reflection gaps on the mirror floor");
        frame(true);stableReflection(mirror,reflectionImage(1440,900));
        settings.screenSpaceReflections.quality=1;settings.screenSpaceGI.radius=1.29f;
        for(int angle=0;angle<3;++angle){scene.camera()->pitch=-10.f-float(angle)*12.f;for(int warm=0;warm<32;++warm)frame(true);ppm(out/("mirror-down-"+std::to_string(angle)+".ppm"),colorImage(1440,900),1440,900);reflectionImage(1440,900);}
        std::size_t i=0;for(const auto& o:scene.objects())if(o->meshRenderer)o->meshRenderer->material=originals[i++];
        scene.camera()->position=oldPosition;scene.camera()->yaw=oldYaw;scene.camera()->pitch=oldPitch;settings.screenSpaceReflections=oldSSR;settings.screenSpaceGI=oldGI;
    }
    for(int i=0;i<16;++i)frame(true);
    std::ofstream timings(out/"frame-times.csv");timings<<"frame,reflection,milliseconds\n";
    for(int i=0;i<160;++i){const bool enabled=(i/8)%4==1||(i/8)%4==2;const double ms=frame(enabled);timings<<i<<','<<enabled<<','<<ms<<'\n';}
    std::ofstream rotating(out/"rotating-frame-times.csv");rotating<<"frame,reflection,milliseconds\n";
    const float yaw=scene.camera()->yaw;
    for(int i=0;i<48;++i){const bool enabled=i>=24;scene.camera()->yaw=yaw+float(i%24);const double ms=frame(enabled);rotating<<i<<','<<enabled<<','<<ms<<'\n';if(enabled&&!terrain)reflectionImage(1440,900);}
    settings.lightingModel=LightingModel::BlinnPhong;frame(true);require(!hasReflections(),"PBR reflections run in classic mode");settings.lightingModel=LightingModel::CookTorranceGGX;
    settings.depthWrite=false;frame(true);require(!hasReflections(),"Reflections run without depth writes");settings.depthWrite=true;
    if(!terrain&&scene.rayTracingHardwareSupported()){
        settings.rayTracing=true;const auto started=std::chrono::steady_clock::now();
        do{frame(true,480,300);require(std::chrono::duration<double>(std::chrono::steady_clock::now()-started).count()<120,"Ray compatibility warmup timed out");}while(!scene.rayTracingHardwareActive());
        require(!hasReflections(),"SSR runs on top of active ray lighting");std::cout<<"PASS active hardware ray lighting bypasses SSR\n";
    }
    std::cout<<"PASS local visible reflections, zero strength, material exclusions, rough-scene bypass, odd resize, quality, rotation, depth and RT compatibility\n";
    scene.onExit();return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
