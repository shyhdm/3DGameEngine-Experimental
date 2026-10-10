#pragma once
#include "Rendering/Shader.h"
#include "Diagnostics/DrawCalls.h"
#include <memory>
namespace engine {
class SubsurfaceEffect final {
public:
 explicit SubsurfaceEffect(std::filesystem::path path):path_(std::move(path)){}
 ~SubsurfaceEffect(){glDeleteTextures(4,textures_);if(framebuffer_)gl::DeleteFramebuffers(1,&framebuffer_);if(vao_)gl::DeleteVertexArrays(1,&vao_);}
 SubsurfaceEffect(const SubsurfaceEffect&)=delete;
 template<class Draw> void apply(int width,int height,const glm::mat4& projection,float exposure,Draw&& draw){apply(width,height,projection,exposure,false,std::forward<Draw>(draw));}
 template<class Draw> void apply(int width,int height,const glm::mat4& projection,float exposure,bool hdr,Draw&& draw) {
  State saved;
  if(!shader_){shader_=std::make_unique<Shader>(path_,std::initializer_list<std::string>{"Blur","Composite"});glGenTextures(4,textures_);gl::GenFramebuffers(1,&framebuffer_);gl::GenVertexArrays(1,&vao_);}
  gl::ActiveTexture(gl::Texture0);gl::BindSampler(0,0);
  if(width!=width_||height!=height_||hdr!=hdr_){for(int i=0;i<4;++i){glBindTexture(GL_TEXTURE_2D,textures_[i]);glTexImage2D(GL_TEXTURE_2D,0,i==1?gl::DepthComponent24:i==0&&!hdr?GL_RGBA:0x881A,width,height,0,i==1?GL_DEPTH_COMPONENT:GL_RGBA,i==1?GL_UNSIGNED_INT:GL_FLOAT,nullptr);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,gl::ClampToEdge);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,gl::ClampToEdge);}width_=width;height_=height;hdr_=hdr;}
  gl::BindFramebuffer(0x8CA8,saved.draw);glReadBuffer(saved.draw?0x8CE0:GL_BACK);
  for(int i=0;i<2;++i){glBindTexture(GL_TEXTURE_2D,textures_[i]);glCopyTexSubImage2D(GL_TEXTURE_2D,0,0,0,saved.viewport[0],saved.viewport[1],width,height);}
  gl::BindFramebuffer(gl::Framebuffer,framebuffer_);attach(textures_[2],textures_[1]);
  glViewport(0,0,width,height);glDisable(GL_SCISSOR_TEST);glDisable(GL_BLEND);glDisable(0x8DB9);glPolygonMode(GL_FRONT_AND_BACK,GL_FILL);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);glClearColor(0,0,0,0);glClear(GL_COLOR_BUFFER_BIT);
  glEnable(GL_DEPTH_TEST);glDepthFunc(GL_EQUAL);glDepthMask(GL_FALSE);
  {DrawCalls::Scope scope(std::nullopt,"Scatter");draw();}
  glDisable(GL_DEPTH_TEST);glDisable(GL_CULL_FACE);attach(textures_[3],0);
  shader_->usePass("Blur");configure(projection,exposure);shader_->setBool("hdrOutput",hdr);bind(0,textures_[2]);bind(1,textures_[1]);bind(2,textures_[0]);bind(3,textures_[2]);
  gl::BindVertexArray(vao_);{DrawCalls::Scope scope(std::nullopt,"ScatterBlur",{},"Fullscreen");glDrawArrays(GL_TRIANGLES,0,3);}
  gl::BindFramebuffer(0x8CA9,saved.draw);glViewport(saved.viewport[0],saved.viewport[1],width,height);
  shader_->usePass("Composite");configure(projection,exposure);shader_->setBool("hdrOutput",hdr);bind(0,textures_[3]);bind(1,textures_[1]);bind(2,textures_[0]);bind(3,textures_[2]);
  {DrawCalls::Scope scope(std::nullopt,"ScatterComposite",{},"Fullscreen");glDrawArrays(GL_TRIANGLES,0,3);}
 }
