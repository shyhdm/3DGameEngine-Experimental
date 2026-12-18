#pragma once
#include "Rendering/Material.h"

namespace engine {
// Copies the completed background before refractive draws; no framebuffer feedback sampling.
class TransmissionBuffer final {
public:
    ~TransmissionBuffer(){glDeleteTextures(2,textures_.data());}
    TransmissionBuffer()=default;
    TransmissionBuffer(const TransmissionBuffer&)=delete;
    TransmissionBuffer& operator=(const TransmissionBuffer&)=delete;
    void capture(Material& material,const glm::mat4& viewProjection,int width,int height,bool mipmaps=true) {
        GLint active=0,read=0,draw=0,readBuffer=0;glGetIntegerv(0x84E0,&active);glGetIntegerv(0x8CAA,&read);glGetIntegerv(0x8CA6,&draw);glGetIntegerv(GL_READ_BUFFER,&readBuffer);
        struct Restore {GLint active,read,readBuffer;~Restore(){gl::BindFramebuffer(0x8CA8,read);glReadBuffer(readBuffer);gl::ActiveTexture(active);}} restore{active,read,readBuffer};
        gl::BindFramebuffer(0x8CA8,draw);glReadBuffer(draw?0x8CE0:GL_BACK);
        if(!textures_[0])glGenTextures(2,textures_.data());
        for(int index=0;index<2;++index) {
            gl::ActiveTexture(gl::Texture0+25+index);glBindTexture(GL_TEXTURE_2D,textures_[index]);gl::BindSampler(25+index,0);
            if(width!=width_||height!=height_){glTexImage2D(GL_TEXTURE_2D,0,index?gl::DepthComponent24:0x881A,width,height,0,index?GL_DEPTH_COMPONENT:GL_RGBA,index?GL_UNSIGNED_INT:GL_FLOAT,nullptr);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,index?GL_NEAREST:GL_LINEAR_MIPMAP_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,index?GL_NEAREST:GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,gl::ClampToEdge);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,gl::ClampToEdge);}
            glCopyTexSubImage2D(GL_TEXTURE_2D,0,0,0,0,0,width,height);if(!index){glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,mipmaps?GL_LINEAR_MIPMAP_LINEAR:GL_LINEAR);if(mipmaps)gl::GenerateMipmap(GL_TEXTURE_2D);}
        }
        width_=width;height_=height;material.set("sceneColor",25);material.set("sceneDepth",26);material.set("hasSceneColor",true);material.set("transmissionViewProjection",viewProjection);material.set("transmissionViewport",glm::vec2(width,height));
    }
private:
    std::array<GLuint,2> textures_{};int width_=0,height_=0;
};
class TransparentState final {
public:
    TransparentState(){enabled_=glIsEnabled(GL_BLEND);glGetBooleanv(GL_DEPTH_WRITEMASK,&depthWrite_);glGetIntegerv(0x80C9,&srcRgb_);glGetIntegerv(0x80C8,&dstRgb_);glGetIntegerv(0x80CB,&srcAlpha_);glGetIntegerv(0x80CA,&dstAlpha_);}
    ~TransparentState(){if(enabled_)glEnable(GL_BLEND);else glDisable(GL_BLEND);glDepthMask(depthWrite_);gl::BlendFuncSeparate(srcRgb_,dstRgb_,srcAlpha_,dstAlpha_);}
    void apply(const MaterialSettings& material){glDepthMask(GL_FALSE);if(material.alphaMode==2){glEnable(GL_BLEND);gl::BlendFuncSeparate(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA,GL_ONE,GL_ONE_MINUS_SRC_ALPHA);}else glDisable(GL_BLEND);}
private:
    GLboolean enabled_=GL_FALSE,depthWrite_=GL_TRUE;GLint srcRgb_=GL_ONE,dstRgb_=GL_ZERO,srcAlpha_=GL_ONE,dstAlpha_=GL_ZERO;
};
}
