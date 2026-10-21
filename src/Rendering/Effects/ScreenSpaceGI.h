#pragma once
#include "Rendering/Shader.h"
#include "Rendering/Material.h"
#include "Rendering/Graphics/RenderSettings.h"
#include "Diagnostics/DrawCalls.h"
#include <memory>
namespace engine {
// Visible-surface diffuse bounce with geometry-validated temporal reconstruction.
// History stores indirect irradiance only; the source capture never feeds it back.
class ScreenSpaceGI final {
public:
    explicit ScreenSpaceGI(std::filesystem::path path):path_(std::move(path)){}
    ~ScreenSpaceGI(){glDeleteTextures(9,textures_);if(framebuffer_)gl::DeleteFramebuffers(1,&framebuffer_);if(vao_)gl::DeleteVertexArrays(1,&vao_);}
    ScreenSpaceGI(const ScreenSpaceGI&)=delete;
    GLuint samplingTexture()const noexcept{return textures_[3];}
    template<class Draw> void prepare(int width,int height,const glm::mat4& projection,const ScreenSpaceGISettings& settings,Draw&& inputDraw,const glm::mat4& view=glm::mat4(1)){
        State saved;
        // Subpixel TAA jitter is reprojected by the previous projection; only
        // changes to the underlying lens/clip settings invalidate GI history.
        auto stableProjection=projection;stableProjection[2][0]=previousProjection_[2][0];stableProjection[2][1]=previousProjection_[2][1];stableProjection[3][0]=previousProjection_[3][0];stableProjection[3][1]=previousProjection_[3][1];
        if(!(settings==previousSettings_)||stableProjection!=previousProjection_)invalidateHistory();
        if(historyValid_){const auto relative=previousView_*glm::inverse(view);if(glm::length(glm::vec3(relative[3]))>std::max(settings.radius*.5f,1.f)||glm::dot(glm::vec3(relative[2]),glm::vec3(0,0,1))<.85f)invalidateHistory();}
        if(!shader_){shader_=std::make_unique<Shader>(path_,std::initializer_list<std::string>{"Evaluate","Blur","Upsample","Temporal"});glGenTextures(9,textures_);gl::GenFramebuffers(1,&framebuffer_);gl::GenVertexArrays(1,&vao_);}
        gl::ActiveTexture(gl::Texture0);gl::BindSampler(0,0);
        const int w=std::max(1,(width+1)/2),h=std::max(1,(height+1)/2);
        if(width_!=width||height_!=height||sampleWidth_!=w||sampleHeight_!=h){
            allocate(textures_[0],width,height,0x881A,GL_RGBA,GL_FLOAT); // unexposed outgoing diffuse radiance
            allocate(textures_[1],width,height,0x8814,GL_RGBA,GL_FLOAT); // view normal + float32 linear depth
            allocate(textures_[2],width,height,gl::DepthComponent24,GL_DEPTH_COMPONENT,GL_UNSIGNED_INT);
            allocate(textures_[3],w,h,0x881A,GL_RGBA,GL_FLOAT);allocate(textures_[4],w,h,0x881A,GL_RGBA,GL_FLOAT);
            allocate(textures_[5],width,height,0x881A,GL_RGBA,GL_FLOAT);
            allocate(textures_[6],width,height,0x881A,GL_RGBA,GL_FLOAT);allocate(textures_[7],width,height,0x881A,GL_RGBA,GL_FLOAT);
            allocate(textures_[8],width,height,0x8814,GL_RGBA,GL_FLOAT);
            invalidateHistory();width_=width;height_=height;sampleWidth_=w;sampleHeight_=h;
        }
        gl::BindFramebuffer(gl::Framebuffer,framebuffer_);
        gl::FramebufferTexture2D(gl::Framebuffer,0x8CE0,GL_TEXTURE_2D,textures_[0],0);
        gl::FramebufferTexture2D(gl::Framebuffer,0x8CE1,GL_TEXTURE_2D,textures_[1],0);
        gl::FramebufferTexture2D(gl::Framebuffer,0x8D00,GL_TEXTURE_2D,textures_[2],0);
        const GLenum outputs[]={0x8CE0,0x8CE1};gl::DrawBuffers(2,outputs);glReadBuffer(0x8CE0);check();
        glViewport(0,0,width,height);glDisable(GL_SCISSOR_TEST);glDisable(GL_STENCIL_TEST);glDisable(GL_BLEND);glDisable(0x8DB9);glPolygonMode(GL_FRONT_AND_BACK,GL_FILL);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
        glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LESS);glDepthMask(GL_TRUE);glClearDepth(1);glClearColor(0,0,0,0);glClear(GL_DEPTH_BUFFER_BIT|GL_COLOR_BUFFER_BIT);
        {DrawCalls::Scope scope(std::nullopt,"GI inputs");inputDraw();}
        glDisable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);glDisable(GL_CULL_FACE);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
        gl::FramebufferTexture2D(gl::Framebuffer,0x8D00,GL_TEXTURE_2D,0,0);gl::FramebufferTexture2D(gl::Framebuffer,0x8CE1,GL_TEXTURE_2D,0,0);glDrawBuffer(0x8CE0);glReadBuffer(0x8CE0);gl::BindVertexArray(vao_);
        const auto configure=[&]{shader_->setInt("geometryImage",0);shader_->setInt("radianceImage",1);shader_->setInt("indirectImage",2);shader_->setMatrix4("projection",projection);shader_->setMatrix4("inverseProjection",glm::inverse(projection));shader_->setVector2("fullSize",{width,height});shader_->setVector2("giSize",{w,h});shader_->setFloat("radius",std::clamp(std::isfinite(settings.radius)?settings.radius:12.f,.25f,20.f));shader_->setFloat("strength",std::clamp(std::isfinite(settings.strength)?settings.strength:1.f,0.f,3.f));shader_->setInt("quality",std::clamp(settings.quality,0,2));shader_->setInt("sampleFrame",sampleFrame_);shader_->setBool("orthographic",std::abs(projection[3][3])>.5f);bind(0,textures_[1]);bind(1,textures_[0]);};
        target(textures_[3],w,h);shader_->usePass("Evaluate");configure();draw("GI trace");
        target(textures_[4],w,h);shader_->usePass("Blur");configure();shader_->setVector2("filterDirection",{1,0});shader_->setFloat("filterStep",1.f);bind(2,textures_[3]);draw("GI bilateral blur X");
        target(textures_[3],w,h);shader_->usePass("Blur");configure();shader_->setVector2("filterDirection",{0,1});shader_->setFloat("filterStep",1.f);bind(2,textures_[4]);draw("GI bilateral blur Y");
        target(textures_[4],w,h);shader_->usePass("Blur");configure();shader_->setVector2("filterDirection",{1,0});shader_->setFloat("filterStep",2.f);bind(2,textures_[3]);draw("GI bilateral blur wide");
        target(textures_[3],w,h);shader_->usePass("Blur");configure();shader_->setVector2("filterDirection",{0,1});shader_->setFloat("filterStep",2.f);bind(2,textures_[4]);draw("GI bilateral blur wide Y");
        target(textures_[5],width,height);shader_->usePass("Upsample");configure();bind(2,textures_[3]);draw("GI upsample");
        const int writeHistory=historySlot_,readHistory=1-historySlot_;
        target(textures_[6+writeHistory],width,height);shader_->usePass("Temporal");configure();bind(2,textures_[5]);bind(3,textures_[6+readHistory]);bind(4,textures_[8]);
        shader_->setInt("historyImage",3);shader_->setInt("historyGeometry",4);shader_->setBool("historyValid",historyValid_);shader_->setMatrix4("currentToPrevious",previousView_*glm::inverse(view));shader_->setMatrix4("previousProjection",previousProjection_);shader_->setMatrix4("inversePreviousProjection",glm::inverse(previousProjection_));draw("GI temporal reconstruction");
        // Preserve full-resolution geometry for reprojection without CPU readback.
        target(textures_[1],width,height);bind(4,textures_[8]);glCopyTexSubImage2D(GL_TEXTURE_2D,0,0,0,0,0,width,height);
        output_=textures_[6+writeHistory];historySlot_=readHistory;historyValid_=true;previousView_=view;previousProjection_=projection;previousSettings_=settings;sampleFrame_=(sampleFrame_+1)%1024;
    }
    void bind(Material& material,int width,int height)const {gl::ActiveTexture(gl::Texture0+25);gl::BindSampler(25,0);glBindTexture(GL_TEXTURE_2D,output_);material.set("sceneGiImage",25);material.set("sceneGiViewport",glm::vec2(width,height));material.set("hasSceneGi",true);}
    void invalidateHistory()noexcept{historyValid_=false;sampleFrame_=0;}
