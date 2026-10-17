#pragma once
#include "Rendering/OpenGL.h"
#include <array>
#include <fstream>
#include <sstream>
#include <filesystem>
#include <glm/glm.hpp>
namespace engine {
// Optional OpenGL compute support. The raster renderer still works on GL 3.3.
class GpuCompute final {
public:
    template<class T>static T load(const char* name){auto p=reinterpret_cast<T>(glfwGetProcAddress(name));if(!p)throw std::runtime_error(std::string("Missing GPU compute entry: ")+name);return p;}
    static bool supported(){GLint major=0,minor=0;glGetIntegerv(0x821B,&major);glGetIntegerv(0x821C,&minor);return major>4||(major==4&&minor>=3)||(glfwExtensionSupported("GL_ARB_compute_shader")&&glfwExtensionSupported("GL_ARB_shader_storage_buffer_object")&&glfwExtensionSupported("GL_ARB_shading_language_420pack")&&glfwExtensionSupported("GL_ARB_gpu_shader5"));}
    static void bind(GLuint slot,GLuint buffer){load<void(APIENTRY*)(GLenum,GLuint,GLuint)>("glBindBufferBase")(0x90D2,slot,buffer);}
    static void barrier(){load<void(APIENTRY*)(GLbitfield)>("glMemoryBarrier")(0x2000|0x8|0x200);}
    static void dispatch(GLuint groups){load<void(APIENTRY*)(GLuint,GLuint,GLuint)>("glDispatchCompute")(groups,1,1);}
    struct State {
        GLint program=0,buffer=0;std::array<GLint,5> indexed{};
        State(){glGetIntegerv(gl::CurrentProgram,&program);glGetIntegerv(0x90D3,&buffer);auto get=load<void(APIENTRY*)(GLenum,GLuint,GLint*)>("glGetIntegeri_v");for(GLuint i=0;i<indexed.size();++i)get(0x90D3,i,&indexed[i]);}
        ~State(){for(GLuint i=0;i<indexed.size();++i)bind(i,GLuint(indexed[i]));gl::BindBuffer(0x90D2,GLuint(buffer));gl::UseProgram(GLuint(program));}
    };
    ~GpuCompute(){if(program_)gl::DeleteProgram(program_);}
    GpuCompute()=default;GpuCompute(const GpuCompute&)=delete;
    void source(std::string source){
        GLint major=0,minor=0;glGetIntegerv(0x821B,&major);glGetIntegerv(0x821C,&minor);
        if(major<4||(major==4&&minor<3)){
            // The engine keeps its GL 3.3 context. Use the equivalent ARB
            // interfaces when available rather than raising its minimum version.
            const auto end=source.find('\n');if(end==std::string::npos)throw std::runtime_error("Missing compute shader version");
            source.replace(0,end,"#version 330\n#extension GL_ARB_compute_shader : require\n#extension GL_ARB_shader_storage_buffer_object : require\n#extension GL_ARB_shading_language_420pack : require\n#extension GL_ARB_gpu_shader5 : require");
        }
        GLuint shader=gl::CreateShader(0x91B9);const char* code=source.c_str();gl::ShaderSource(shader,1,&code,nullptr);gl::CompileShader(shader);GLint ok=0;gl::GetShaderiv(shader,gl::CompileStatus,&ok);
        if(!ok){std::array<char,4096> log{};gl::GetShaderInfoLog(shader,GLsizei(log.size()),nullptr,log.data());gl::DeleteShader(shader);throw std::runtime_error(std::string("GPU compute compile: ")+log.data());}
        GLuint program=gl::CreateProgram();gl::AttachShader(program,shader);gl::LinkProgram(program);gl::DeleteShader(shader);gl::GetProgramiv(program,gl::LinkStatus,&ok);
        if(!ok){std::array<char,4096> log{};gl::GetProgramInfoLog(program,GLsizei(log.size()),nullptr,log.data());gl::DeleteProgram(program);throw std::runtime_error(std::string("GPU compute link: ")+log.data());}
        if(program_)gl::DeleteProgram(program_);program_=program;
    }
    static std::string read(const std::filesystem::path& path){std::ifstream file(path);if(!file)throw std::runtime_error("Missing GPU compute shader: "+path.string());std::ostringstream out;out<<file.rdbuf();return out.str();}
    void use()const{gl::UseProgram(program_);}
    void config(glm::uvec4 value)const{load<void(APIENTRY*)(GLint,GLsizei,const GLuint*)>("glUniform4uiv")(gl::GetUniformLocation(program_,"gpuConfig"),1,&value.x);}
    GLuint program()const{return program_;}
private:GLuint program_=0;
};
}
