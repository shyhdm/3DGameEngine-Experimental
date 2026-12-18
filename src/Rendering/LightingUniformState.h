#pragma once
#include "Rendering/OpenGL.h"
#include <array>
#include <map>
#include <string>
#include <vector>

namespace engine {
// Program uniforms are mutable even when two views use the same linked shaders.
// Record the post-link defaults once, then isolate only passes used by the preview.
class LightingUniformState {
    using GetFloat=void(APIENTRY*)(GLuint,GLint,GLfloat*);
    using GetInt=void(APIENTRY*)(GLuint,GLint,GLint*);
    GetFloat getFloat_=nullptr;
    GetInt getInt_=nullptr;
    struct Value {
        std::array<GLfloat,16> data{};
        GLint integer=0;
    };
    struct Entry {
        GLint location;
        GLenum type;
        Value initial,scene;
        void apply(const Value& value)const{
            const auto* v=value.data.data();
            switch(type){
            case GL_FLOAT:gl::Uniform1f(location,*v);break;
            case 0x8B50:gl::Uniform2fv(location,1,v);break;
            case 0x8B51:gl::Uniform3fv(location,1,v);break;
            case 0x8B52:gl::Uniform4fv(location,1,v);break;
            case 0x8B5C:gl::UniformMatrix4fv(location,1,GL_FALSE,v);break;
            default:gl::Uniform1i(location,value.integer);break;
            }
        }
    };
    struct Pass {std::vector<Entry> entries;bool touched=false;};
    std::map<GLuint,Pass> passes_;
    void read(GLuint program,const Entry& e,Value& value)const{
        if(e.type==GL_FLOAT||(e.type>=0x8B50&&e.type<=0x8B52)||e.type==0x8B5C)
            getFloat_(program,e.location,value.data.data());
        else getInt_(program,e.location,&value.integer);
    }
public:
    bool ready()const{return !passes_.empty();}
    void captureDefaults(const std::map<std::string,GLuint>& programs){
        getFloat_=reinterpret_cast<GetFloat>(glfwGetProcAddress("glGetUniformfv"));
        getInt_=reinterpret_cast<GetInt>(glfwGetProcAddress("glGetUniformiv"));
        if(!getFloat_||!getInt_)return;
        for(const auto& [key,program]:programs){
            auto& pass=passes_[program];
            GLint count=0,capacity=0;
            gl::GetProgramiv(program,gl::ActiveUniforms,&count);
            gl::GetProgramiv(program,gl::ActiveUniformMaxLength,&capacity);
            std::string buffer(size_t(capacity),'\0');
            for(GLint i=0;i<count;++i){
                GLsizei length=0;GLint elements=0;GLenum type=0;
                gl::GetActiveUniform(program,i,capacity,&length,&elements,&type,buffer.data());
                const auto name=buffer.substr(0,length);
                if(gl::GetUniformLocation(program,name.c_str())<0)continue;
                switch(type){
                case GL_FLOAT:case 0x8B50:case 0x8B51:case 0x8B52:case 0x8B5C: // vec2-4, mat4
                case GL_INT:case 0x8B56: // bool
                case 0x8B5E:case 0x8B5F:case 0x8B60:case 0x8DC1:case 0x8DC2:case 0x8DD8: // samplers
                    break;
                default:passes_.clear();return; // Unknown upload type: use dedicated programs.
                }
                for(int index=0;index<elements;++index){
                    auto element=name;
                    if(index){
                        auto offset=element.find("[0]");
                        if(offset==std::string::npos){passes_.clear();return;}
                        element.replace(offset,3,"["+std::to_string(index)+"]");
                    }
                    const auto loc=gl::GetUniformLocation(program,element.c_str());
                    if(loc<0)continue;
                    auto& entry=pass.entries.emplace_back(Entry{loc,type,{},{}});
                    read(program,entry,entry.initial);
                }
            }
        }
    }
    void enter(GLuint program){
        auto& pass=passes_.at(program);
        if(pass.touched)return;
        for(auto& e:pass.entries){
            read(program,e,e.scene);
            e.apply(e.initial);
        }
        pass.touched=true;
    }
    void restore()noexcept{
        for(auto& [program,pass]:passes_)if(pass.touched){
            gl::UseProgram(program);
            for(const auto& e:pass.entries)e.apply(e.scene);
            pass.touched=false;
        }
    }
};
}
