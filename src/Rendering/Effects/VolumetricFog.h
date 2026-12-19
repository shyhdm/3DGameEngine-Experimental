#pragma once
#include "Rendering/Material.h"
#include "Rendering/DirectionalShadowView.h"
#include "Diagnostics/RayTracingDiagnostics.h"
#include "Rendering/Effects/FogVolumeInputs.h"
#include <optional>
#include <fstream>
#include <sstream>
#include <array>
#include "Rendering/Lights/PunctualLight.h"
#include <glm/gtc/type_ptr.hpp>
namespace engine {
class VolumetricFog final {
public:
    explicit VolumetricFog(std::filesystem::path path):path_(std::move(path)){}
    ~VolumetricFog(){for(auto program:programs_)if(program)gl::DeleteProgram(program);if(texture_)glDeleteTextures(1,&texture_);if(noise_)glDeleteTextures(1,&noise_);}
    VolumetricFog(const VolumetricFog&)=delete;
    bool prepare(int width,int height,const glm::mat4& projection,const glm::mat4& view,
                 glm::vec3 camera,glm::vec3 sun,glm::vec3 radiance,const glm::mat4& lightSpace,
                 GLuint shadow,const VolumetricFogSettings& settings,
                 const std::vector<PunctualLightData>& lights,const std::array<glm::vec4,16>& shadowInfo,
                 const std::array<glm::mat4,16>& shadowMatrices,GLuint localShadow,const DirectionalCascades* cascades=nullptr,std::uint64_t shadowRevision=0,
                 GLuint fogRadianceMap=0,std::uint64_t environmentRevision=0,float environmentStrength=0.f) {
        active_=false;
        if(!settings.enabled){timer_.Reset();cached_.reset();reused_=false;error_.clear();return false;}
        if(!error_.empty())return false;
        try {
            auto inputs=FogVolumeInputs::capture(width,height,projection,view,camera,sun,radiance,lightSpace,shadow,settings,lights,shadowInfo,shadowMatrices,localShadow,cascades,shadowRevision);
            inputs.fogRadianceMap=fogRadianceMap;
            inputs.environmentRevision=environmentRevision;
            inputs.environmentStrength=fogRadianceMap?std::max(environmentStrength,0.f):0.f;
            if(cached_&&*cached_==inputs){active_=true;reused_=true;return true;}
            // Commit only after a successful dispatch; exceptions never validate stale data.
            cached_.reset();reused_=false;
            initialize(settings.referenceFogSampling);State saved(getIndexed_,bindImage_);
            const int columns=std::clamp((width+3)/4,1,384),rows=std::clamp((height+3)/4,1,216);
            gl::ActiveTexture(gl::Texture0);gl::BindSampler(0,0);glBindTexture(0x806F,texture_);
            if(columns!=columns_||rows!=rows_){
                gl::TexImage3D(0x806F,0,0x881A,columns,rows,slices,0,GL_RGBA,GL_FLOAT,nullptr);
                glTexParameteri(0x806F,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(0x806F,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
                for(auto axis:{GLenum(GL_TEXTURE_WRAP_S),GLenum(GL_TEXTURE_WRAP_T),GLenum(0x8072)})glTexParameteri(0x806F,axis,gl::ClampToEdge);
                columns_=columns;rows_=rows;
            }
            near_=.05f;far_=std::clamp(settings.distance,1.f,100.f);viewport_={float(width),float(height)};
            forward_=glm::normalize(glm::vec3(glm::inverse(view)*glm::vec4(0,0,-1,0)));
            gl::UseProgram(program_);vector("volumeSize",glm::vec3(columns,rows,slices));gl::Uniform1i(location("fogVolume"),0);matrix("inverseProjection",glm::inverse(projection));matrix("inverseView",glm::inverse(view));matrix("lightSpace",lightSpace);
            vector("cameraPosition",camera);vector("sunDirection",sun);vector("sunRadiance",glm::max(radiance,glm::vec3(0)));
            const float gain=std::clamp(settings.sunScatter,0.f,128.f);
            const float base=settings.adaptiveSunScatter?std::min(gain,1.f):gain;
            const glm::vec2 sunGain{base,gain-base};
            gl::Uniform2fv(location("sunGain"),1,glm::value_ptr(sunGain));
            vector("fogAlbedo",glm::clamp(settings.albedo,glm::vec3(0),glm::vec3(1)));
            glm::vec4 medium{std::clamp(settings.density,0.f,.2f),std::clamp(settings.anisotropy,-.9f,.9f),std::clamp(settings.heightFalloff,0.f,2.f),settings.baseHeight};
            gl::Uniform4fv(location("fogMedium"),1,glm::value_ptr(medium));glm::vec2 range{near_,far_};gl::Uniform2fv(location("depthRange"),1,glm::value_ptr(range));
            glBindTexture(GL_TEXTURE_2D,shadow);gl::Uniform1i(location("sunShadow"),0);
            gl::Uniform1i(location("shadowCascadeCount"),cascades?cascades->count:1);matrix("shadowCameraView",view);
            if(cascades){gl::Uniform4fv(location("shadowCascadeSplits"),1,glm::value_ptr(cascades->splits));gl::Uniform4fv(location("shadowCascadeBiasScales"),1,glm::value_ptr(cascades->biasScales));gl::UniformMatrix4fv(location("shadowCascadeMatrices[0]"),4,GL_FALSE,glm::value_ptr(cascades->matrices[0]));}
            const int count=localShadow?std::min(int(lights.size()),16):0;
            gl::Uniform1i(location("localLightCount"),count);
            for(int index=0;index<count;++index){
                const auto& light=lights[index];const auto key="["+std::to_string(index)+"]";
                const glm::vec4 position(light.position,light.range),color(light.color*std::max(light.intensity,0.f)*std::clamp(settings.localScatter,0.f,128.f),light.radius);
                const glm::vec4 direction(light.direction,light.outerCos),cone(light.innerCos,float(light.type),0,0);
                gl::Uniform4fv(location(("localPositionRange"+key).c_str()),1,glm::value_ptr(position));
                gl::Uniform4fv(location(("localColorRadius"+key).c_str()),1,glm::value_ptr(color));
                gl::Uniform4fv(location(("localDirectionCone"+key).c_str()),1,glm::value_ptr(direction));
                gl::Uniform4fv(location(("localConeType"+key).c_str()),1,glm::value_ptr(cone));
            }
            if(count>0){
                gl::Uniform4fv(location("localShadowInfo[0]"),count,glm::value_ptr(shadowInfo[0]));
                gl::UniformMatrix4fv(location("localShadowMatrix[0]"),count,GL_FALSE,glm::value_ptr(shadowMatrices[0]));
            }
            gl::ActiveTexture(gl::Texture0+1);gl::BindSampler(1,0);glBindTexture(0x8C1A,localShadow);gl::Uniform1i(location("localShadowMap"),1);
            gl::ActiveTexture(gl::Texture0+2);gl::BindSampler(2,0);glBindTexture(0x8513,fogRadianceMap);
            gl::Uniform1i(location("fogRadiance"),2);
            gl::Uniform1f(location("fogEnvironmentStrength"),inputs.environmentStrength*std::clamp(settings.ambientScatter,0.f,4.f));
            gl::ActiveTexture(gl::Texture0+3);gl::BindSampler(3,0);
            glBindTexture(GL_TEXTURE_2D,noise_);
            gl::Uniform1i(location("fogBlueNoise"),3);
            bindImage_(0,texture_,0,GL_TRUE,0,0x88B9,0x881A);
            {RayGpuTimer::Scope timing(&timer_);dispatch_((columns+7)/8,(rows+7)/8,1);barrier_(0x20|0x8);}
            cached_=std::move(inputs);active_=true;return true;
        }catch(const std::exception& e){error_=e.what();return false;}
    }
    glm::vec2 depthRange()const{return {near_,far_};}
    void bind(Material& material)const {
        material.set("hasVolumetricFog",active_);material.set("volumetricFogTexture",29);
        material.set("filterFog",active_&&cached_&&!cached_->settings.referenceFogSampling);
        material.set("fogCameraForward",forward_);material.set("fogParameters",glm::vec4(near_,far_,viewport_));
        if(active_){GLint old=0;glGetIntegerv(0x84E0,&old);gl::ActiveTexture(gl::Texture0+29);gl::BindSampler(29,0);glBindTexture(0x806F,texture_);gl::ActiveTexture(old);}
    }
    std::string status()const {if(!error_.empty())return "体积光未启用："+error_;return active_?(reused_?std::string("Fog grid: cached (no dispatch)"):timer_.Stats("Fog grid GPU AVG / P95 / MAX")):std::string{};}
private:
    std::optional<FogVolumeInputs> cached_;bool reused_=false;
    static constexpr int slices=128;
    using Dispatch=void(APIENTRY*)(GLuint,GLuint,GLuint);using Barrier=void(APIENTRY*)(GLbitfield);
    using BindImage=void(APIENTRY*)(GLuint,GLuint,GLint,GLboolean,GLint,GLenum,GLenum);using GetIndexed=void(APIENTRY*)(GLenum,GLuint,GLint*);
    Dispatch dispatch_=nullptr;Barrier barrier_=nullptr;BindImage bindImage_=nullptr;GetIndexed getIndexed_=nullptr;
    std::filesystem::path path_;GLuint program_=0,texture_=0,noise_=0;int columns_=0,rows_=0;float near_=.05f,far_=40;glm::vec2 viewport_{1};glm::vec3 forward_{0,0,-1};bool active_=false;std::string error_;RayGpuTimer timer_;
    std::array<GLuint,2> programs_{};
    GLint location(const char* name)const{return gl::GetUniformLocation(program_,name);}
    void matrix(const char* name,const glm::mat4& value){gl::UniformMatrix4fv(location(name),1,GL_FALSE,glm::value_ptr(value));}
    void vector(const char* name,glm::vec3 value){gl::Uniform3fv(location(name),1,glm::value_ptr(value));}
    void initialize(bool reference){
        program_=programs_[reference];
        if(program_)return;
        auto context=glfwGetCurrentContext();int major=glfwGetWindowAttrib(context,GLFW_CONTEXT_VERSION_MAJOR),minor=glfwGetWindowAttrib(context,GLFW_CONTEXT_VERSION_MINOR);
        if((major<4||(major==4&&minor<3))&&(!glfwExtensionSupported("GL_ARB_compute_shader")||!glfwExtensionSupported("GL_ARB_shader_image_load_store")))throw std::runtime_error("驱动不支持计算着色器和体积纹理写入");
        dispatch_=reinterpret_cast<Dispatch>(glfwGetProcAddress("glDispatchCompute"));barrier_=reinterpret_cast<Barrier>(glfwGetProcAddress("glMemoryBarrier"));bindImage_=reinterpret_cast<BindImage>(glfwGetProcAddress("glBindImageTexture"));getIndexed_=reinterpret_cast<GetIndexed>(glfwGetProcAddress("glGetIntegeri_v"));
        if(!dispatch_||!barrier_||!bindImage_||!getIndexed_)throw std::runtime_error("驱动不支持体积光计算");
        std::ifstream input(path_,std::ios::binary);if(!input)throw std::runtime_error("Cannot read "+path_.string());std::ostringstream stream;stream<<input.rdbuf();auto source=stream.str();
        // Compile the original kernel only for a requested live comparison.
        if(reference)source.insert(source.find('\n')+1,"#define FOG_REFERENCE 1\n");
        programs_[reference]=program_=ProgramResources::compute(source);
        if(texture_)return;
        glGenTextures(1,&texture_);
        // Only the first STBN plane: the sampling pattern never depends on frame time.
        std::array<unsigned char,128*128*4> plane{};
        std::ifstream noise(path_.parent_path().parent_path().parent_path()/"Textures"/"STBN"/"stbn_vec2_128x128x64.rgba8.bin",std::ios::binary);
        if(!noise.read(reinterpret_cast<char*>(plane.data()),plane.size()))plane.fill(128);
        GLint oldTexture=0,oldUnpack=0;
        glGetIntegerv(GL_TEXTURE_BINDING_2D,&oldTexture);glGetIntegerv(0x88EF,&oldUnpack);
        gl::BindBuffer(0x88EC,0);
        glGenTextures(1,&noise_);glBindTexture(GL_TEXTURE_2D,noise_);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,128,128,0,GL_RGBA,GL_UNSIGNED_BYTE,plane.data());
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        glBindTexture(GL_TEXTURE_2D,oldTexture);gl::BindBuffer(0x88EC,oldUnpack);
    }
    struct State {
        GLint program,active,texture2d,texture3d,sampler,localArray,localSampler,environmentCube,environmentSampler,noiseTexture,noiseSampler,image[6]{};BindImage bind;
        State(GetIndexed get,BindImage b):bind(b){glGetIntegerv(gl::CurrentProgram,&program);glGetIntegerv(0x84E0,&active);gl::ActiveTexture(gl::Texture0);glGetIntegerv(GL_TEXTURE_BINDING_2D,&texture2d);glGetIntegerv(0x806A,&texture3d);glGetIntegerv(0x8919,&sampler);const GLenum keys[]={0x8F3A,0x8F3B,0x8F3C,0x8F3D,0x8F3E,0x906E};for(int i=0;i<6;++i)get(keys[i],0,&image[i]);gl::ActiveTexture(gl::Texture0+1);glGetIntegerv(0x8C1D,&localArray);glGetIntegerv(0x8919,&localSampler);
            gl::ActiveTexture(gl::Texture0+2);glGetIntegerv(0x8514,&environmentCube);glGetIntegerv(0x8919,&environmentSampler);
            gl::ActiveTexture(gl::Texture0+3);glGetIntegerv(GL_TEXTURE_BINDING_2D,&noiseTexture);glGetIntegerv(0x8919,&noiseSampler);}
        ~State(){gl::ActiveTexture(gl::Texture0+3);glBindTexture(GL_TEXTURE_2D,noiseTexture);gl::BindSampler(3,noiseSampler);
            gl::ActiveTexture(gl::Texture0+2);glBindTexture(0x8513,environmentCube);gl::BindSampler(2,environmentSampler);
            gl::ActiveTexture(gl::Texture0+1);glBindTexture(0x8C1A,localArray);gl::BindSampler(1,localSampler);gl::ActiveTexture(gl::Texture0);bind(0,image[0],image[1],GLboolean(image[2]),image[3],image[4],image[5]);glBindTexture(GL_TEXTURE_2D,texture2d);glBindTexture(0x806F,texture3d);gl::BindSampler(0,sampler);gl::ActiveTexture(active);gl::UseProgram(program);}
    };
};
}

