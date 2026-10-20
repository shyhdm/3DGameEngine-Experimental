#include "Core/Window.h"
#include "Rendering/Effects/ScreenSpaceGI.h"
#include <glm/gtc/matrix_transform.hpp>
#include <fstream>
#include <iostream>
#include <random>
#include <cmath>
using namespace engine;
static double referenceBlue(float x,const glm::mat4& vp){
 std::mt19937 random(1701);std::uniform_real_distribution<float> uniform(0,1);double sum=0;
 constexpr int count=131072;
 for(int i=0;i<count;++i){float u=uniform(random),a=uniform(random)*6.283185307f;
  glm::vec3 d{std::sqrt(u)*std::cos(a),std::sqrt(1-u),std::sqrt(u)*std::sin(a)};
  if(d.x>=0)continue;const float t=(-3-x)/d.x;if(t>=6)continue;
  const glm::vec3 hit=glm::vec3(x,0,0)+d*t;if(hit.y>6||std::abs(hit.z)>10)continue;
  const auto clip=vp*glm::vec4(hit,1);if(clip.w<=0)continue;const glm::vec2 q=glm::vec2(clip)/clip.w*.5f+.5f;
  if(q.x<0||q.y<0||q.x>=1||q.y>=1)continue;
  const float edge=std::min({q.x,q.y,1-q.x,1-q.y});
  sum+=glm::smoothstep(0.f,.06f,edge)*(1-glm::smoothstep(4.2f,6.f,t));
 }
 return sum/count;
}
int main(int argc,char** argv)try{
 WindowConfig config;config.visible=false;config.width=720;config.height=450;Window window(config);
 if(argc!=3)throw std::runtime_error("Expected shader path and output directory");
 const std::filesystem::path out=argv[2];std::filesystem::create_directories(out);
 glm::vec3 eye{0,2,5};auto view=glm::lookAt(eye,glm::vec3(-1,0,0),glm::vec3(0,1,0));const auto projection=glm::perspective(glm::radians(72.f),720.f/450,.03f,150.f);
 Shader inputs;inputs.loadSource(R"(
#if defined(VERTEX_SHADER)
out vec2 uv;void main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);uv=p;gl_Position=vec4(p*2.-1.,0,1);}
#endif
#if defined(FRAGMENT_SHADER)
in vec2 uv;layout(location=0) out vec4 radiance;layout(location=1) out vec4 geometry;
uniform mat4 inverseVP,view;uniform vec3 eye;uniform float sourceScale;
void main(){vec4 v=inverseVP*vec4(uv*2.-1.,1,1);vec3 d=normalize(v.xyz/v.w-eye);float t=1e20;vec3 n=vec3(0),light=vec3(0);
 if(d.y<0.){float h=-eye.y/d.y;if(h>0.){t=h;n=vec3(0,1,0);}}
 if(d.x<0.){float h=(-3.-eye.x)/d.x;vec3 p=eye+d*h;if(h>0.&&h<t&&p.y>=0.&&p.y<=6.&&p.z>=-10.&&p.z<=10.){t=h;n=vec3(1,0,0);light=vec3(.02,.04,1.);}}
 if(t>1e10)discard;vec3 p=eye+d*t;radiance=vec4(light*sourceScale,1);geometry=vec4(mat3(view)*n,-(view*vec4(p,1)).z);
}
#endif
)",{"Capture"});
 inputs.usePass("Capture");inputs.setMatrix4("inverseVP",glm::inverse(projection*view));inputs.setMatrix4("view",view);inputs.setVector3("eye",eye);inputs.setFloat("sourceScale",1);
 GLuint vao=0;gl::GenVertexArrays(1,&vao);ScreenSpaceGI gi(argv[1]);ScreenSpaceGISettings settings;settings.radius=6;settings.quality=1;
 auto prepare=[&]{gi.prepare(720,450,projection,settings,[&]{inputs.usePass("Capture");gl::BindVertexArray(vao);glDrawArrays(GL_TRIANGLES,0,3);},view);};
 Material material(inputs);
 for(int frame=0;frame<64;++frame){prepare();if(frame==0||frame==63){gi.bind(material,720,450);std::vector<float> image(720*450*4);glGetTexImage(GL_TEXTURE_2D,0,GL_RGBA,GL_FLOAT,image.data());std::ofstream f(out/(frame==0?"gi-first.bin":"gi-steady.bin"),std::ios::binary);f.write(reinterpret_cast<const char*>(image.data()),image.size()*sizeof(float));}}
 gi.bind(material,720,450);
 std::vector<float> pixels(720*450*4);glGetTexImage(GL_TEXTURE_2D,0,GL_RGBA,GL_FLOAT,pixels.data());std::ofstream f(out/"gi.bin",std::ios::binary);f.write(reinterpret_cast<char*>(pixels.data()),pixels.size()*sizeof(float));f.close();
 std::ofstream matrix(out/"matrices.bin",std::ios::binary);const auto vp=projection*view,inv=glm::inverse(vp);matrix.write(reinterpret_cast<const char*>(&vp),sizeof(vp));matrix.write(reinterpret_cast<const char*>(&inv),sizeof(inv));matrix.close();
 for(float x:{-2.5f,-2.f,-1.f,0.f,1.f}){
  const auto clip=vp*glm::vec4(x,0,0,1);const auto uv=glm::vec2(clip)/clip.w*.5f+.5f;const auto pixel=glm::ivec2(uv*glm::vec2(720,450));
  double measured=0;for(int y=-2;y<=2;++y)for(int dx=-2;dx<=2;++dx)measured+=pixels[(std::size_t(pixel.y+y)*720+pixel.x+dx)*4+2];measured/=25;
  const double expected=referenceBlue(x,vp);std::cout<<"floor_x="<<x<<" measured_blue="<<measured<<" reference_blue="<<expected<<'\n';
  if(std::abs(measured-expected)>.02+.1*expected)throw std::runtime_error("Visible colored wall bounce is underestimated or leaks excess energy");
 }
 inputs.usePass("Capture");inputs.setFloat("sourceScale",0);prepare();gi.bind(material,720,450);glGetTexImage(GL_TEXTURE_2D,0,GL_RGBA,GL_FLOAT,pixels.data());
 for(std::size_t i=0;i<pixels.size();i+=4)if(pixels[i]+pixels[i+1]+pixels[i+2]>1e-6)throw std::runtime_error("Temporal history invents light after sources are removed");
 std::cout<<"PASS source removal immediately clears indirect energy\n";
 // A modest camera rotation must reuse matching geometry, while a camera cut
 // must agree with a fresh renderer and cannot drag old irradiance into view.
 inputs.usePass("Capture");inputs.setFloat("sourceScale",1);for(int frame=0;frame<32;++frame)prepare();
 view=glm::lookAt(eye,glm::vec3(-1.5f,0,0),glm::vec3(0,1,0));inputs.usePass("Capture");inputs.setMatrix4("view",view);inputs.setMatrix4("inverseVP",glm::inverse(projection*view));prepare();gi.bind(material,720,450);glGetTexImage(GL_TEXTURE_2D,0,GL_RGBA,GL_FLOAT,pixels.data());
 const auto receiverClip=projection*view*glm::vec4(-1,0,0,1);const auto receiverPixel=glm::ivec2((glm::vec2(receiverClip)/receiverClip.w*.5f+.5f)*glm::vec2(720,450));
 if(pixels[(std::size_t(receiverPixel.y)*720+receiverPixel.x)*4+3]<=1)throw std::runtime_error("Small camera rotation discarded valid reprojected history");
 eye={0,2,-5};view=glm::lookAt(eye,glm::vec3(-1,0,0),glm::vec3(0,1,0));inputs.usePass("Capture");inputs.setMatrix4("view",view);inputs.setMatrix4("inverseVP",glm::inverse(projection*view));inputs.setVector3("eye",eye);prepare();gi.bind(material,720,450);glGetTexImage(GL_TEXTURE_2D,0,GL_RGBA,GL_FLOAT,pixels.data());
 ScreenSpaceGI fresh(argv[1]);fresh.prepare(720,450,projection,settings,[&]{inputs.usePass("Capture");gl::BindVertexArray(vao);glDrawArrays(GL_TRIANGLES,0,3);},view);fresh.bind(material,720,450);std::vector<float> reset(pixels.size());glGetTexImage(GL_TEXTURE_2D,0,GL_RGBA,GL_FLOAT,reset.data());
 if(reset!=pixels)throw std::runtime_error("Camera cut retained stale indirect history");std::cout<<"PASS rotating-view reprojection and camera-cut history rejection\n";
 gl::DeleteVertexArrays(1,&vao);if(glGetError()!=GL_NO_ERROR)throw std::runtime_error("GL error in visibility regression");
 std::cout<<"PASS projected wall intersection agrees with independent analytic geometry integration at five floor receivers\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
