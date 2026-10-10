#pragma once
#include "Rendering/OpenGL.h"
#include <glm/gtc/matrix_transform.hpp>
#include <array>
#include <algorithm>
#include <cmath>
namespace engine {
// Point lights use six cube faces in one depth-array sampler; spots use one.
// Allocate only the active faces and cache their contents in SceneRenderer.
class PunctualShadowMap final {
public:
    static constexpr int resolution=1024;
    PunctualShadowMap()=default;
    ~PunctualShadowMap(){glDeleteTextures(1,&depth_);gl::DeleteFramebuffers(1,&framebuffer_);}
    PunctualShadowMap(const PunctualShadowMap&)=delete;
    PunctualShadowMap& operator=(const PunctualShadowMap&)=delete;
    bool resize(int layers){
        if(layers<=layers_)return false;
        GLint active=0,texture=0;glGetIntegerv(0x84E0,&active);gl::ActiveTexture(gl::Texture0+31);glGetIntegerv(0x8C1D,&texture);
        if(!depth_)glGenTextures(1,&depth_);glBindTexture(0x8C1A,depth_);
        gl::TexImage3D(0x8C1A,0,gl::DepthComponent24,resolution,resolution,layers,0,GL_DEPTH_COMPONENT,GL_FLOAT,nullptr);
        glTexParameteri(0x8C1A,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(0x8C1A,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        glTexParameteri(0x8C1A,GL_TEXTURE_WRAP_S,gl::ClampToEdge);glTexParameteri(0x8C1A,GL_TEXTURE_WRAP_T,gl::ClampToEdge);
        glBindTexture(0x8C1A,texture);gl::ActiveTexture(active);
        if(!framebuffer_)gl::GenFramebuffers(1,&framebuffer_);layers_=layers;return true;
    }
    GLuint textureId()const{return depth_;}
    void bindTexture()const{GLint active=0;glGetIntegerv(0x84E0,&active);gl::ActiveTexture(gl::Texture0+31);glBindTexture(0x8C1A,depth_);gl::BindSampler(31,0);gl::ActiveTexture(active);}
    class Scope final {
    public:
        Scope(const PunctualShadowMap& target,int layer){
            glGetIntegerv(0x8CA6,&draw_);glGetIntegerv(0x8CAA,&read_);glGetIntegerv(GL_VIEWPORT,viewport_);
            glGetIntegerv(GL_DEPTH_FUNC,&depthFunc_);glGetIntegerv(GL_FRONT_FACE,&front_);glGetIntegerv(GL_CULL_FACE_MODE,&cullMode_);
            glGetBooleanv(GL_DEPTH_WRITEMASK,&write_);glGetDoublev(GL_DEPTH_CLEAR_VALUE,&clear_);
            depth_=glIsEnabled(GL_DEPTH_TEST);cull_=glIsEnabled(GL_CULL_FACE);scissor_=glIsEnabled(GL_SCISSOR_TEST);blend_=glIsEnabled(GL_BLEND);offset_=glIsEnabled(GL_POLYGON_OFFSET_FILL);
            glGetFloatv(GL_POLYGON_OFFSET_FACTOR,&factor_);glGetFloatv(GL_POLYGON_OFFSET_UNITS,&units_);
            gl::BindFramebuffer(gl::Framebuffer,target.framebuffer_);gl::FramebufferTextureLayer(gl::Framebuffer,gl::DepthAttachment,target.depth_,0,layer);
            glDrawBuffer(GL_NONE);glReadBuffer(GL_NONE);
            if(gl::CheckFramebufferStatus(gl::Framebuffer)!=gl::FramebufferComplete){gl::BindFramebuffer(0x8CA9,draw_);gl::BindFramebuffer(0x8CA8,read_);throw std::runtime_error("Punctual shadow framebuffer incomplete");}
            glViewport(0,0,resolution,resolution);glDisable(GL_SCISSOR_TEST);glDisable(GL_BLEND);glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LESS);glDepthMask(GL_TRUE);
            glEnable(GL_POLYGON_OFFSET_FILL);glPolygonOffset(2,4);glClearDepth(1);glClear(GL_DEPTH_BUFFER_BIT);
        }
        ~Scope(){gl::BindFramebuffer(0x8CA9,draw_);gl::BindFramebuffer(0x8CA8,read_);glViewport(viewport_[0],viewport_[1],viewport_[2],viewport_[3]);
            restore(GL_DEPTH_TEST,depth_);restore(GL_CULL_FACE,cull_);restore(GL_SCISSOR_TEST,scissor_);restore(GL_BLEND,blend_);restore(GL_POLYGON_OFFSET_FILL,offset_);
            glDepthFunc(depthFunc_);glDepthMask(write_);glFrontFace(front_);glCullFace(cullMode_);glClearDepth(clear_);glPolygonOffset(factor_,units_);}
        Scope(const Scope&)=delete;Scope& operator=(const Scope&)=delete;
    private:
        static void restore(GLenum state,bool value){if(value)glEnable(state);else glDisable(state);}
        GLint draw_=0,read_=0,viewport_[4]{},depthFunc_=GL_LESS,front_=GL_CCW,cullMode_=GL_BACK;GLboolean write_=true;
        bool depth_=false,cull_=false,scissor_=false,blend_=false,offset_=false;GLdouble clear_=1;GLfloat factor_=0,units_=0;
    };
    Scope bind(int layer)const{return Scope(*this,layer);}
    static glm::mat4 pointMatrix(glm::vec3 position,int face,float nearPlane,float farPlane){
        static const std::array<glm::vec3,6> directions{{{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}}};
        static const std::array<glm::vec3,6> up{{{0,-1,0},{0,-1,0},{0,0,1},{0,0,-1},{0,-1,0},{0,-1,0}}};
        return glm::perspectiveRH_NO(glm::radians(90.f),1.f,nearPlane,farPlane)*glm::lookAtRH(position,position+directions[face],up[face]);
    }
    static glm::mat4 spotMatrix(glm::vec3 position,glm::vec3 direction,float outerCos,float nearPlane,float farPlane){
        const auto up=std::abs(direction.y)>.99f?glm::vec3{0,0,1}:glm::vec3{0,1,0};
        return glm::perspectiveRH_NO(2*std::acos(std::clamp(outerCos,.001f,.99999f)),1.f,nearPlane,farPlane)*glm::lookAtRH(position,position+direction,up);
    }
private:
    GLuint depth_=0,framebuffer_=0;int layers_=0;
};
} // namespace engine
