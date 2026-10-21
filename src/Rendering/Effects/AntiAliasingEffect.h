#pragma once
#include "Rendering/Shader.h"
#include "Rendering/Graphics/RenderSettings.h"
#include "Diagnostics/DrawCalls.h"
#include <memory>
namespace engine {
// Captures the completed scene only; editor UI, outlines and physics overlays
// are drawn after finish(). TAA uses separate object motion and depth guides.
class AntiAliasingEffect final {
public:
 explicit AntiAliasingEffect(std::filesystem::path path):path_(std::move(path)){}
 ~AntiAliasingEffect(){cancel();glDeleteTextures(11,textures_);if(framebuffer_)gl::DeleteFramebuffers(1,&framebuffer_);if(filterFramebuffer_)gl::DeleteFramebuffers(1,&filterFramebuffer_);if(vao_)gl::DeleteVertexArrays(1,&vao_);}
 AntiAliasingEffect(const AntiAliasingEffect&)=delete;
 const glm::mat4& projection()const noexcept{return projection_;}
 const glm::mat4& previousViewProjection()const noexcept{return previousProjectionView_;}
 const glm::mat4& previousView()const noexcept{return previousView_;}
 bool temporal()const noexcept{return mode_==AntiAliasingMode::TAA&&bool(saved_);}
 void resetHistory()noexcept{historyValid_=false;sample_=0;}
 bool begin(int width,int height,const AntiAliasingSettings& settings,const glm::mat4& projection,const glm::mat4& view){
  cancel();projection_=projection;view_=view;
  const auto mode=static_cast<AntiAliasingMode>(std::clamp(static_cast<int>(settings.mode),0,3));
  if(mode==AntiAliasingMode::Off||width<=0||height<=0){resetHistory();mode_=mode;return false;}
  if(mode!=mode_||width!=width_||height!=height_||projection!=baseProjection_||!historyValid_)resetHistory();
  if(historyValid_){const auto relative=previousView_*glm::inverse(view);if(glm::length(glm::vec3(relative[3]))>5.f||glm::dot(glm::vec3(relative[2]),glm::vec3(0,0,1))<.5f)resetHistory();}
  mode_=mode;baseProjection_=projection;jitter_={0,0};
  if(mode==AntiAliasingMode::TAA){glm::vec2 jitter{halton(sample_%16+1,2)-.5f,halton(sample_%16+1,3)-.5f};jitter_=jitter;if(std::abs(projection[3][3])>.5f){projection_[3][0]+=2*jitter.x/width;projection_[3][1]+=2*jitter.y/height;}else{projection_[2][0]-=2*jitter.x/width;projection_[2][1]-=2*jitter.y/height;}}
  if(!historyValid_){previousProjectionView_=projection_*view;previousView_=view;previousProjection_=projection_;}
  saved_=std::make_unique<State>();
  try{
   initialize();
   if(width_!=width||height_!=height){allocate(textures_[0],width,height,0x881A,GL_RGBA,GL_FLOAT);allocate(textures_[1],width,height,gl::DepthComponent24,GL_DEPTH_COMPONENT,GL_UNSIGNED_INT);width_=width;height_=height;}
   if(mode==AntiAliasingMode::TAA&&(taaWidth_!=width||taaHeight_!=height)){
    allocate(textures_[2],width,height,0x8814,GL_RGBA,GL_FLOAT);allocate(textures_[3],width,height,gl::DepthComponent24,GL_DEPTH_COMPONENT,GL_UNSIGNED_INT);
    for(int i=6;i<=7;++i)allocate(textures_[i],width,height,0x881A,GL_RGBA,GL_FLOAT);allocate(textures_[8],width,height,gl::DepthComponent24,GL_DEPTH_COMPONENT,GL_UNSIGNED_INT);taaWidth_=width;taaHeight_=height;resetHistory();
   }
   if(mode==AntiAliasingMode::SMAA){initializeSmaa();if(smaaWidth_!=width||smaaHeight_!=height){allocate(textures_[4],width,height,0x822B,0x8227,GL_UNSIGNED_BYTE);allocate(textures_[5],width,height,GL_RGBA8,GL_RGBA,GL_UNSIGNED_BYTE);smaaWidth_=width;smaaHeight_=height;}}
   gl::BindFramebuffer(gl::Framebuffer,framebuffer_);gl::FramebufferTexture2D(gl::Framebuffer,0x8CE0,GL_TEXTURE_2D,textures_[0],0);gl::FramebufferTexture2D(gl::Framebuffer,0x8D00,GL_TEXTURE_2D,textures_[1],0);glDrawBuffer(0x8CE0);glReadBuffer(0x8CE0);check();glViewport(0,0,width,height);return true;
  }catch(...){cancel();throw;}
 }
 template<class Draw>void motion(Draw&& draw){
  if(!temporal())return;State saved;
  gl::BindFramebuffer(gl::Framebuffer,filterFramebuffer_);gl::FramebufferTexture2D(gl::Framebuffer,0x8CE0,GL_TEXTURE_2D,textures_[2],0);gl::FramebufferTexture2D(gl::Framebuffer,0x8D00,GL_TEXTURE_2D,textures_[3],0);glDrawBuffer(0x8CE0);glReadBuffer(0x8CE0);check();
  glViewport(0,0,width_,height_);glDisable(GL_BLEND);glDisable(GL_SCISSOR_TEST);glDisable(GL_STENCIL_TEST);glDisable(0x8DB9);glPolygonMode(GL_FRONT_AND_BACK,GL_FILL);glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LESS);glDepthMask(GL_TRUE);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);glClearColor(0,0,0,0);glClearDepth(1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);draw();
 }
 void finish(const AntiAliasingSettings& settings){
  if(!saved_)return;
  glDisable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);glDisable(GL_BLEND);glDisable(GL_CULL_FACE);glDisable(GL_SCISSOR_TEST);glDisable(GL_STENCIL_TEST);glDisable(0x8DB9);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);glPolygonMode(GL_FRONT_AND_BACK,GL_FILL);gl::BindVertexArray(vao_);
  if(mode_==AntiAliasingMode::SMAA){
   smaa_->usePass("Edges");smaa_->setVector4("metrics",{1.f/width_,1.f/height_,width_,height_});smaa_->setInt("sourceImage",0);target(textures_[4]);glClearColor(0,0,0,0);glClear(GL_COLOR_BUFFER_BIT);bind(0,textures_[0]);draw("SMAA edge detection");
   smaa_->usePass("Weights");smaa_->setVector4("metrics",{1.f/width_,1.f/height_,width_,height_});smaa_->setInt("edgeImage",0);smaa_->setInt("areaImage",1);smaa_->setInt("searchImage",2);target(textures_[5]);bind(0,textures_[4]);bind(1,textures_[9]);bind(2,textures_[10]);draw("SMAA blending weights");
   destination();smaa_->usePass("Neighborhood");smaa_->setVector4("metrics",{1.f/width_,1.f/height_,width_,height_});smaa_->setInt("sourceImage",0);smaa_->setInt("blendImage",1);bind(0,textures_[0]);bind(1,textures_[5]);draw("SMAA neighborhood blending");resetHistory();
  }else if(mode_==AntiAliasingMode::FXAA){destination();shader_->usePass("FXAA");configure();bind(0,textures_[0]);draw("FXAA");resetHistory();}
  else{
   const int write=historySlot_,read=1-historySlot_;target(textures_[6+write]);shader_->usePass("Temporal");configure();bind(0,textures_[0]);bind(1,textures_[2]);bind(2,textures_[3]);bind(3,textures_[6+read]);bind(4,textures_[8]);shader_->setInt("motionImage",1);shader_->setInt("depthImage",2);shader_->setInt("historyImage",3);shader_->setInt("historyDepth",4);shader_->setBool("historyValid",historyValid_);shader_->setFloat("historyWeight",std::isfinite(settings.historyWeight)?settings.historyWeight:.9f);shader_->setMatrix4("inverseViewProjection",glm::inverse(projection_*view_));shader_->setMatrix4("previousViewProjection",previousProjectionView_);shader_->setMatrix4("inversePreviousProjection",glm::inverse(previousProjection_));shader_->setVector3("cameraPosition",glm::vec3(glm::inverse(view_)[3]));draw("TAA reconstruction");
   gl::BindFramebuffer(0x8CA8,filterFramebuffer_);gl::FramebufferTexture2D(0x8CA8,0x8D00,GL_TEXTURE_2D,textures_[3],0);bind(4,textures_[8]);glCopyTexSubImage2D(GL_TEXTURE_2D,0,0,0,0,0,width_,height_);gl::FramebufferTexture2D(0x8CA8,0x8D00,GL_TEXTURE_2D,0,0);
   destination();shader_->usePass("Copy");configure();shader_->setVector2("presentOffset",jitter_/glm::vec2(width_,height_));bind(0,textures_[6+write]);draw("TAA present");historySlot_=read;historyValid_=true;previousProjectionView_=projection_*view_;previousProjection_=projection_;previousView_=view_;++sample_;
  }
  gl::BindFramebuffer(0x8CA8,framebuffer_);gl::BindFramebuffer(0x8CA9,saved_->draw);gl::BlitFramebuffer(0,0,width_,height_,saved_->viewport[0],saved_->viewport[1],saved_->viewport[0]+width_,saved_->viewport[1]+height_,GL_DEPTH_BUFFER_BIT,GL_NEAREST);
  saved_.reset();
 }
 void cancel()noexcept{if(saved_){resetHistory();saved_.reset();}}
