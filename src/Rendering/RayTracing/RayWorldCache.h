#pragma once
#include "Rendering/Graphics/RenderCommon.h"
#include "Rendering/Shader.h"
#include <memory>
namespace engine {
// Fixed-size world-position cache. Independent of the viewport and guide banks.
// The software backend stores denoised GI; Vulkan integrates fresh probe rays.
class RayWorldCache final {
public:
 ~RayWorldCache(){glDeleteTextures(1,&texture_);gl::DeleteFramebuffers(1,&framebuffer_);}
 GLuint texture()const{return texture_;}
 void prepare(const std::filesystem::path& path){
  if(texture_)return;
  shader_=std::make_unique<Shader>(path/"RayTracing"/"GI"/"RayWorldCache.glsl");
  glGenTextures(1,&texture_);gl::GenFramebuffers(1,&framebuffer_);
  gl::ActiveTexture(gl::Texture0+6);glBindTexture(0x8C1A,texture_);
  std::vector<glm::vec4> empty(256*256*5,glm::vec4(0));
  gl::TexImage3D(0x8C1A,0,0x8814,256,256,5,0,GL_RGBA,GL_FLOAT,empty.data());
  glTexParameteri(0x8C1A,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(0x8C1A,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
 }
 void update(GLuint surfaces,int width,int height,int bank,bool soft,int frame,float epoch,GLuint vao){
  gl::BindFramebuffer(gl::Framebuffer,framebuffer_);
  GLenum outputs[]={0x8CE0,0x8CE1,0x8CE2,0x8CE3,0x8CE4};for(int i=0;i<5;++i)gl::FramebufferTextureLayer(gl::Framebuffer,outputs[i],texture_,0,i);
  gl::DrawBuffers(5,outputs);if(gl::CheckFramebufferStatus(gl::Framebuffer)!=gl::FramebufferComplete)throw std::runtime_error("World GI cache framebuffer incomplete");
  glViewport(0,0,256,256);glDisable(GL_DEPTH_TEST);glDisable(GL_CULL_FACE);glDisable(GL_BLEND);glDisable(GL_SCISSOR_TEST);
  shader_->use();shader_->setInt("surfaces",5);shader_->setVector2("viewport",{width,height});shader_->setInt("guideBank",bank);shader_->setInt("baseLayer",soft?15:13);shader_->setInt("frameIndex",frame);shader_->setFloat("cacheEpoch",epoch);
  gl::ActiveTexture(gl::Texture0+5);glBindTexture(0x8C1A,surfaces);gl::BindSampler(5,0);gl::BindVertexArray(vao);
  ScreenProbeLayout layout(width,height,soft);glDrawArrays(GL_POINTS,0,layout.columns*layout.rows);
 }
private:
 GLuint texture_=0,framebuffer_=0;
 std::unique_ptr<Shader> shader_;
};
}
