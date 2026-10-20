#pragma once
#include "Rendering/Shader.h"
#include "Rendering/Material.h"
#include "Rendering/Graphics/RenderSettings.h"
#include "Diagnostics/DrawCalls.h"
#include <memory>
namespace engine {
// Current-frame opaque scene reflections. Missing rays retain the existing IBL.
// No temporal history is retained across camera cuts or material changes.
class ScreenSpaceReflections final {
public:
    explicit ScreenSpaceReflections(std::filesystem::path path):path_(std::move(path)){}
    ~ScreenSpaceReflections(){glDeleteTextures(5,textures_);if(framebuffer_)gl::DeleteFramebuffers(1,&framebuffer_);if(vao_)gl::DeleteVertexArrays(1,&vao_);}
    ScreenSpaceReflections(const ScreenSpaceReflections&)=delete;
    GLuint samplingTexture()const noexcept{return textures_[3];}
    template<class Draw> void prepare(int width,int height,const glm::mat4& projection,const ScreenSpaceReflectionsSettings& settings,Draw&& inputDraw){
        State saved;
        if(!shader_){shader_=std::make_unique<Shader>(path_,std::initializer_list<std::string>{"Evaluate","Upsample"});glGenTextures(5,textures_);gl::GenFramebuffers(1,&framebuffer_);gl::GenVertexArrays(1,&vao_);}
        gl::ActiveTexture(gl::Texture0);gl::BindSampler(0,0);
        const int w=std::max(1,(width+1)/2),h=std::max(1,(height+1)/2);
        if(width_!=width||height_!=height||sampleWidth_!=w||sampleHeight_!=h){
            allocate(textures_[0],width,height,0x881A,GL_RGBA,GL_FLOAT); // unexposed opaque scene radiance
            allocate(textures_[1],width,height,0x8814,GL_RGBA,GL_FLOAT); // octahedral view normal + roughness + float32 linear depth
            allocate(textures_[2],width,height,gl::DepthComponent24,GL_DEPTH_COMPONENT,GL_UNSIGNED_INT);
            allocate(textures_[3],w,h,0x881A,GL_RGBA,GL_FLOAT);
            allocate(textures_[4],width,height,0x881A,GL_RGBA,GL_FLOAT);
            width_=width;height_=height;sampleWidth_=w;sampleHeight_=h;
        }
        gl::BindFramebuffer(gl::Framebuffer,framebuffer_);
        gl::FramebufferTexture2D(gl::Framebuffer,0x8CE0,GL_TEXTURE_2D,textures_[0],0);
        gl::FramebufferTexture2D(gl::Framebuffer,0x8CE1,GL_TEXTURE_2D,textures_[1],0);
        gl::FramebufferTexture2D(gl::Framebuffer,0x8D00,GL_TEXTURE_2D,textures_[2],0);
        const GLenum outputs[]={0x8CE0,0x8CE1};gl::DrawBuffers(2,outputs);glReadBuffer(0x8CE0);check();
        glViewport(0,0,width,height);glDisable(GL_SCISSOR_TEST);glDisable(GL_STENCIL_TEST);glDisable(GL_BLEND);glDisable(0x8DB9);glPolygonMode(GL_FRONT_AND_BACK,GL_FILL);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
        glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LESS);glDepthMask(GL_TRUE);glClearDepth(1);glClearColor(0,0,0,0);glClear(GL_DEPTH_BUFFER_BIT|GL_COLOR_BUFFER_BIT);
        {DrawCalls::Scope scope(std::nullopt,"SSR inputs");inputDraw();}
        bind(0,textures_[0]);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,0x2703);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);gl::GenerateMipmap(GL_TEXTURE_2D);
        glDisable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);glDisable(GL_CULL_FACE);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
        gl::FramebufferTexture2D(gl::Framebuffer,0x8D00,GL_TEXTURE_2D,0,0);gl::FramebufferTexture2D(gl::Framebuffer,0x8CE1,GL_TEXTURE_2D,0,0);glDrawBuffer(0x8CE0);glReadBuffer(0x8CE0);gl::BindVertexArray(vao_);
        const auto configure=[&]{shader_->setInt("geometryImage",0);shader_->setInt("radianceImage",1);shader_->setInt("reflectionImage",2);shader_->setMatrix4("projection",projection);shader_->setMatrix4("inverseProjection",glm::inverse(projection));shader_->setVector2("fullSize",{width,height});shader_->setVector2("reflectionSize",{w,h});shader_->setFloat("radius",std::clamp(std::isfinite(settings.distance)?settings.distance:40.f,.25f,100.f));shader_->setFloat("maxRoughness",std::clamp(std::isfinite(settings.maxRoughness)?settings.maxRoughness:.65f,.1f,.9f));shader_->setFloat("strength",std::clamp(std::isfinite(settings.strength)?settings.strength:1.f,0.f,1.f));shader_->setInt("quality",std::clamp(settings.quality,0,2));shader_->setBool("orthographic",std::abs(projection[3][3])>.5f);bind(0,textures_[1]);bind(1,textures_[0]);};
        target(textures_[3],w,h);shader_->usePass("Evaluate");configure();draw("SSR trace");
        target(textures_[4],width,height);shader_->usePass("Upsample");configure();bind(2,textures_[3]);draw("SSR resolve");
    }
    void bind(Material& material,int width,int height)const {gl::ActiveTexture(gl::Texture0+28);gl::BindSampler(28,0);glBindTexture(GL_TEXTURE_2D,textures_[4]);material.set("sceneReflectionImage",28);material.set("sceneReflectionViewport",glm::vec2(width,height));material.set("hasSceneReflections",true);}
