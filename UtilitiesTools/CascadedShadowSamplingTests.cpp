#include "Core/Window.h"
#include "Rendering/Shader.h"
#include "Rendering/ShadowMap.h"
#include <fstream>
#include <sstream>
#include <iostream>
using namespace engine;
static void require(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
int main(int argc,char** argv)try{
 require(argc==2,"Expected raster shader path");WindowConfig config;config.visible=false;config.width=64;config.height=64;Window window(config);
 std::ifstream f(argv[1]);std::ostringstream stream;stream<<f.rdbuf();auto source=stream.str();auto begin=source.find("int DirectionalCascade(");auto end=source.find("float CalculateShadow(",begin);require(begin!=std::string::npos&&end!=std::string::npos,"Actual cascade shader functions missing");
 Shader shader;shader.loadSource(std::string(R"(
#if defined(VERTEX_SHADER)
void main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);gl_Position=vec4(p*2.-1.,0,1);}
#endif
#if defined(FRAGMENT_SHADER)
layout(location=0)out vec4 result;
uniform sampler2D shadowMap;uniform bool hasShadowMap;uniform int shadowCascadeCount;uniform mat4 shadowCascadeMatrices[4],lightSpaceMatrix,shadowCameraView;
uniform vec4 shadowCascadeSplits,shadowCascadeBiasScales;uniform float shadowBias,shadowStrength,testDepth,testX;uniform int testCascade;
)")+source.substr(begin,end-begin)+R"(
void main(){float s=testCascade<0?DirectionalShadowAt(vec3(testX,0,-testDepth),vec3(0),vec3(0),1.,2):DirectionalCascadeSample(testCascade,vec3(testX,0,-testDepth),vec3(0),vec3(0),1.,2);result=vec4(s,s,s,1);}
#endif
)",{"Test"});
 GLuint texture=0,vao=0;glGenTextures(1,&texture);glBindTexture(GL_TEXTURE_2D,texture);std::vector<float> depths(64*32,1.f);for(int y=0;y<32;++y)for(int x=0;x<64;++x){int c=x<32?0:(y<16?(x<48?1:2):3);depths[y*64+x]=(c==0||c==3)?.1f:.9f;}
 glTexImage2D(GL_TEXTURE_2D,0,gl::DepthComponent24,64,32,0,GL_DEPTH_COMPONENT,GL_FLOAT,depths.data());glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
 gl::GenVertexArrays(1,&vao);gl::BindVertexArray(vao);glDisable(GL_DEPTH_TEST);shader.usePass("Test");shader.setInt("shadowMap",0);shader.setBool("hasShadowMap",true);shader.setInt("shadowCascadeCount",4);shader.setVector4("shadowCascadeSplits",{20,100,500,4000});shader.setVector4("shadowCascadeBiasScales",{1,1,1,1});shader.setMatrix4("shadowCameraView",glm::mat4(1));shader.setFloat("shadowBias",.0002f);shader.setFloat("shadowStrength",1);shader.setInt("testCascade",-1);
 glm::mat4 matrix(0);matrix[0][0]=1;matrix[3]={0,0,.5f,1};for(int c=0;c<4;++c)shader.setMatrix4("shadowCascadeMatrices["+std::to_string(c)+"]",matrix);
 glm::mat4 uncovered=matrix;uncovered[3][0]=4;shader.setMatrix4("shadowCascadeMatrices[0]",uncovered);
 auto sample=[&](float depth,float x=0.f){shader.setFloat("testDepth",depth);shader.setFloat("testX",x);glDrawArrays(GL_TRIANGLES,0,3);float pixel[3];glReadPixels(32,32,1,1,GL_RGB,GL_FLOAT,pixel);require(glGetError()==GL_NO_ERROR,"Cascade shader sampling GL error");return pixel[0];};
 require(sample(10)<.01f&&sample(60)<.01f&&sample(200)<.01f&&sample(1000)>.99f,"Cascade distance selection or atlas addressing is wrong");
 require(std::abs(sample(480)-.5f)<.012f,"Cascade overlap is not blended");require(sample(4500)<.01f&&std::abs(sample(3825)-.5f)<.012f,"Final cascade fade fails");
 shader.setMatrix4("shadowCascadeMatrices[0]",matrix);
 // Reproduce the user's issue: the same covered shadow remains fine beyond
 // both the previous 16m cutoff and the old 20m split.
 for(float depth:{10.f,16.f,20.f,25.f,60.f,120.f})require(sample(depth)>.99f,"A covered near shadow drops to a coarse cascade by view depth");
 // Near coverage blends at its physical border, not an arbitrary camera depth.
 for(float x:{.8f,.9f,.94f,.96f,.98f,1.01f}){float v=sample(25,x);require(v>=0&&v<=1,"Near coverage blend invalid");}
 require(sample(25,.9f)>.99f&&sample(25,1.01f)<.01f&&sample(25,.965f)>.05f&&sample(25,.965f)<.95f,"Near footprint transition is not spatially blended");
 for(float x:{-.999f,.999f}){shader.setInt("testCascade",0);require(sample(10,x)>.99f,"Near PCF leaks across an atlas tile");shader.setInt("testCascade",1);require(sample(60,x)<.01f,"Far PCF leaks across an atlas tile");}shader.setInt("testCascade",-1);
 matrix[3][1]=-.5f;shader.setInt("shadowCascadeCount",1);shader.setMatrix4("lightSpaceMatrix",matrix);require(sample(10,-.5f)>.99f&&sample(10,.5f)<.01f,"Single map / prefab compatibility fails");
 // At 1.28 near texels from a hard edge, the near cascade must preserve
 // full shadow contrast rather than spreading the old six-tap kernel.
 shader.setInt("shadowCascadeCount",4);
 for(int y=0;y<32;++y)for(int x=0;x<32;++x)depths[y*64+x]=x<16?.1f:.9f;
 glTexImage2D(GL_TEXTURE_2D,0,gl::DepthComponent24,64,32,0,GL_DEPTH_COMPONENT,GL_FLOAT,depths.data());
 require(sample(10,-.08f)>.99f&&sample(10,.08f)<.01f,"Near shadow edge is unnecessarily blurred");
 {
  ShadowMap atlas(8192,4096),copy(8192,4096);
  for(int c=0;c<4;++c){auto scope=atlas.bindTile(c);GLint viewport[4];glGetIntegerv(GL_VIEWPORT,viewport);require(viewport[2]==(c==0?4096:2048)&&viewport[3]==viewport[2],"Actual cascade render resolution is wrong");glDepthRange(c*.1,c*.1+.2);glDrawArrays(GL_TRIANGLES,0,3);}
  glDepthRange(0,1);
  for(int c=0;c<4;++c){auto scope=copy.bindTile(c);copy.copyDepthFrom(atlas,c,2);const int x=c==0?8:4096+((c-1)%2)*2048+8,y=c==0?8:((c-1)/2)*2048+8;float depth=0;glReadPixels(x,y,1,1,GL_DEPTH_COMPONENT,GL_FLOAT,&depth);require(std::abs(depth-(c*.1f+.1f))<.0001f,"Atlas clear/copy damaged another cascade");}
 }
 glDeleteTextures(1,&texture);gl::DeleteVertexArrays(1,&vao);std::cout<<"PASS actual raster GLSL cascade selection, overlap blending, distance fade, mixed-resolution atlas edge isolation, sharp near filtering, full near viewport, tile copies and legacy lookup\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}



