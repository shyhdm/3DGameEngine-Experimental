#pragma once
#include "Rendering/OpenGL.h"
#include <utility>

namespace engine {
// Depth-only framebuffer for PASS_SHADOW. The scope restores framebuffer and viewport.
class ShadowMap final {
public:
    explicit ShadowMap(int size=4096) : size_(size) {
        gl::requireContext();
        GLint maxSize=0; glGetIntegerv(GL_MAX_TEXTURE_SIZE,&maxSize);
        if (size<=0 || size>maxSize) throw std::invalid_argument("Invalid shadow map size.");
        GLint texture=0,framebuffer=0,readFramebuffer=0;
        glGetIntegerv(GL_TEXTURE_BINDING_2D,&texture); glGetIntegerv(gl::FramebufferBinding,&framebuffer); glGetIntegerv(0x8CAA,&readFramebuffer);
        glGenTextures(1,&depth_); glBindTexture(GL_TEXTURE_2D,depth_);
        glTexImage2D(GL_TEXTURE_2D,0,gl::DepthComponent24,size,size,0,GL_DEPTH_COMPONENT,GL_FLOAT,nullptr);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,0x812D);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,0x812D);
        const GLfloat border[4]={1,1,1,1};
        glTexParameterfv(GL_TEXTURE_2D,GL_TEXTURE_BORDER_COLOR,border);
        gl::GenFramebuffers(1,&framebuffer_); gl::BindFramebuffer(gl::Framebuffer,framebuffer_);
        gl::FramebufferTexture2D(gl::Framebuffer,gl::DepthAttachment,GL_TEXTURE_2D,depth_,0);
        glDrawBuffer(GL_NONE); glReadBuffer(GL_NONE);
        const auto status=gl::CheckFramebufferStatus(gl::Framebuffer);
        gl::BindFramebuffer(0x8CA9,static_cast<GLuint>(framebuffer));
        gl::BindFramebuffer(0x8CA8,static_cast<GLuint>(readFramebuffer));
        glBindTexture(GL_TEXTURE_2D,static_cast<GLuint>(texture));
        if (status!=gl::FramebufferComplete) {
            release(); throw std::runtime_error("Shadow framebuffer is incomplete.");
        }
    }
    ~ShadowMap() { release(); }
    ShadowMap(const ShadowMap&)=delete;
    ShadowMap& operator=(const ShadowMap&)=delete;
    ShadowMap(ShadowMap&& other) noexcept { swap(other); }
    ShadowMap& operator=(ShadowMap&& other) noexcept { if (this!=&other) { release(); swap(other); } return *this; }
    class Scope final {
    public:
        explicit Scope(const ShadowMap& target) {
            gl::requireContext();
            if (!target.framebuffer_) throw std::logic_error("Shadow target has been moved.");
            glGetIntegerv(gl::FramebufferBinding,&previous_); glGetIntegerv(0x8CAA,&previousRead_); glGetIntegerv(GL_VIEWPORT,viewport_);
            gl::BindFramebuffer(gl::Framebuffer,target.framebuffer_); glViewport(0,0,target.size_,target.size_);
            glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LESS); glDepthMask(GL_TRUE);
            offsetEnabled_=glIsEnabled(GL_POLYGON_OFFSET_FILL)!=0;
            glGetFloatv(GL_POLYGON_OFFSET_FACTOR,&offsetFactor_);
            glGetFloatv(GL_POLYGON_OFFSET_UNITS,&offsetUnits_);
            glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(2.0f,4.0f);
            glClearDepth(1.0); glClear(GL_DEPTH_BUFFER_BIT);
        }
        ~Scope() {
            gl::BindFramebuffer(0x8CA9,static_cast<GLuint>(previous_));
            gl::BindFramebuffer(0x8CA8,static_cast<GLuint>(previousRead_));
            glViewport(viewport_[0],viewport_[1],viewport_[2],viewport_[3]);
            glPolygonOffset(offsetFactor_,offsetUnits_);
            if (offsetEnabled_) glEnable(GL_POLYGON_OFFSET_FILL); else glDisable(GL_POLYGON_OFFSET_FILL);
        }
        Scope(const Scope&)=delete;
        Scope& operator=(const Scope&)=delete;
    private:
        GLint previous_=0,previousRead_=0,viewport_[4]{};
        bool offsetEnabled_=false;
        GLfloat offsetFactor_=0,offsetUnits_=0;
    };
    [[nodiscard]] Scope bind() const { return Scope(*this); }
    void bindTexture(unsigned int unit) const {
        gl::requireContext();
        if (!depth_) throw std::logic_error("Shadow target has been moved.");
        GLint limit=0; glGetIntegerv(gl::MaxTextureUnits,&limit);
        if (unit>=static_cast<unsigned int>(limit)) throw std::out_of_range("Invalid shadow texture unit.");
        gl::ActiveTexture(gl::Texture0+unit); glBindTexture(GL_TEXTURE_2D,depth_);
    }
    void copyDepthFrom(const ShadowMap& source) const {
        if(size_!=source.size_)throw std::invalid_argument("Shadow map sizes differ.");
        GLint draw=0,read=0;glGetIntegerv(0x8CA6,&draw);glGetIntegerv(0x8CAA,&read);
        const auto scissor=glIsEnabled(GL_SCISSOR_TEST);glDisable(GL_SCISSOR_TEST);
        gl::BindFramebuffer(0x8CA8,source.framebuffer_);gl::BindFramebuffer(0x8CA9,framebuffer_);
        gl::BlitFramebuffer(0,0,size_,size_,0,0,size_,size_,GL_DEPTH_BUFFER_BIT,GL_NEAREST);
        gl::BindFramebuffer(0x8CA9,draw);gl::BindFramebuffer(0x8CA8,read);
        if(scissor)glEnable(GL_SCISSOR_TEST);
    }
    [[nodiscard]] int resolution() const noexcept { return size_; }
    [[nodiscard]] GLuint textureId() const noexcept { return depth_; }
private:
    int size_=0;
    GLuint framebuffer_=0,depth_=0;
    void release() noexcept {
        if (framebuffer_) gl::DeleteFramebuffers(1,&framebuffer_);
        if (depth_) glDeleteTextures(1,&depth_);
        framebuffer_=depth_=0; size_=0;
    }
    void swap(ShadowMap& other) noexcept {
        std::swap(size_,other.size_); std::swap(framebuffer_,other.framebuffer_); std::swap(depth_,other.depth_);
    }
};
} // namespace engine