private:
    std::filesystem::path path_;std::unique_ptr<Shader> shader_;GLuint textures_[5]{},framebuffer_=0,vao_=0;int width_=0,height_=0,sampleWidth_=0,sampleHeight_=0;
    static void allocate(GLuint t,int w,int h,GLint format,GLenum channels,GLenum type){glBindTexture(GL_TEXTURE_2D,t);glTexImage2D(GL_TEXTURE_2D,0,format,w,h,0,channels,type,nullptr);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,gl::ClampToEdge);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,gl::ClampToEdge);}
    static void bind(int unit,GLuint t){gl::ActiveTexture(gl::Texture0+unit);gl::BindSampler(unit,0);glBindTexture(GL_TEXTURE_2D,t);}
    void target(GLuint t,int w,int h){gl::FramebufferTexture2D(gl::Framebuffer,0x8CE0,GL_TEXTURE_2D,t,0);check();glViewport(0,0,w,h);}
    static void check(){if(gl::CheckFramebufferStatus(gl::Framebuffer)!=0x8CD5)throw std::runtime_error("Screen-space reflections framebuffer is incomplete");}
    static void draw(const char* label){DrawCalls::Scope scope(std::nullopt,label,{},"Fullscreen");glDrawArrays(GL_TRIANGLES,0,3);}
    struct State {
        GLint draw,read,readBuffer,viewport[4],active,program,vao,depthFunc,front,polygon[2],textures[3],samplers[3];GLboolean depth,write,blend,cull,scissor,stencil,srgb,color[4];GLdouble clear;GLfloat clearColor[4];
        State():depth(glIsEnabled(GL_DEPTH_TEST)),blend(glIsEnabled(GL_BLEND)),cull(glIsEnabled(GL_CULL_FACE)),scissor(glIsEnabled(GL_SCISSOR_TEST)),stencil(glIsEnabled(GL_STENCIL_TEST)),srgb(glIsEnabled(0x8DB9)){
            glGetIntegerv(0x8CA6,&draw);glGetIntegerv(0x8CAA,&read);glGetIntegerv(GL_READ_BUFFER,&readBuffer);glGetIntegerv(GL_VIEWPORT,viewport);glGetIntegerv(0x84E0,&active);glGetIntegerv(gl::CurrentProgram,&program);glGetIntegerv(0x85B5,&vao);glGetIntegerv(GL_DEPTH_FUNC,&depthFunc);glGetIntegerv(GL_FRONT_FACE,&front);glGetIntegerv(GL_POLYGON_MODE,polygon);glGetBooleanv(GL_DEPTH_WRITEMASK,&write);glGetBooleanv(GL_COLOR_WRITEMASK,color);glGetDoublev(GL_DEPTH_CLEAR_VALUE,&clear);glGetFloatv(GL_COLOR_CLEAR_VALUE,clearColor);
            for(int i=0;i<3;++i){gl::ActiveTexture(gl::Texture0+i);glGetIntegerv(GL_TEXTURE_BINDING_2D,&textures[i]);glGetIntegerv(0x8919,&samplers[i]);}gl::ActiveTexture(active);
        }
        ~State(){gl::BindFramebuffer(0x8CA9,draw);gl::BindFramebuffer(0x8CA8,read);glReadBuffer(readBuffer);glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);gl::UseProgram(program);gl::BindVertexArray(vao);for(int i=0;i<3;++i){bind(i,textures[i]);gl::BindSampler(i,samplers[i]);}gl::ActiveTexture(active);restore(GL_DEPTH_TEST,depth);restore(GL_BLEND,blend);restore(GL_CULL_FACE,cull);restore(GL_SCISSOR_TEST,scissor);restore(GL_STENCIL_TEST,stencil);restore(0x8DB9,srgb);glDepthFunc(depthFunc);glDepthMask(write);glFrontFace(front);glPolygonMode(GL_FRONT_AND_BACK,polygon[0]);glColorMask(color[0],color[1],color[2],color[3]);glClearDepth(clear);glClearColor(clearColor[0],clearColor[1],clearColor[2],clearColor[3]);}
        static void restore(GLenum cap,bool on){if(on)glEnable(cap);else glDisable(cap);}
    };
};
}
