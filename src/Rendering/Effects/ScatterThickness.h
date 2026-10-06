#pragma once
#include "Rendering/Material.h"
#include "Diagnostics/DrawCalls.h"
namespace engine {
class ScatterThickness final {
public:
 ~ScatterThickness(){if(texture_)glDeleteTextures(1,&texture_);if(framebuffer_)gl::DeleteFramebuffers(1,&framebuffer_);}
 ScatterThickness()=default;ScatterThickness(const ScatterThickness&)=delete;
 template<class Draw> void capture(Material& material,int width,int height,const glm::mat4& vp,float extent,Draw&& draw) {
  {State state;
   if(!texture_){glGenTextures(1,&texture_);gl::GenFramebuffers(1,&framebuffer_);}
   gl::ActiveTexture(gl::Texture0+30);gl::BindSampler(30,0);glBindTexture(GL_TEXTURE_2D,texture_);
   if(width!=width_||height!=height_){glTexImage2D(GL_TEXTURE_2D,0,0x8CAC,width,height,0,GL_DEPTH_COMPONENT,GL_FLOAT,nullptr);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,gl::ClampToEdge);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,gl::ClampToEdge);width_=width;height_=height;}
   gl::BindFramebuffer(gl::Framebuffer,framebuffer_);gl::FramebufferTexture2D(gl::Framebuffer,gl::DepthAttachment,GL_TEXTURE_2D,texture_,0);glDrawBuffer(GL_NONE);glReadBuffer(GL_NONE);if(gl::CheckFramebufferStatus(gl::Framebuffer)!=gl::FramebufferComplete)throw std::runtime_error("Scatter thickness framebuffer is incomplete.");
   glViewport(0,0,width,height);glDisable(GL_SCISSOR_TEST);glDisable(GL_BLEND);glDisable(GL_POLYGON_OFFSET_FILL);glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LESS);glDepthMask(GL_TRUE);glEnable(GL_CULL_FACE);glCullFace(GL_FRONT);glPolygonMode(GL_FRONT_AND_BACK,GL_FILL);glClearDepth(1);glClear(GL_DEPTH_BUFFER_BIT);
   material.set("hasScatterDepth",false);DrawCalls::Scope scope(std::nullopt,"ScatterDepth");draw();
  }
  GLint active=0;glGetIntegerv(0x84E0,&active);gl::ActiveTexture(gl::Texture0+30);gl::BindSampler(30,0);glBindTexture(GL_TEXTURE_2D,texture_);gl::ActiveTexture(active);
  material.set("hasScatterDepth",true);material.set("scatterBackDepth",30);material.set("scatterInverseVP",glm::inverse(vp));material.set("scatterViewport",glm::vec2(width,height));material.set("scatterExtent",std::max(extent,.001f));
 }
private:
 GLuint texture_=0,framebuffer_=0;int width_=0,height_=0;
 struct State {
  GLint draw,read,viewport[4],active,texture,sampler,depthFunc,cullMode,frontFace,polygon[2];GLboolean depth,cull,blend,scissor,write,offset;GLdouble clearDepth;
  State():depth(glIsEnabled(GL_DEPTH_TEST)),cull(glIsEnabled(GL_CULL_FACE)),blend(glIsEnabled(GL_BLEND)),scissor(glIsEnabled(GL_SCISSOR_TEST)),offset(glIsEnabled(GL_POLYGON_OFFSET_FILL)){
   glGetIntegerv(0x8CA6,&draw);glGetIntegerv(0x8CAA,&read);glGetIntegerv(GL_VIEWPORT,viewport);glGetIntegerv(0x84E0,&active);gl::ActiveTexture(gl::Texture0+30);glGetIntegerv(GL_TEXTURE_BINDING_2D,&texture);glGetIntegerv(0x8919,&sampler);glGetIntegerv(GL_DEPTH_FUNC,&depthFunc);glGetIntegerv(GL_CULL_FACE_MODE,&cullMode);glGetIntegerv(GL_FRONT_FACE,&frontFace);glGetIntegerv(GL_POLYGON_MODE,polygon);glGetBooleanv(GL_DEPTH_WRITEMASK,&write);glGetDoublev(GL_DEPTH_CLEAR_VALUE,&clearDepth);
  }
  ~State(){gl::BindFramebuffer(0x8CA9,draw);gl::BindFramebuffer(0x8CA8,read);glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);gl::ActiveTexture(gl::Texture0+30);glBindTexture(GL_TEXTURE_2D,texture);gl::BindSampler(30,sampler);gl::ActiveTexture(active);restore(GL_DEPTH_TEST,depth);restore(GL_CULL_FACE,cull);restore(GL_BLEND,blend);restore(GL_SCISSOR_TEST,scissor);restore(GL_POLYGON_OFFSET_FILL,offset);glDepthFunc(depthFunc);glDepthMask(write);glCullFace(cullMode);glFrontFace(frontFace);glPolygonMode(GL_FRONT_AND_BACK,polygon[0]);glClearDepth(clearDepth);}
  static void restore(GLenum f,GLboolean v){if(v)glEnable(f);else glDisable(f);}
 };
};
}
