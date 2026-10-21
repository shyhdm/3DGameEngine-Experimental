#include "Core/Window.h"
#include "Rendering/Effects/AntiAliasingEffect.h"
#include <glm/gtc/matrix_transform.hpp>
#include <fstream>
#include <iostream>
#include <chrono>
#include <cmath>
using namespace engine;
static void require(bool v,const char* message){if(!v)throw std::runtime_error(message);}
static std::vector<float> readImage(int w,int h){std::vector<float> a(std::size_t(w)*h*4);glReadPixels(0,0,w,h,GL_RGBA,GL_FLOAT,a.data());for(float v:a)require(std::isfinite(v)&&v>=0&&v<=1,"Invalid AA output");return a;}
static void ppm(const std::filesystem::path& path,const std::vector<float>& a,int w,int h){std::ofstream f(path,std::ios::binary);f<<"P6\n"<<w<<' '<<h<<"\n255\n";for(int y=h-1;y>=0;--y)for(int x=0;x<w;++x)for(int c=0;c<3;++c){unsigned char v=static_cast<unsigned char>(std::clamp(a[(std::size_t(y)*w+x)*4+c],0.f,1.f)*255+.5f);f.write((const char*)&v,1);}}
static double difference(const std::vector<float>& a,const std::vector<float>& b){double sum=0;for(std::size_t i=0;i<a.size();i+=4)for(int c=0;c<3;++c)sum+=std::abs(a[i+c]-b[i+c]);return sum/(a.size()/4*3);}
int main(int argc,char** argv)try{
 require(argc>=3,"Expected shader and output directories");const std::filesystem::path shaders=argv[1],out=argv[2];std::filesystem::create_directories(out);
 WindowConfig config;config.visible=false;config.vsync=false;config.width=512;config.height=384;Window window(config);glPixelStorei(GL_PACK_ALIGNMENT,1);
 Shader scene;scene.loadSource(R"(
#if defined(VERTEX_SHADER)
out vec2 uv;void main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);uv=p;gl_Position=vec4(p*2.-1.,0,1);}
#endif
#if defined(FRAGMENT_SHADER)
in vec2 uv;layout(location=0)out vec4 color;uniform mat4 inverseVP,projection,previousVP,previousView;uniform float objectOffset,previousOffset,brightness;uniform bool motionPass,reactive;
void main(){vec4 a=inverseVP*vec4(uv*2.-1.,-1,1),b=inverseVP*vec4(uv*2.-1.,1,1);a/=a.w;b/=b.w;vec3 d=b.xyz-a.xyz;vec3 p=a.xyz+d*((-3.-a.z)/d.z);vec2 q=p.xy-vec2(objectOffset,0);
 bool object=abs(q.x)<1.6&&abs(q.y)<1.18&&q.x<q.y*.43+.11;
 if(!object){color=motionPass?vec4(0):vec4(.06,.08,.1,1);gl_FragDepth=1.;return;}
 vec4 clip=projection*vec4(p,1);gl_FragDepth=clip.z/clip.w*.5+.5;
 if(motionPass){vec3 previous=p-vec3(objectOffset-previousOffset,0,0);vec4 v=previousVP*vec4(previous,1);color=vec4(v.xy/v.w*.5+.5,-(previousView*vec4(previous,1)).z,reactive?0.:1.);}
 else{vec3 c=vec3(.86,.74,.44)*brightness;if(abs(q.y-q.x*.37)<.018)c=vec3(.2,.1,.8);color=vec4(c,1);}
}
#endif
)");
 GLuint sentinel=0;glGenTextures(1,&sentinel);gl::ActiveTexture(gl::Texture0+4);glBindTexture(GL_TEXTURE_2D,sentinel);const unsigned char white[4]={255,255,255,255};glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,1,1,0,GL_RGBA,GL_UNSIGNED_BYTE,white);
 GLuint vao=0;gl::GenVertexArrays(1,&vao);AntiAliasingEffect aa(shaders/"AntiAliasing.glsl");AntiAliasingSettings settings;const int w=512,h=384;float previousOffset=0,offset=0,brightness=1;bool reactive=false;glm::mat4 view{1};
 auto frame=[&](AntiAliasingMode mode,int width=512,int height=384,std::vector<float>* raw=nullptr){
  settings.mode=mode;gl::BindFramebuffer(gl::Framebuffer,0);glViewport(0,0,width,height);glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LEQUAL);glDepthMask(1);glEnable(GL_SCISSOR_TEST);glScissor(0,0,width,height);gl::ActiveTexture(gl::Texture0+4);glBindTexture(GL_TEXTURE_2D,sentinel);
  const auto projection=glm::perspective(glm::radians(65.f),float(width)/height,.03f,100.f);const bool enabled=aa.begin(width,height,settings,projection,view);
  auto draw=[&](bool motion){scene.use();scene.setMatrix4("inverseVP",glm::inverse(aa.projection()*view));scene.setMatrix4("projection",aa.projection()*view);scene.setMatrix4("previousVP",aa.previousViewProjection());scene.setMatrix4("previousView",aa.previousView());scene.setFloat("objectOffset",offset);scene.setFloat("previousOffset",previousOffset);scene.setFloat("brightness",brightness);scene.setBool("motionPass",motion);scene.setBool("reactive",reactive);gl::BindVertexArray(vao);glDrawArrays(GL_TRIANGLES,0,3);};
  glDisable(GL_BLEND);glDisable(GL_SCISSOR_TEST);glDisable(GL_STENCIL_TEST);glDisable(GL_CULL_FACE);glDisable(0x8DB9);glColorMask(1,1,1,1);glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LESS);glDepthMask(1);glClearDepth(1);glClearColor(.06f,.08f,.1f,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);draw(false);if(raw)*raw=readImage(width,height);
  std::vector<float> sourceDepth;if(enabled){sourceDepth.resize(std::size_t(width)*height);glReadPixels(0,0,width,height,GL_DEPTH_COMPONENT,GL_FLOAT,sourceDepth.data());if(mode==AntiAliasingMode::TAA)aa.motion([&]{draw(true);});aa.finish(settings);
   GLint active,binding,function;glGetIntegerv(0x84E0,&active);glGetIntegerv(GL_TEXTURE_BINDING_2D,&binding);glGetIntegerv(GL_DEPTH_FUNC,&function);require(active==gl::Texture0+4&&binding==GLint(sentinel)&&function==GL_LEQUAL&&glIsEnabled(GL_SCISSOR_TEST),"AA leaks caller GL state");
   std::vector<float> destinationDepth(sourceDepth.size());glReadPixels(0,0,width,height,GL_DEPTH_COMPONENT,GL_FLOAT,destinationDepth.data());for(std::size_t i=0;i<sourceDepth.size();++i)require(std::abs(sourceDepth[i]-destinationDepth[i])<1e-6,"AA changes scene depth");}
  glFinish();require(glGetError()==GL_NO_ERROR,"OpenGL AA error");previousOffset=offset;return readImage(width,height);
 };
 auto off=frame(AntiAliasingMode::Off);ppm(out/"off.ppm",off,w,h);
 // Independent 8x8 analytic coverage reference, including the thin line.
 std::vector<float> reference(off.size(),1),linearReference(off.size(),1);const float tangent=std::tan(glm::radians(32.5f));
 const glm::vec3 palette[3]={{.06f,.08f,.1f},{.86f,.74f,.44f},{.2f,.1f,.8f}};glm::vec3 linearPalette[3];for(int i=0;i<3;++i)for(int c=0;c<3;++c)linearPalette[i][c]=palette[i][c]<=.04045f?palette[i][c]/12.92f:std::pow((palette[i][c]+.055f)/1.055f,2.4f);
 for(int y=0;y<h;++y)for(int x=0;x<w;++x){glm::vec3 sum{0},linearSum{0};for(int sy=0;sy<8;++sy)for(int sx=0;sx<8;++sx){const float px=((x+(sx+.5f)/8)/w*2-1)*tangent*(float(w)/h)*3,py=((y+(sy+.5f)/8)/h*2-1)*tangent*3;const bool inside=std::abs(px)<1.6f&&std::abs(py)<1.18f&&px<py*.43f+.11f;const int id=inside?(std::abs(py-px*.37f)<.018f?2:1):0;sum+=palette[id]/64.f;linearSum+=linearPalette[id]/64.f;}for(int c=0;c<3;++c){reference[(std::size_t(y)*w+x)*4+c]=sum[c];linearReference[(std::size_t(y)*w+x)*4+c]=linearSum[c]<=.0031308f?linearSum[c]*12.92f:1.055f*std::pow(linearSum[c],1.f/2.4f)-.055f;}}
 auto rmse=[](const std::vector<float>& a,const std::vector<float>& b){double e=0;for(std::size_t i=0;i<a.size();i+=4)for(int c=0;c<3;++c){double d=a[i+c]-b[i+c];e+=d*d;}return std::sqrt(e/(a.size()/4*3));};ppm(out/"reference-8x8.ppm",reference,w,h);
 for(auto mode:{AntiAliasingMode::FXAA,AntiAliasingMode::SMAA,AntiAliasingMode::TAA}){
  for(int i=0;i<(mode==AntiAliasingMode::TAA?64:2);++i)frame(mode);
  auto image=frame(mode);const int id=static_cast<int>(mode);ppm(out/(std::to_string(id)+"-on.ppm"),image,w,h);
  std::size_t changed=0;for(std::size_t i=0;i<image.size();i+=4)if(std::abs(image[i]-off[i])>.01)++changed;
  std::cout<<"mode="<<id<<" changed_pixels="<<changed<<" mean_delta="<<difference(image,off)<<'\n';require(changed>100,"Antialiasing does not affect diagonal edges");
  const auto& coverage=mode==AntiAliasingMode::TAA?linearReference:reference;const auto baselineError=rmse(off,coverage),resolvedError=rmse(image,coverage);std::cout<<"mode="<<id<<" baseline_rmse="<<baselineError<<" resolved_rmse="<<resolvedError<<'\n';require(resolvedError<baselineError*(mode==AntiAliasingMode::FXAA?.995:.95),"AA does not improve independent coverage reference");
  require(std::abs(image[(std::size_t(10)*w+500)*4]-.06)<.006,"AA blurs a flat background");
  std::ofstream times(out/(std::to_string(id)+"-times.csv"));times<<"frame,milliseconds\n";for(int i=0;i<40;++i){const auto start=std::chrono::steady_clock::now();frame(mode);times<<i<<','<<std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()<<'\n';}
 }
 double rawFlicker=0,resolvedFlicker=0;std::vector<float> previousRaw,previousResult;
 for(int i=0;i<32;++i){std::vector<float> raw;auto result=frame(AntiAliasingMode::TAA,w,h,&raw);if(i){rawFlicker+=difference(raw,previousRaw);resolvedFlicker+=difference(result,previousResult);}previousRaw=std::move(raw);previousResult=std::move(result);}
 std::cout<<"TAA static raw_flicker="<<rawFlicker/31<<" resolved_flicker="<<resolvedFlicker/31<<'\n';require(resolvedFlicker<rawFlicker*.7,"TAA does not stabilize subpixel jitter");
 // Move the object, then inspect regions that are flat in a fresh current frame.
 for(int i=0;i<24;++i){offset+=.045f;frame(AntiAliasingMode::TAA);}auto moved=frame(AntiAliasingMode::TAA);ppm(out/"moving-taa.ppm",moved,w,h);auto current=frame(AntiAliasingMode::Off);
 double tail=0;int count=0;for(int y=2;y<h-2;++y)for(int x=2;x<w-2;++x){const auto p=(std::size_t(y)*w+x)*4;bool flat=true;for(int dy=-2;dy<=2;++dy)for(int dx=-2;dx<=2;++dx)if(std::abs(current[(std::size_t(y+dy)*w+x+dx)*4]-.06f)>.005)flat=false;if(flat){tail=std::max(tail,double(std::abs(moved[p]-current[p])));++count;}}
 std::cout<<"TAA moving-object flat-region tail="<<tail<<" pixels="<<count<<'\n';require(tail<.012,"TAA leaves moving-object ghosts in disoccluded flat regions");
 // A reactive material gets the current spatial result instead of old history.
 reactive=true;brightness=.25f;frame(AntiAliasingMode::TAA);auto reactiveResult=frame(AntiAliasingMode::TAA);auto spatial=frame(AntiAliasingMode::FXAA);require(difference(reactiveResult,spatial)<.003,"Reactive materials retain stale TAA history");reactive=false;brightness=1;
 for(auto mode:{AntiAliasingMode::FXAA,AntiAliasingMode::SMAA,AntiAliasingMode::TAA}){frame(mode,511,383);frame(mode,1,1);frame(mode,512,384);}
 auto restored=frame(AntiAliasingMode::Off);auto repeat=frame(AntiAliasingMode::Off);require(restored==repeat,"AA off retains jitter or history");
 view=glm::lookAt(glm::vec3(0,0,.1f),glm::vec3(.1f,0,-3),glm::vec3(0,1,0));for(int i=0;i<8;++i)frame(AntiAliasingMode::TAA);view=glm::lookAt(glm::vec3(0,0,10),glm::vec3(0,0,-3),glm::vec3(0,1,0));frame(AntiAliasingMode::TAA);
 glDeleteTextures(1,&sentinel);gl::DeleteVertexArrays(1,&vao);std::cout<<"PASS FXAA, canonical SMAA 1x, jittered TAA, object motion, reactive history rejection, resize, mode switches and camera cuts\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
