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
static std::vector<float> giImage(int w,int h){
    GLint active=0;glGetIntegerv(0x84E0,&active);gl::ActiveTexture(gl::Texture0+25);GLint texture=0,tw=0,th=0;glGetIntegerv(GL_TEXTURE_BINDING_2D,&texture);require(texture!=0,"GI texture missing");glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_WIDTH,&tw);glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_HEIGHT,&th);require(w==tw&&h==th,"GI target size mismatch");
    std::vector<float> p(std::size_t(w)*h*4);glGetTexImage(GL_TEXTURE_2D,0,GL_RGBA,GL_FLOAT,p.data());gl::ActiveTexture(active);for(float v:p)require(std::isfinite(v)&&v>=0&&v<=192,"GI radiance invalid");return p;
}
static void equalColor(const std::vector<unsigned char>& a,const std::vector<unsigned char>& b,const char* message){require(a.size()==b.size(),"Image size mismatch");int error=0;for(std::size_t i=0;i<a.size();++i)error=std::max(error,std::abs(int(a[i])-int(b[i])));std::cout<<message<<" max_byte_error="<<error<<'\n';require(error<=1,message);}
int main(int argc,char** argv)try{
    require(argc>=3,"Expected Assets and output directories");const std::filesystem::path assets=argv[1],out=argv[2];std::filesystem::create_directories(out);
    WindowConfig config;config.visible=false;config.vsync=false;config.width=1440;config.height=900;Window window(config);ImGuiSystem ui(window);DrawCalls calls;
    std::cout<<"GPU "<<glGetString(GL_RENDERER)<<'\n';
    const bool terrain=argc>3&&std::string(argv[3])=="terrain";StandardScene scene(ShaderAssets::lighting(assets/"Shaders"),assets/"Scripts/Scene/Test"/(terrain?"TerrainDemo":"GITestRoom")/"data/scene.json",false);scene.onEnter();
    RenderSettings settings;settings.rayTracing=false;settings.volumetricFog.enabled=false;settings.bloom.enabled=false;settings.lensFlare.enabled=false;settings.ambientOcclusion.enabled=true;
    auto frame=[&](bool enabled,int w=1440,int h=900){
        glfwPollEvents();ui.beginFrame();calls.beginFrame();settings.screenSpaceGI.enabled=enabled;scene.setRenderSettings(settings);
        const auto start=std::chrono::steady_clock::now();scene.update(0);scene.render(0,w,h);glFinish();const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
        require(glGetError()==GL_NO_ERROR,"OpenGL error rendering GI");calls.endFrame();ImGui::EndFrame();return ms;
    };
    auto hasGi=[&]{return std::any_of(calls.frame().events.begin(),calls.frame().events.end(),[](const auto& e){return e.pass=="GIInputs"||e.pass=="GI trace";});};
    for(int i=0;i<(terrain?500:24);++i)frame(false);
    auto off=colorImage(1440,900);ppm(out/"gi-off.ppm",off,1440,900);
    for(int i=0;i<48;++i)frame(true);auto on=colorImage(1440,900);ppm(out/"gi-on.ppm",on,1440,900);auto gi=giImage(1440,900);require(hasGi(),"GI input/trace passes missing");
    if(!terrain){
        // Fixed neutral ceiling patch next to the blue wall: verify visible color
        // transfer in the composed image, not merely nonzero intermediate data.
        double red=0,blue=0;int count=0;
        for(int y=80;y<150;++y)for(int x=300;x<400;++x){const auto pixel=(std::size_t(899-y)*1440+x)*3;red+=int(on[pixel])-int(off[pixel]);blue+=int(on[pixel+2])-int(off[pixel+2]);++count;}
        red/=count;blue/=count;std::cout<<"Neutral ceiling final image red_delta="<<red<<" blue_delta="<<blue<<'\n';
        require(blue>5&&blue-red>3,"Blue-wall bounce is not visible on a neutral receiver");
    }
    double sum=0;std::size_t colored=0;float peak=0;
    for(std::size_t i=0;i<gi.size();i+=4){sum+=gi[i]+gi[i+1]+gi[i+2];peak=std::max({peak,gi[i],gi[i+1],gi[i+2]});if(gi[i+2]>gi[i]*1.5f+.001f||gi[i+1]>gi[i]*1.5f+.001f)++colored;}
    std::cout<<"GI mean_radiance="<<sum/(1440*900*3)<<" peak="<<peak<<" colored_pixels="<<colored<<'\n';
    if(!terrain)require(peak>.001&&colored>100,"GI did not gather colored local radiance");
    frame(true);auto stable=giImage(1440,900);double drift=0;for(std::size_t i=0;i<gi.size();i+=4)for(int c=0;c<3;++c)drift+=std::abs(gi[i+c]-stable[i+c]);require(drift/(1440*900*3)<.002,"Converged static GI flickers");
    std::vector<unsigned char> signal(1440*900*3);for(std::size_t i=0;i<gi.size()/4;++i)for(int c=0;c<3;++c)signal[i*3+c]=static_cast<unsigned char>(std::round(std::pow(std::clamp(gi[i*4+c],0.f,1.f),1.f/2.2f)*255));ppm(out/"gi-radiance.ppm",signal,1440,900);
    settings.screenSpaceGI.strength=0;frame(true);equalColor(off,colorImage(1440,900),"Zero GI strength preserves baseline");require(!hasGi(),"Zero strength still runs GI");settings.screenSpaceGI.strength=1;
    if(!terrain){
        bool recolored=false;
        for(const auto& object:scene.objects())if(object->meshRenderer&&object->name.find("蓝色反弹墙")!=std::string::npos){
            auto& renderer=*object->meshRenderer;const auto original=renderer.color;renderer.color={.92f,.12f,.12f};frame(true);auto changed=giImage(1440,900);double difference=0;
            for(std::size_t i=0;i<gi.size();i+=4)for(int c=0;c<3;++c)difference+=std::abs(changed[i+c]-gi[i+c]);
            std::cout<<"Wall color change GI difference="<<difference<<'\n';require(difference>.1,"Indirect light ignores source material color");renderer.color=original;recolored=true;break;
        }
        require(recolored,"Colored bounce source missing");
        std::vector<MaterialSettings> materials;for(const auto& object:scene.objects())if(object->meshRenderer)materials.push_back(object->meshRenderer->material);
        auto restore=[&]{std::size_t i=0;for(const auto& object:scene.objects())if(object->meshRenderer)object->meshRenderer->material=materials[i++];};
        // Sky diffuse and direct diffuse are captured without GI feedback.
        for(const auto& object:scene.objects())if(object->meshRenderer)object->meshRenderer->material.emissiveStrength=0;
        const auto oldIntensity=scene.light()->intensity;const auto oldEnvironment=settings.lighting().environmentStrength;scene.light()->intensity=0;frame(true);auto skyBounce=giImage(1440,900);double skyEnergy=0;for(std::size_t i=0;i<skyBounce.size();i+=4)skyEnergy+=skyBounce[i]+skyBounce[i+1]+skyBounce[i+2];require(skyEnergy>1,"Environment-lit diffuse sources do not bounce");settings.lighting().environmentStrength=0;frame(true);auto dark=giImage(1440,900);
        for(std::size_t i=0;i<dark.size();i+=4)require(dark[i]+dark[i+1]+dark[i+2]<1e-6,"GI invents radiance without a source");scene.light()->intensity=oldIntensity;settings.lighting().environmentStrength=oldEnvironment;
        for(const auto& object:scene.objects())if(object->meshRenderer)object->meshRenderer->material.unlit=true;
        frame(false);auto unlit=colorImage(1440,900);frame(true);equalColor(unlit,colorImage(1440,900),"GI preserves unlit receivers");restore();
        for(const auto& object:scene.objects())if(object->meshRenderer){object->meshRenderer->material.metallic=1;object->meshRenderer->material.emissiveStrength=0;}
        frame(false);auto metal=colorImage(1440,900);frame(true);equalColor(metal,colorImage(1440,900),"GI preserves pure metal receivers");restore();
        for(const auto& object:scene.objects())if(object->meshRenderer){object->meshRenderer->material.alphaMode=1;object->meshRenderer->material.opacity=0;}
        frame(true);auto cutout=giImage(1440,900);require(std::all_of(cutout.begin(),cutout.end(),[](float v){return v==0;}),"Discarded cutouts contribute GI");restore();
        for(const auto& object:scene.objects())if(object->meshRenderer){object->meshRenderer->material.alphaMode=2;object->meshRenderer->material.opacity=.4f;}
        frame(false);auto transparent=colorImage(1440,900);frame(true);equalColor(transparent,colorImage(1440,900),"GI preserves transparent materials");restore();
        for(int quality=0;quality<3;++quality){settings.screenSpaceGI.quality=quality;frame(true,801,503);giImage(801,503);}settings.screenSpaceGI.quality=1;
        const auto savedPosition=scene.camera()->position;const float savedYaw=scene.camera()->yaw,savedPitch=scene.camera()->pitch;
        scene.camera()->position={-8,2,12};scene.camera()->lookAt({-11,.5f,0});
        frame(false);ppm(out/"closeup-off.ppm",colorImage(1440,900),1440,900);
        frame(true);ppm(out/"closeup-on.ppm",colorImage(1440,900),1440,900);
        scene.camera()->position={.5f,2.2f,16.5f};scene.camera()->lookAt({-3,9,2});for(int i=0;i<64;++i)frame(true);
        ppm(out/"ceiling-pattern-regression.ppm",colorImage(1440,900),1440,900);const auto ceiling=giImage(1440,900);double curvature=0,energy=0;int samples=0;
        for(int y=54;y<246;++y)for(int x=504;x<896;++x)for(int c=0;c<3;++c){auto value=[&](int xx){return ceiling[(std::size_t(899-y)*1440+xx)*4+c];};curvature+=std::abs(value(x-4)-2*value(x)+value(x+4));energy+=value(x);++samples;}
        curvature/=samples;energy/=samples;std::cout<<"Ceiling pattern curvature="<<curvature<<" mean radiance="<<energy<<'\n';
        require(energy>.02&&energy<.06,"Ceiling noise suppression changes bounce energy");require(curvature<.00035,"Structured/high-frequency GI noise on the neutral ceiling");
        frame(true);auto stableCeiling=giImage(1440,900);double driftCeiling=0;for(std::size_t i=0;i<ceiling.size();i+=4)for(int c=0;c<3;++c)driftCeiling+=std::abs(ceiling[i+c]-stableCeiling[i+c]);require(driftCeiling/(1440*900*3)<.002,"Converged ceiling GI flickers");
        scene.camera()->position=savedPosition;scene.camera()->yaw=savedYaw;scene.camera()->pitch=savedPitch;
    }
    for(int i=0;i<16;++i)frame(true);
    std::ofstream timings(out/"frame-times.csv");timings<<"frame,gi,milliseconds\n";
    for(int i=0;i<160;++i){const bool enabled=(i/8)%4==1||(i/8)%4==2;const double ms=frame(enabled);timings<<i<<','<<enabled<<','<<ms<<'\n';}
    std::ofstream rotating(out/"rotating-frame-times.csv");rotating<<"frame,gi,milliseconds\n";
    const float yaw=scene.camera()->yaw;
    for(int i=0;i<48;++i){const bool enabled=i>=24;scene.camera()->yaw=yaw+float(i%24);const double ms=frame(enabled);rotating<<i<<','<<enabled<<','<<ms<<'\n';if(enabled)giImage(1440,900);}
    settings.lightingModel=LightingModel::BlinnPhong;frame(true);require(!hasGi(),"PBR GI runs in classic mode");settings.lightingModel=LightingModel::CookTorranceGGX;
    settings.depthWrite=false;frame(true);require(!hasGi(),"GI runs without depth writes");settings.depthWrite=true;
    if(!terrain&&scene.rayTracingHardwareSupported()){
        settings.rayTracing=true;const auto started=std::chrono::steady_clock::now();
        do{frame(true,480,300);require(std::chrono::duration<double>(std::chrono::steady_clock::now()-started).count()<120,"Ray compatibility warmup timed out");}while(!scene.rayTracingHardwareActive());
        require(!hasGi(),"SSGI runs on top of active ray lighting");std::cout<<"PASS active hardware ray lighting bypasses SSGI\n";
    }
    std::cout<<"PASS local colored bounce, source energy, validated temporal history, zero strength, material exclusions, odd resize, quality, rotation, depth and RT compatibility\n";
    scene.onExit();return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