private:
 std::filesystem::path path_;std::unique_ptr<Shader> shader_,smaa_;GLuint textures_[11]{},framebuffer_=0,filterFramebuffer_=0,vao_=0;int width_=0,height_=0,taaWidth_=0,taaHeight_=0,smaaWidth_=0,smaaHeight_=0,sample_=0,historySlot_=0;bool historyValid_=false;AntiAliasingMode mode_=AntiAliasingMode::Off;
 glm::vec2 jitter_{0};
 glm::mat4 projection_{1},view_{1},baseProjection_{1},previousProjectionView_{1},previousProjection_{1},previousView_{1};
 static float halton(int index,int base){float value=0,factor=1;while(index){factor/=base;value+=factor*(index%base);index/=base;}return value;}
 void initialize(){if(shader_)return;shader_=std::make_unique<Shader>(path_,std::initializer_list<std::string>{"FXAA","Temporal","Copy"});glGenTextures(11,textures_);gl::GenFramebuffers(1,&framebuffer_);gl::GenFramebuffers(1,&filterFramebuffer_);gl::GenVertexArrays(1,&vao_);}
 void initializeSmaa(){if(smaa_)return;auto replacement=std::make_unique<Shader>(path_.parent_path()/"SMAA.glsl",std::initializer_list<std::string>{"Edges","Weights","Neighborhood"});lookup(textures_[9],path_.parent_path()/"SMAA/AreaTex.bin",160,560,0x822B,0x8227,179200);lookup(textures_[10],path_.parent_path()/"SMAA/SearchTex.bin",64,16,0x8229,GL_RED,1024);smaa_=std::move(replacement);}
 static void lookup(GLuint texture,const std::filesystem::path& path,int w,int h,GLint format,GLenum channels,std::size_t size){std::ifstream f(path,std::ios::binary);std::vector<unsigned char> data(size);if(!f.read(reinterpret_cast<char*>(data.data()),size)||f.peek()!=std::char_traits<char>::eof())throw std::runtime_error("Invalid SMAA lookup: "+path.string());bind(0,texture);glTexImage2D(GL_TEXTURE_2D,0,format,w,h,0,channels,GL_UNSIGNED_BYTE,data.data());parameters(false);}
 static void parameters(bool depth){glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,depth?GL_NEAREST:GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,depth?GL_NEAREST:GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,gl::ClampToEdge);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,gl::ClampToEdge);}
 static void allocate(GLuint texture,int w,int h,GLint format,GLenum channels,GLenum type){bind(0,texture);glTexImage2D(GL_TEXTURE_2D,0,format,w,h,0,channels,type,nullptr);parameters(channels==GL_DEPTH_COMPONENT);}
 static void bind(int unit,GLuint texture){gl::ActiveTexture(gl::Texture0+unit);gl::BindSampler(unit,0);glBindTexture(GL_TEXTURE_2D,texture);}
 void configure(){shader_->setInt("sourceImage",0);shader_->setVector2("viewport",{width_,height_});}
 void destination(){gl::BindFramebuffer(0x8CA9,saved_->draw);glViewport(saved_->viewport[0],saved_->viewport[1],width_,height_);}
 void target(GLuint texture){gl::BindFramebuffer(gl::Framebuffer,filterFramebuffer_);gl::FramebufferTexture2D(gl::Framebuffer,0x8CE0,GL_TEXTURE_2D,texture,0);gl::FramebufferTexture2D(gl::Framebuffer,0x8D00,GL_TEXTURE_2D,0,0);glDrawBuffer(0x8CE0);glReadBuffer(0x8CE0);check();glViewport(0,0,width_,height_);}
 static void check(){if(gl::CheckFramebufferStatus(gl::Framebuffer)!=0x8CD5)throw std::runtime_error("Antialiasing framebuffer incomplete");}
 static void draw(const char* pass){DrawCalls::Scope scope(DrawCalls::Stage::Scene,pass,{},"Fullscreen");glDrawArrays(GL_TRIANGLES,0,3);}
 struct State{
  GLint draw,read,readBuffer,viewport[4],program,vao,active,textures[5],samplers[5],polygon[2],depthFunction;GLboolean depth,blend,cull,scissor,stencil,srgb,write,colors[4];GLfloat clear[4];GLdouble clearDepth;
  State():depth(glIsEnabled(GL_DEPTH_TEST)),blend(glIsEnabled(GL_BLEND)),cull(glIsEnabled(GL_CULL_FACE)),scissor(glIsEnabled(GL_SCISSOR_TEST)),stencil(glIsEnabled(GL_STENCIL_TEST)),srgb(glIsEnabled(0x8DB9)){
   glGetIntegerv(0x8CA6,&draw);glGetIntegerv(0x8CAA,&read);glGetIntegerv(GL_READ_BUFFER,&readBuffer);glGetIntegerv(GL_VIEWPORT,viewport);glGetIntegerv(gl::CurrentProgram,&program);glGetIntegerv(0x85B5,&vao);glGetIntegerv(0x84E0,&active);glGetIntegerv(GL_POLYGON_MODE,polygon);glGetIntegerv(GL_DEPTH_FUNC,&depthFunction);glGetBooleanv(GL_DEPTH_WRITEMASK,&write);glGetBooleanv(GL_COLOR_WRITEMASK,colors);glGetFloatv(GL_COLOR_CLEAR_VALUE,clear);glGetDoublev(GL_DEPTH_CLEAR_VALUE,&clearDepth);for(int i=0;i<5;++i){gl::ActiveTexture(gl::Texture0+i);glGetIntegerv(GL_TEXTURE_BINDING_2D,&textures[i]);glGetIntegerv(0x8919,&samplers[i]);}gl::ActiveTexture(active);
  }
  ~State(){gl::BindFramebuffer(0x8CA9,draw);gl::BindFramebuffer(0x8CA8,read);glReadBuffer(readBuffer);glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);gl::UseProgram(program);gl::BindVertexArray(vao);for(int i=0;i<5;++i){bind(i,textures[i]);gl::BindSampler(i,samplers[i]);}gl::ActiveTexture(active);restore(GL_DEPTH_TEST,depth);restore(GL_BLEND,blend);restore(GL_CULL_FACE,cull);restore(GL_SCISSOR_TEST,scissor);restore(GL_STENCIL_TEST,stencil);restore(0x8DB9,srgb);glDepthFunc(depthFunction);glDepthMask(write);glColorMask(colors[0],colors[1],colors[2],colors[3]);glPolygonMode(GL_FRONT_AND_BACK,polygon[0]);glClearColor(clear[0],clear[1],clear[2],clear[3]);glClearDepth(clearDepth);}
  static void restore(GLenum flag,bool enabled){if(enabled)glEnable(flag);else glDisable(flag);}
 };
 std::unique_ptr<State> saved_;
};
}