private:
 std::filesystem::path path_;std::unique_ptr<Shader> shader_;GLuint textures_[4]{},framebuffer_=0,vao_=0;int width_=0,height_=0;bool hdr_=false;
 static void bind(int unit,GLuint texture){gl::ActiveTexture(gl::Texture0+unit);gl::BindSampler(unit,0);glBindTexture(GL_TEXTURE_2D,texture);}
 void attach(GLuint color,GLuint depth){gl::FramebufferTexture2D(gl::Framebuffer,0x8CE0,GL_TEXTURE_2D,color,0);gl::FramebufferTexture2D(gl::Framebuffer,0x8D00,GL_TEXTURE_2D,depth,0);glDrawBuffer(0x8CE0);glReadBuffer(0x8CE0);if(gl::CheckFramebufferStatus(gl::Framebuffer)!=0x8CD5)throw std::runtime_error("Subsurface framebuffer is incomplete.");}
 void configure(const glm::mat4& p,float exposure){shader_->setInt("scatterImage",0);shader_->setInt("depthImage",1);shader_->setInt("sceneImage",2);shader_->setInt("originalScatter",3);shader_->setVector2("viewport",glm::vec2(width_,height_));shader_->setVector2("depthParameters",glm::vec2(p[2][2],p[3][2]));shader_->setFloat("projectionScale",std::abs(p[1][1]));shader_->setFloat("exposureEV",exposure);}
 struct State {
  GLint draw,read,readBuffer,viewport[4],active,program,vao,depthFunc,frontFace,polygon[2],textures[4],samplers[4];GLboolean depth,blend,cull,scissor,srgb,depthWrite,colorWrite[4];GLfloat clear[4];
  State():depth(glIsEnabled(GL_DEPTH_TEST)),blend(glIsEnabled(GL_BLEND)),cull(glIsEnabled(GL_CULL_FACE)),scissor(glIsEnabled(GL_SCISSOR_TEST)),srgb(glIsEnabled(0x8DB9)){
   glGetIntegerv(0x8CA6,&draw);glGetIntegerv(0x8CAA,&read);glGetIntegerv(GL_READ_BUFFER,&readBuffer);glGetIntegerv(GL_VIEWPORT,viewport);glGetIntegerv(0x84E0,&active);glGetIntegerv(gl::CurrentProgram,&program);glGetIntegerv(0x85B5,&vao);glGetIntegerv(GL_DEPTH_FUNC,&depthFunc);glGetIntegerv(GL_FRONT_FACE,&frontFace);glGetIntegerv(GL_POLYGON_MODE,polygon);glGetBooleanv(GL_DEPTH_WRITEMASK,&depthWrite);glGetBooleanv(GL_COLOR_WRITEMASK,colorWrite);glGetFloatv(GL_COLOR_CLEAR_VALUE,clear);
   for(int i=0;i<4;++i){gl::ActiveTexture(gl::Texture0+i);glGetIntegerv(GL_TEXTURE_BINDING_2D,&textures[i]);glGetIntegerv(0x8919,&samplers[i]);}gl::ActiveTexture(active);
  }
  ~State(){gl::BindFramebuffer(0x8CA9,draw);gl::BindFramebuffer(0x8CA8,read);glReadBuffer(readBuffer);glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);gl::UseProgram(program);gl::BindVertexArray(vao);for(int i=0;i<4;++i){bind(i,textures[i]);gl::BindSampler(i,samplers[i]);}gl::ActiveTexture(active);restore(GL_DEPTH_TEST,depth);restore(GL_BLEND,blend);restore(GL_CULL_FACE,cull);restore(GL_SCISSOR_TEST,scissor);restore(0x8DB9,srgb);glDepthFunc(depthFunc);glDepthMask(depthWrite);glFrontFace(frontFace);glPolygonMode(GL_FRONT_AND_BACK,polygon[0]);glColorMask(colorWrite[0],colorWrite[1],colorWrite[2],colorWrite[3]);glClearColor(clear[0],clear[1],clear[2],clear[3]);}
  static void restore(GLenum flag,GLboolean value){if(value)glEnable(flag);else glDisable(flag);}
 };
};
}
