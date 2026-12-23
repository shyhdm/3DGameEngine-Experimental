#pragma once
#include "Rendering/Shader.h"
#include "Rendering/Graphics/RenderCommon.h"
#include "Diagnostics/DrawCalls.h"
#include <memory>
namespace engine {
class BloomEffect final {
public:
    explicit BloomEffect(std::filesystem::path path):path_(std::move(path)){}
    ~BloomEffect(){cancel();glDeleteTextures(1,&particleColor_);glDeleteTextures(1,&particleBase_);if(particleFbo_)gl::DeleteFramebuffers(1,&particleFbo_);for(auto& level:levels_)glDeleteTextures(2,level.textures);glDeleteTextures(1,&color_);glDeleteTextures(1,&depth_);glDeleteTextures(1,&emission_);glDeleteTextures(2,flareTextures_);glDeleteTextures(1,&visibility_);if(framebuffer_)gl::DeleteFramebuffers(1,&framebuffer_);if(filterFramebuffer_)gl::DeleteFramebuffers(1,&filterFramebuffer_);if(vao_)gl::DeleteVertexArrays(1,&vao_);}
    BloomEffect(const BloomEffect&)=delete;
    static glm::vec3 inverseDisplay(glm::vec3 c){c=glm::clamp(c,glm::vec3(0),glm::vec3(.9999f));for(int i=0;i<3;++i)c[i]=c[i]<=.04045f?c[i]/12.92f:std::pow((c[i]+.055f)/1.055f,2.4f);return glm::min(c/(glm::vec3(1)-c),glm::vec3(60000));}
    bool begin(int width,int height,bool enabled,bool captureEmission=false){
        cancel();if(!enabled||width<=0||height<=0)return false;
        saved_=std::make_unique<State>();captureEmission_=captureEmission;
        try{
            if(!shader_){shader_=std::make_unique<Shader>(path_,std::initializer_list<std::string>{"Down","Up","Composite","ParticleBackground","ParticleResolve"});gl::GenFramebuffers(1,&framebuffer_);gl::GenFramebuffers(1,&filterFramebuffer_);gl::GenVertexArrays(1,&vao_);glGenTextures(1,&color_);glGenTextures(1,&depth_);glGenTextures(1,&emission_);}
            if(width!=width_||height!=height_){
                for(auto& level:levels_)glDeleteTextures(2,level.textures);levels_.clear();
                allocate(color_,width,height,0x881A,GL_RGBA,GL_FLOAT);allocate(depth_,width,height,gl::DepthComponent24,GL_DEPTH_COMPONENT,GL_UNSIGNED_INT);
                int w=width,h=height;for(int i=0;i<6;++i){w=std::max(1,(w+1)/2);h=std::max(1,(h+1)/2);Level level;level.width=w;level.height=h;glGenTextures(2,level.textures);for(auto texture:level.textures)allocate(texture,w,h,0x881A,GL_RGBA,GL_FLOAT);levels_.push_back(level);if(w==1&&h==1)break;}
                width_=width;height_=height;
            }
            if(captureEmission_&&(emissionWidth_!=width||emissionHeight_!=height)){
                allocate(emission_,width,height,0x881A,GL_RGBA,GL_FLOAT);emissionWidth_=width;emissionHeight_=height;
            }
            gl::BindFramebuffer(gl::Framebuffer,framebuffer_);gl::FramebufferTexture2D(gl::Framebuffer,0x8CE0,GL_TEXTURE_2D,color_,0);gl::FramebufferTexture2D(gl::Framebuffer,0x8D00,GL_TEXTURE_2D,depth_,0);gl::FramebufferTexture2D(gl::Framebuffer,0x8CE1,GL_TEXTURE_2D,captureEmission_?emission_:0,0);glDrawBuffer(0x8CE0);glReadBuffer(0x8CE0);check();return true;
        }catch(...){cancel();throw;}
    }
    void emissionOutput(bool enabled){if(saved_&&captureEmission_){const GLenum buffers[]={0x8CE0,enabled?GLenum(0x8CE1):GLenum(GL_NONE)};gl::DrawBuffers(2,buffers);}}
    void clearEmission(){if(saved_&&captureEmission_){GLfloat color[4];glGetFloatv(GL_COLOR_CLEAR_VALUE,color);glDrawBuffer(0x8CE1);glClearColor(0,0,0,0);glClear(GL_COLOR_BUFFER_BIT);glClearColor(color[0],color[1],color[2],color[3]);emissionOutput(true);}}
    // The native particle shaders sample and composite display RGB, including
    // premultiplied whitewater. Keep scene depth shared for glass and flare occlusion.
    template<class Draw> void drawDisplayParticles(glm::vec3 background,Draw&& render){
        State restore;
        if(!particleFbo_){
            gl::GenFramebuffers(1,&particleFbo_);
            glGenTextures(1,&particleColor_);glGenTextures(1,&particleBase_);
        }
        if(particleWidth_!=width_||particleHeight_!=height_){
            allocate(particleColor_,width_,height_,GL_RGBA8,GL_RGBA,GL_UNSIGNED_BYTE);
            allocate(particleBase_,width_,height_,GL_RGBA8,GL_RGBA,GL_UNSIGNED_BYTE);
            particleWidth_=width_;particleHeight_=height_;
        }
        gl::BindFramebuffer(gl::Framebuffer,particleFbo_);
        gl::FramebufferTexture2D(gl::Framebuffer,0x8CE0,GL_TEXTURE_2D,particleColor_,0);
        gl::FramebufferTexture2D(gl::Framebuffer,0x8CE1,GL_TEXTURE_2D,particleBase_,0);
        gl::FramebufferTexture2D(gl::Framebuffer,0x8D00,GL_TEXTURE_2D,depth_,0);
        glDrawBuffer(0x8CE0);glReadBuffer(0x8CE0);check();
        auto transfer=[&](const char* pass,GLuint source){
            glViewport(0,0,width_,height_);
            glDisable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);glDisable(GL_BLEND);
            glDisable(GL_CULL_FACE);glDisable(GL_SCISSOR_TEST);glDisable(GL_STENCIL_TEST);
            glDisable(0x8DB9);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
            gl::BindVertexArray(vao_);shader_->usePass(pass);
            shader_->setInt("sourceImage",0);bind(0,source);
            if(source==particleColor_){shader_->setInt("baseImage",1);bind(1,particleBase_);}
            draw(pass);
        };
        // LiquidLighting copies the entire scene with alpha=1. Save the input
        // alongside the scratch color so a copy cannot overwrite untouched HDR.
        const GLenum outputs[]={0x8CE0,0x8CE1};
        gl::DrawBuffers(2,outputs);
        transfer("ParticleBackground",color_);
        glDrawBuffer(0x8CE0);
        glClearColor(background.x,background.y,background.z,1);
        glEnable(GL_DEPTH_TEST);glDepthMask(GL_TRUE);
        render();
        gl::BindFramebuffer(gl::Framebuffer,framebuffer_);
        transfer("ParticleResolve",particleColor_);
    }
    void cancel()noexcept{saved_.reset();}
    void finish(const BloomSettings& settings,const LensFlareSettings& flare,glm::vec4 sun,glm::vec3 sunRadiance){
        if(!saved_)return;
        glDisable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);glDisable(GL_BLEND);glDisable(GL_CULL_FACE);glDisable(GL_SCISSOR_TEST);glDisable(GL_STENCIL_TEST);glDisable(0x8DB9);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);glPolygonMode(GL_FRONT_AND_BACK,GL_FILL);gl::BindVertexArray(vao_);
        const GLuint scene=color_;GLuint source=scene;
        const bool bloomActive=settings.enabled&&settings.strength>0,flareActive=flare.enabled&&flare.strength>0;
        if(bloomActive){shader_->usePass("Down");shader_->setInt("sourceImage",0);shader_->setFloat("threshold",std::max(settings.threshold,0.f));
        for(size_t i=0;i<levels_.size();++i){auto& level=levels_[i];target(level.textures[0],level.width,level.height);bind(0,source);shader_->setBool("extract",i==0);draw("BloomDownsample");source=level.textures[0];}
        source=levels_.back().textures[0];shader_->usePass("Up");shader_->setInt("sourceImage",0);shader_->setInt("baseImage",1);shader_->setFloat("radius",std::clamp(settings.radius,.5f,3.f));
        for(int i=int(levels_.size())-2;i>=0;--i){auto& level=levels_[i];target(level.textures[1],level.width,level.height);bind(0,source);bind(1,level.textures[0]);draw("BloomUpsample");source=level.textures[1];}
        }
        if(flareActive){
            if(!flareShader_){flareShader_=std::make_unique<Shader>(path_.parent_path()/"LensFlare.glsl",std::initializer_list<std::string>{"Extract","Visibility","Generate"});glGenTextures(2,flareTextures_);glGenTextures(1,&visibility_);allocate(visibility_,1,1,0x881A,GL_RGBA,GL_FLOAT);}
            const int w=std::max(1,(width_+3)/4),h=std::max(1,(height_+3)/4);
            if(w!=flareWidth_||h!=flareHeight_){for(auto texture:flareTextures_)allocate(texture,w,h,0x881A,GL_RGBA,GL_FLOAT);flareWidth_=w;flareHeight_=h;}
            target(flareTextures_[0],w,h);flareShader_->usePass("Extract");flareShader_->setInt("sourceImage",0);flareShader_->setInt("depthImage",1);flareShader_->setFloat("threshold",std::max(flare.threshold,0.f));flareShader_->setVector4("sun",sun);flareShader_->setVector3("sunRadiance",sunRadiance);flareShader_->setFloat("aspect",float(width_)/height_);bind(0,emission_);bind(1,depth_);draw("LensFlareExtract");
            target(visibility_,1,1);flareShader_->usePass("Visibility");flareShader_->setInt("depthImage",1);flareShader_->setVector4("sun",sun);flareShader_->setFloat("aspect",float(width_)/height_);bind(1,depth_);draw("LensFlareVisibility");
            target(flareTextures_[1],w,h);flareShader_->usePass("Generate");flareShader_->setInt("sourceImage",0);flareShader_->setInt("visibilityImage",2);bind(2,visibility_);flareShader_->setVector4("sun",sun);flareShader_->setVector3("sunRadiance",sunRadiance);flareShader_->setFloat("threshold",std::max(flare.threshold,0.f));
            flareShader_->setFloat("starStrength",std::clamp(flare.starStrength,0.f,2.f));flareShader_->setFloat("starLength",std::clamp(flare.starLength,.02f,.3f));flareShader_->setFloat("rotation",glm::radians(flare.rotation));flareShader_->setInt("apertureShape",std::clamp(flare.apertureShape,0,1));flareShader_->setFloat("apertureSoftness",std::clamp(flare.apertureSoftness,.05f,1.f));flareShader_->setFloat("ghostSpacing",std::clamp(flare.ghostSpacing,.1f,1.f));flareShader_->setFloat("haloRadius",std::clamp(flare.haloRadius,.05f,.6f));flareShader_->setFloat("chromaticAberration",std::clamp(flare.chromaticAberration,0.f,.02f));flareShader_->setFloat("aspect",float(width_)/height_);bind(0,flareTextures_[0]);draw("LensFlareGenerate");
        }
        gl::BindFramebuffer(0x8CA9,saved_->draw);glViewport(saved_->viewport[0],saved_->viewport[1],width_,height_);shader_->usePass("Composite");shader_->setInt("sourceImage",0);shader_->setInt("baseImage",1);shader_->setFloat("strength",bloomActive?std::max(settings.strength,0.f):0.f);shader_->setInt("flareImage",2);shader_->setFloat("flareStrength",flareActive?std::max(flare.strength,0.f):0.f);bind(0,scene);bind(1,bloomActive?source:scene);bind(2,flareActive?flareTextures_[1]:scene);draw("LightingComposite");
        gl::BindFramebuffer(0x8CA8,framebuffer_);gl::BindFramebuffer(0x8CA9,saved_->draw);gl::BlitFramebuffer(0,0,width_,height_,saved_->viewport[0],saved_->viewport[1],saved_->viewport[0]+width_,saved_->viewport[1]+height_,GL_DEPTH_BUFFER_BIT,GL_NEAREST);cancel();
    }
