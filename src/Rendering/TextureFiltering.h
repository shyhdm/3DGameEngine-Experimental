#pragma once
#include "Rendering/OpenGL.h"
#include <algorithm>

namespace engine {
class TextureFiltering final {
public:
    static void setLevel(int value){requested_=value>=16?16:value>=8?8:value>=4?4:value>=2?2:1;}
    static int requested(){return requested_;}
    static int maximum(){
        const auto context=glfwGetCurrentContext();
        if(context!=context_){
            context_=context;maximum_=1;
            if(context){const int major=glfwGetWindowAttrib(context,GLFW_CONTEXT_VERSION_MAJOR),minor=glfwGetWindowAttrib(context,GLFW_CONTEXT_VERSION_MINOR);
                supported_=major>4||(major==4&&minor>=6)||glfwExtensionSupported("GL_ARB_texture_filter_anisotropic")||glfwExtensionSupported("GL_EXT_texture_filter_anisotropic");
                if(supported_){GLfloat value=1;glGetFloatv(0x84FF,&value);maximum_=std::max(1,int(value));}
            }else supported_=false;
        }
        return maximum_;
    }
    static int effective(){return std::min(requested_,maximum());}
    static void applyBound(GLenum target,bool eligible=true){const int level=effective();if(supported_)glTexParameterf(target,0x84FE,eligible?float(level):1.f);}
    static void applySampler(GLuint sampler,bool eligible=true){const int level=effective();if(supported_)gl::SamplerParameteri(sampler,0x84FE,eligible?level:1);}
private:
    inline static int requested_=8,maximum_=1;
    inline static bool supported_=false;
    inline static GLFWwindow* context_=nullptr;
};
}
