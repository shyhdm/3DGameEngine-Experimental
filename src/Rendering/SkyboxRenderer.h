#pragma once
#include "Rendering/Shader.h"
#include "Diagnostics/DrawCalls.h"
#include <memory>

namespace engine {
// Procedural sky ported from Opengl_Physx; rebake only when the sun moves.
class SkyboxRenderer final {
public:
    explicit SkyboxRenderer(std::filesystem::path shader):shaderPath_(std::move(shader)) {}
    ~SkyboxRenderer(){if(texture_)glDeleteTextures(1,&texture_);if(framebuffer_)gl::DeleteFramebuffers(1,&framebuffer_);if(vao_)gl::DeleteVertexArrays(1,&vao_);}
    SkyboxRenderer(const SkyboxRenderer&)=delete;
    void draw(const glm::mat4& projection,const glm::mat4& view,glm::vec3 sunDirection,bool hdr=false) {
        State saved;
        prepare(sunDirection);
        setup();glEnable(0x884F);
        shader_->usePass("Sky");shader_->setBool("hdrOutput",hdr);shader_->setMatrix4("inverseProjection",glm::inverse(projection));shader_->setMatrix4("inverseView",glm::inverse(view));
        gl::ActiveTexture(gl::Texture0);gl::BindSampler(0,0);glBindTexture(0x8513,texture_);shader_->setInt("environmentMap",0);
        gl::BindVertexArray(vao_);
        DrawCalls::Scope scope(DrawCalls::Stage::Scene,"Skybox","Skybox","Fullscreen");glDrawArrays(GL_TRIANGLES,0,3);
    }
    GLuint texture(glm::vec3 sun){prepare(sun);return texture_;}
    std::uint64_t revision()const{return revision_;}
private:
    std::uint64_t revision_=0;
    static constexpr int size=256;
    std::filesystem::path shaderPath_;std::unique_ptr<Shader> shader_;GLuint texture_=0,framebuffer_=0,vao_=0;bool ready_=false;glm::vec3 sun_{};
    static void setup(){glDisable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);glDisable(GL_BLEND);glDisable(GL_CULL_FACE);glDisable(GL_SCISSOR_TEST);glDisable(0x8DB9);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);glPolygonMode(GL_FRONT_AND_BACK,GL_FILL);}
    void prepare(glm::vec3 sun) {
        if(ready_&&sun==sun_)return;
        State saved;
        if(!shader_) {
            auto shader=std::make_unique<Shader>(shaderPath_,std::initializer_list<std::string>{"Bake","Sky"});
            glGenTextures(1,&texture_);gl::GenFramebuffers(1,&framebuffer_);gl::GenVertexArrays(1,&vao_);
            gl::ActiveTexture(gl::Texture0);gl::BindSampler(0,0);glBindTexture(0x8513,texture_);
            for(int face=0;face<6;++face)glTexImage2D(0x8515+face,0,0x881A,size,size,0,GL_RGBA,GL_FLOAT,nullptr);
            glTexParameteri(0x8513,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(0x8513,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
            for(auto axis:{GL_TEXTURE_WRAP_S,GL_TEXTURE_WRAP_T,0x8072})glTexParameteri(0x8513,axis,gl::ClampToEdge);
            shader_=std::move(shader);
        }
        setup();gl::BindFramebuffer(gl::Framebuffer,framebuffer_);glViewport(0,0,size,size);gl::BindVertexArray(vao_);
        shader_->usePass("Bake");shader_->setVector3("sunDirection",sun);
        for(int face=0;face<6;++face) {
            gl::FramebufferTexture2D(gl::Framebuffer,0x8CE0,0x8515+face,texture_,0);glDrawBuffer(0x8CE0);
            if(gl::CheckFramebufferStatus(gl::Framebuffer)!=0x8CD5)throw std::runtime_error("Sky framebuffer is incomplete.");
            shader_->setInt("face",face);
            DrawCalls::Scope scope(DrawCalls::Stage::Scene,"SkyBake","Skybox","CubemapFace");glDrawArrays(GL_TRIANGLES,0,3);
        }
        // Preintegrate source footprints for deterministic diffuse convolution.
        gl::ActiveTexture(gl::Texture0);glBindTexture(0x8513,texture_);gl::GenerateMipmap(0x8513);glTexParameteri(0x8513,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
        sun_=sun;ready_=true;++revision_;
    }
    struct State {
        GLint draw,read,active,cube,sampler,program,vao,viewport[4],polygon[2];GLboolean depth,write,cull,blend,scissor,srgb,seamless,colors[4];
        State():depth(glIsEnabled(GL_DEPTH_TEST)),cull(glIsEnabled(GL_CULL_FACE)),blend(glIsEnabled(GL_BLEND)),scissor(glIsEnabled(GL_SCISSOR_TEST)),srgb(glIsEnabled(0x8DB9)),seamless(glIsEnabled(0x884F)) {
            glGetIntegerv(0x8CA6,&draw);glGetIntegerv(0x8CAA,&read);glGetIntegerv(0x84E0,&active);glGetIntegerv(gl::CurrentProgram,&program);glGetIntegerv(0x85B5,&vao);glGetIntegerv(GL_VIEWPORT,viewport);glGetIntegerv(GL_POLYGON_MODE,polygon);glGetBooleanv(GL_DEPTH_WRITEMASK,&write);glGetBooleanv(GL_COLOR_WRITEMASK,colors);
            gl::ActiveTexture(gl::Texture0);glGetIntegerv(0x8514,&cube);glGetIntegerv(0x8919,&sampler);gl::ActiveTexture(active);
        }
        ~State(){gl::BindFramebuffer(0x8CA9,draw);gl::BindFramebuffer(0x8CA8,read);gl::UseProgram(program);gl::BindVertexArray(vao);gl::ActiveTexture(gl::Texture0);glBindTexture(0x8513,cube);gl::BindSampler(0,sampler);gl::ActiveTexture(active);glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);glPolygonMode(GL_FRONT_AND_BACK,polygon[0]);glDepthMask(write);glColorMask(colors[0],colors[1],colors[2],colors[3]);restore(GL_DEPTH_TEST,depth);restore(GL_CULL_FACE,cull);restore(GL_BLEND,blend);restore(GL_SCISSOR_TEST,scissor);restore(0x8DB9,srgb);restore(0x884F,seamless);}
        static void restore(GLenum flag,GLboolean value){if(value)glEnable(flag);else glDisable(flag);}
    };
};
}