private:
    struct Level{GLuint textures[2]{};int width=0,height=0;};
    GLuint particleFbo_=0,particleColor_=0,particleBase_=0;
    int particleWidth_=0,particleHeight_=0;
    struct State{
        GLint draw,read,readBuffer,viewport[4],program,vao,active,textures[3],samplers[3],polygon[2];GLboolean depth,blend,cull,scissor,stencil,srgb,write,colors[4];GLfloat clear[4];
        State():depth(glIsEnabled(GL_DEPTH_TEST)),blend(glIsEnabled(GL_BLEND)),cull(glIsEnabled(GL_CULL_FACE)),scissor(glIsEnabled(GL_SCISSOR_TEST)),stencil(glIsEnabled(GL_STENCIL_TEST)),srgb(glIsEnabled(0x8DB9)){
            glGetIntegerv(0x8CA6,&draw);glGetIntegerv(0x8CAA,&read);glGetIntegerv(GL_READ_BUFFER,&readBuffer);glGetIntegerv(GL_VIEWPORT,viewport);glGetIntegerv(gl::CurrentProgram,&program);glGetIntegerv(0x85B5,&vao);glGetIntegerv(0x84E0,&active);glGetIntegerv(GL_POLYGON_MODE,polygon);glGetBooleanv(GL_DEPTH_WRITEMASK,&write);glGetBooleanv(GL_COLOR_WRITEMASK,colors);glGetFloatv(GL_COLOR_CLEAR_VALUE,clear);for(int i=0;i<3;++i){gl::ActiveTexture(gl::Texture0+i);glGetIntegerv(GL_TEXTURE_BINDING_2D,&textures[i]);glGetIntegerv(0x8919,&samplers[i]);}gl::ActiveTexture(active);
        }
        ~State(){gl::BindFramebuffer(0x8CA9,draw);gl::BindFramebuffer(0x8CA8,read);glReadBuffer(readBuffer);glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);gl::UseProgram(program);gl::BindVertexArray(vao);for(int i=0;i<3;++i){bind(i,textures[i]);gl::BindSampler(i,samplers[i]);}gl::ActiveTexture(active);restore(GL_DEPTH_TEST,depth);restore(GL_BLEND,blend);restore(GL_CULL_FACE,cull);restore(GL_SCISSOR_TEST,scissor);restore(GL_STENCIL_TEST,stencil);restore(0x8DB9,srgb);glDepthMask(write);glColorMask(colors[0],colors[1],colors[2],colors[3]);glPolygonMode(GL_FRONT_AND_BACK,polygon[0]);glClearColor(clear[0],clear[1],clear[2],clear[3]);}
        static void restore(GLenum flag,bool enabled){if(enabled)glEnable(flag);else glDisable(flag);}
    };
    std::filesystem::path path_;std::unique_ptr<Shader> shader_,flareShader_;std::unique_ptr<State> saved_;std::vector<Level> levels_;GLuint emission_=0;bool captureEmission_=false;int emissionWidth_=0,emissionHeight_=0;GLuint visibility_=0,flareTextures_[2]{};int flareWidth_=0,flareHeight_=0;GLuint framebuffer_=0,filterFramebuffer_=0,vao_=0,color_=0,depth_=0;int width_=0,height_=0;
    static void bind(int unit,GLuint texture){gl::ActiveTexture(gl::Texture0+unit);gl::BindSampler(unit,0);glBindTexture(GL_TEXTURE_2D,texture);}
    static void allocate(GLuint texture,int width,int height,GLint format,GLenum channels,GLenum type){bind(0,texture);glTexImage2D(GL_TEXTURE_2D,0,format,width,height,0,channels,type,nullptr);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,channels==GL_DEPTH_COMPONENT?GL_NEAREST:GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,channels==GL_DEPTH_COMPONENT?GL_NEAREST:GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,gl::ClampToEdge);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,gl::ClampToEdge);}
    static void check(){if(gl::CheckFramebufferStatus(gl::Framebuffer)!=0x8CD5)throw std::runtime_error("Bloom framebuffer is incomplete");}
    void target(GLuint texture,int width,int height){gl::BindFramebuffer(gl::Framebuffer,filterFramebuffer_);gl::FramebufferTexture2D(gl::Framebuffer,0x8CE0,GL_TEXTURE_2D,texture,0);glDrawBuffer(0x8CE0);glReadBuffer(0x8CE0);check();glViewport(0,0,width,height);}
    static void draw(const char* pass){DrawCalls::Scope scope(DrawCalls::Stage::Scene,pass,{},"Fullscreen");glDrawArrays(GL_TRIANGLES,0,3);}
};
}