private:
    bool historyValid_=false;int historySlot_=0,sampleFrame_=0;GLuint output_=0;
    glm::mat4 previousView_{1},previousProjection_{1};ScreenSpaceGISettings previousSettings_{};
    std::filesystem::path path_;std::unique_ptr<Shader> shader_;GLuint textures_[9]{},framebuffer_=0,vao_=0;int width_=0,height_=0,sampleWidth_=0,sampleHeight_=0;
    static void allocate(GLuint t,int w,int h,GLint format,GLenum channels,GLenum type){glBindTexture(GL_TEXTURE_2D,t);glTexImage2D(GL_TEXTURE_2D,0,format,w,h,0,channels,type,nullptr);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,gl::ClampToEdge);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,gl::ClampToEdge);}
    static void bind(int unit,GLuint t){gl::ActiveTexture(gl::Texture0+unit);gl::BindSampler(unit,0);glBindTexture(GL_TEXTURE_2D,t);}
    void target(GLuint t,int w,int h){gl::FramebufferTexture2D(gl::Framebuffer,0x8CE0,GL_TEXTURE_2D,t,0);check();glViewport(0,0,w,h);}
    static void check(){if(gl::CheckFramebufferStatus(gl::Framebuffer)!=0x8CD5)throw std::runtime_error("Screen-space GI framebuffer is incomplete");}
    static void draw(const char* label){DrawCalls::Scope scope(std::nullopt,label,{},"Fullscreen");glDrawArrays(GL_TRIANGLES,0,3);}
    struct State {
        GLint draw,read,readBuffer,viewport[4],active,program,vao,depthFunc,front,polygon[2],textures[5],samplers[5];GLboolean depth,write,blend,cull,scissor,stencil,srgb,color[4];GLdouble clear;GLfloat clearColor[4];
        State():depth(glIsEnabled(GL_DEPTH_TEST)),blend(glIsEnabled(GL_BLEND)),cull(glIsEnabled(GL_CULL_FACE)),scissor(glIsEnabled(GL_SCISSOR_TEST)),stencil(glIsEnabled(GL_STENCIL_TEST)),srgb(glIsEnabled(0x8DB9)){
            glGetIntegerv(0x8CA6,&draw);glGetIntegerv(0x8CAA,&read);glGetIntegerv(GL_READ_BUFFER,&readBuffer);glGetIntegerv(GL_VIEWPORT,viewport);glGetIntegerv(0x84E0,&active);glGetIntegerv(gl::CurrentProgram,&program);glGetIntegerv(0x85B5,&vao);glGetIntegerv(GL_DEPTH_FUNC,&depthFunc);glGetIntegerv(GL_FRONT_FACE,&front);glGetIntegerv(GL_POLYGON_MODE,polygon);glGetBooleanv(GL_DEPTH_WRITEMASK,&write);glGetBooleanv(GL_COLOR_WRITEMASK,color);glGetDoublev(GL_DEPTH_CLEAR_VALUE,&clear);glGetFloatv(GL_COLOR_CLEAR_VALUE,clearColor);
            for(int i=0;i<5;++i){gl::ActiveTexture(gl::Texture0+i);glGetIntegerv(GL_TEXTURE_BINDING_2D,&textures[i]);glGetIntegerv(0x8919,&samplers[i]);}gl::ActiveTexture(active);
        }
        ~State(){gl::BindFramebuffer(0x8CA9,draw);gl::BindFramebuffer(0x8CA8,read);glReadBuffer(readBuffer);glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);gl::UseProgram(program);gl::BindVertexArray(vao);for(int i=0;i<5;++i){bind(i,textures[i]);gl::BindSampler(i,samplers[i]);}gl::ActiveTexture(active);restore(GL_DEPTH_TEST,depth);restore(GL_BLEND,blend);restore(GL_CULL_FACE,cull);restore(GL_SCISSOR_TEST,scissor);restore(GL_STENCIL_TEST,stencil);restore(0x8DB9,srgb);glDepthFunc(depthFunc);glDepthMask(write);glFrontFace(front);glPolygonMode(GL_FRONT_AND_BACK,polygon[0]);glColorMask(color[0],color[1],color[2],color[3]);glClearDepth(clear);glClearColor(clearColor[0],clearColor[1],clearColor[2],clearColor[3]);}
        static void restore(GLenum cap,bool on){if(on)glEnable(cap);else glDisable(cap);}
    };
};
}
