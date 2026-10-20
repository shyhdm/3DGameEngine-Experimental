#include "Core/Window.h"
#include "Rendering/Effects/ScreenSpaceReflections.h"
#include <glm/gtc/matrix_transform.hpp>
#include <fstream>
#include <iostream>
using namespace engine;
int main(int argc,char** argv)try{
 WindowConfig config;config.visible=false;config.width=720;config.height=450;Window window(config);
 const std::filesystem::path out=argv[2];std::filesystem::create_directories(out);
 const glm::vec3 eye{0,2,5};const auto view=glm::lookAt(eye,glm::vec3(-1,0,0),glm::vec3(0,1,0));const auto projection=glm::perspective(glm::radians(72.f),720.f/450,.03f,150.f);
 Shader inputs;inputs.loadSource(R"(
#if defined(VERTEX_SHADER)
out vec2 uv;void main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);uv=p;gl_Position=vec4(p*2.-1.,0,1);}
#endif
#if defined(FRAGMENT_SHADER)
in vec2 uv;layout(location=0) out vec4 radiance;layout(location=1) out vec4 geometry;
uniform mat4 inverseVP,view;uniform vec3 eye;uniform float floorRoughness;uniform bool blocker;
vec2 oct(vec3 n){n/=abs(n.x)+abs(n.y)+abs(n.z);return n.z>=0.?n.xy:(1.-abs(n.yx))*mix(vec2(-1),vec2(1),greaterThanEqual(n.xy,vec2(0)));}
void main(){vec4 v=inverseVP*vec4(uv*2.-1.,1,1);vec3 d=normalize(v.xyz/v.w-eye);float t=1e20,r=floorRoughness;vec3 n=vec3(0),light=vec3(0);
 if(d.y<0.){float h=-eye.y/d.y;if(h>0.){t=h;n=vec3(0,1,0);}}
 if(d.x<0.){float h=(-3.-eye.x)/d.x;vec3 p=eye+d*h;if(h>0.&&h<t&&p.y>=0.&&p.y<=6.&&p.z>=-10.&&p.z<=10.){t=h;n=vec3(1,0,0);light=vec3(.02,.04,1.);r=.9;}}
 if(blocker&&d.x<0.){float h=(-2.5-eye.x)/d.x;vec3 p=eye+d*h;if(h>0.&&h<t&&p.y>=0.&&p.y<=2.&&abs(p.z)<=10.){t=h;n=vec3(1,0,0);light=vec3(0);r=.9;}}
 if(t>1e10)discard;vec3 p=eye+d*t;radiance=vec4(light,1);geometry=vec4(oct(mat3(view)*n),r,-(view*vec4(p,1)).z);
}
#endif
)",{"Capture"});
 inputs.usePass("Capture");inputs.setMatrix4("inverseVP",glm::inverse(projection*view));inputs.setMatrix4("view",view);inputs.setVector3("eye",eye);inputs.setFloat("floorRoughness",.05f);inputs.setBool("blocker",false);
 GLuint vao=0;gl::GenVertexArrays(1,&vao);ScreenSpaceReflections gi(argv[1]);ScreenSpaceReflectionsSettings settings;settings.distance=40;settings.quality=1;
 auto frame=[&]{gi.prepare(720,450,projection,settings,[&]{inputs.usePass("Capture");gl::BindVertexArray(vao);glDrawArrays(GL_TRIANGLES,0,3);});Material material(inputs);gi.bind(material,720,450);std::vector<float> p(720*450*4);glGetTexImage(GL_TEXTURE_2D,0,GL_RGBA,GL_FLOAT,p.data());for(std::size_t i=0;i<p.size();i+=4){for(int c=0;c<4;++c)if(!std::isfinite(p[i+c])||p[i+c]<0)throw std::runtime_error("Invalid reflection value");if(p[i+3]>1)throw std::runtime_error("Invalid reflection confidence");}return p;};
 const auto vp=projection*view;const auto projected=vp*glm::vec4(-2,0,0,1);const auto pixel=glm::ivec2((glm::vec2(projected)/projected.w*.5f+.5f)*glm::vec2(720,450));
 auto receiver=[&](const std::vector<float>& p){glm::vec4 sum{0};for(int y=-1;y<=1;++y)for(int x=-1;x<=1;++x){const auto i=(std::size_t(pixel.y+y)*720+pixel.x+x)*4;sum+=glm::vec4(p[i],p[i+1],p[i+2],p[i+3]);}return sum/9.f;};
 const auto first=frame();const auto hit=receiver(first);std::cout<<"Mirror receiver rgb="<<hit.r<<','<<hit.g<<','<<hit.b<<" confidence="<<hit.a<<'\n';
 if(hit.a<.5f||std::abs(hit.b/hit.a-1.f)>.05f)throw std::runtime_error("Mirror ray did not hit the blue wall");
 if(first!=frame())throw std::runtime_error("Static reflections flicker");
 inputs.usePass("Capture");inputs.setBool("blocker",true);const auto blocked=receiver(frame());std::cout<<"Opaque blocker blue="<<blocked.b<<" confidence="<<blocked.a<<'\n';
 if(blocked.a<.5f||blocked.b>.01f)throw std::runtime_error("Reflection sees through the opaque blocker");
 inputs.usePass("Capture");inputs.setBool("blocker",false);inputs.setFloat("floorRoughness",1);const auto rough=receiver(frame());if(rough.a!=0)throw std::runtime_error("Rough surface did not fall back to IBL");
 inputs.usePass("Capture");inputs.setFloat("floorRoughness",.05f);settings.distance=.25f;const auto outOfRange=receiver(frame());if(outOfRange.a!=0)throw std::runtime_error("Out-of-range reflection did not fall back");settings.distance=40;
 settings.strength=0;const auto zero=receiver(frame());if(zero.a!=0)throw std::runtime_error("Zero strength still overrides the environment");settings.strength=1;
 for(int quality=0;quality<3;++quality){settings.quality=quality;frame();}
 std::cout<<"PASS mirror intersection, opaque blocker, roughness/range/zero-strength fallback, quality and static stability\n";

 gl::DeleteVertexArrays(1,&vao);if(glGetError()!=GL_NO_ERROR)throw std::runtime_error("OpenGL reflection error");return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
