#include "Rendering/OpenGL.h"
#include <cassert>
static GLFWwindow* testContext=reinterpret_cast<GLFWwindow*>(1);
static bool extension=true;static float limit=16,lastTexture=0;static int lastSampler=0,queries=0,textureCalls=0,samplerCalls=0;
static GLFWwindow* current(){return testContext;}
static int attribute(GLFWwindow*,int){return 3;}
static int supported(const char*){return extension;}
static void fakeMaximum(GLenum,GLfloat* out){++queries;*out=limit;}
static void parameter(GLenum,GLenum name,GLfloat value){assert(name==0x84FE);++textureCalls;lastTexture=value;}
static void APIENTRY sampler(GLuint,GLenum name,GLint value){assert(name==0x84FE);++samplerCalls;lastSampler=value;}
#define glfwGetCurrentContext current
#define glfwGetWindowAttrib attribute
#define glfwExtensionSupported supported
#define glGetFloatv ::fakeMaximum
#define glTexParameterf parameter
#include "Rendering/TextureFiltering.h"
int main(){
    using engine::TextureFiltering;
    engine::gl::SamplerParameteri=sampler;
    for(int level:{1,2,4,8,16}){
        TextureFiltering::setLevel(level);TextureFiltering::applyBound(GL_TEXTURE_2D);TextureFiltering::applyBound(0x8C1A);TextureFiltering::applySampler(7);
        assert(lastTexture==level&&lastSampler==level&&TextureFiltering::effective()==level);
    }
    assert(queries==1);
    TextureFiltering::applyBound(GL_TEXTURE_2D,false);TextureFiltering::applySampler(7,false);assert(lastTexture==1&&lastSampler==1);
    testContext=reinterpret_cast<GLFWwindow*>(2);limit=4;assert(TextureFiltering::effective()==4);TextureFiltering::applyBound(GL_TEXTURE_2D);assert(lastTexture==4);
    testContext=reinterpret_cast<GLFWwindow*>(3);extension=false;const int oldTexture=textureCalls,oldSampler=samplerCalls;
    TextureFiltering::applyBound(GL_TEXTURE_2D);TextureFiltering::applySampler(7);assert(TextureFiltering::effective()==1&&textureCalls==oldTexture&&samplerCalls==oldSampler);
    TextureFiltering::setLevel(-1);assert(TextureFiltering::requested()==1);TextureFiltering::setLevel(99);assert(TextureFiltering::requested()==16);
}
