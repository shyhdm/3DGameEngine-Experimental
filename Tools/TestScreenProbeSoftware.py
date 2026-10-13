from pathlib import Path
import subprocess
repo=Path(__file__).resolve().parent.parent
out=repo/'out/screen-probe-tests'
out.mkdir(parents=True,exist_ok=True)
common=(repo/'src/Rendering/Graphics/RenderCommon.h').read_text(encoding='utf-8')
layout=common[common.index('struct ScreenProbeLayout {'):common.index('struct VolumetricFogSettings')]
code=r'''
#include "Rendering/Shader.h"
#include <iostream>
#include <cmath>
void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
std::string read(const std::filesystem::path& path){std::ifstream file(path);require(bool(file),"shader not found");std::ostringstream source;source<<file.rdbuf();return source.str();}
'''+layout+r'''
int main(int argc,char** argv)try{
    require(argc==2,"repo path required");std::filesystem::path repo(argv[1]);
    require(glfwInit()==GLFW_TRUE,"GLFW unavailable");glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,3);glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);
    auto* window=glfwCreateWindow(64,64,"Screen probe regression",nullptr,nullptr);require(window!=nullptr,"OpenGL context unavailable");glfwMakeContextCurrent(window);
    {
    using namespace engine;gl::initialize();std::cout<<"OpenGL: "<<glGetString(GL_VERSION)<<"\n";
    Shader probes;probes.loadSource("#define ENABLE_NEE_GI 1\n"+read(repo/"Assets/Shaders/RayTracing/GI/RayProbeGI.glsl")+"\n"+read(repo/"Assets/Shaders/RayTracing/GI/RayLightSampling.glsl"),{"Indirect","IndirectBasic","IndirectClassic","ProbeResolve","ProbeResolveBasic","ProbeResolveClassic"},"Screen probe software variants");
    Shader world(repo/"Assets/Shaders/RayTracing/GI/RayWorldCache.glsl");
    std::cout<<"Six software GI variants and world-cache program linked; PASS\n";
    Shader fixture;fixture.loadSource(R"GLSL(
    #if defined(VERTEX_SHADER)
    void main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);gl_Position=vec4(p*2-1,0,1);}
    #endif
    #if defined(FRAGMENT_SHADER)
    uniform int bank;
    layout(location=0) out vec4 a;layout(location=1) out vec4 b;layout(location=2) out vec4 c;layout(location=3) out vec4 d;layout(location=4) out vec4 e;layout(location=5) out vec4 f;layout(location=6) out vec4 g;
    void main(){a=vec4(10+100*bank);b=vec4(20+100*bank);c=vec4(30+100*bank);d=vec4(40+100*bank);e=vec4(50+100*bank);f=vec4(60+100*bank);g=vec4(70+100*bank);}
    #endif
    )GLSL");
    constexpr int width=97,height=101;ScreenProbeLayout layout(width,height,true);require(layout.components==6,"missing dependency components");
    GLuint vao=0;gl::GenVertexArrays(1,&vao);gl::BindVertexArray(vao);
    GLuint fbos[2]{};gl::GenFramebuffers(2,fbos);gl::BindFramebuffer(gl::Framebuffer,fbos[0]);
    GLenum outputs[]={0x8CE0,0x8CE1,0x8CE2,0x8CE3,0x8CE4,0x8CE5,0x8CE6};GLuint targets[7]{};glGenTextures(7,targets);
    for(int i=0;i<7;++i){glBindTexture(GL_TEXTURE_2D,targets[i]);glTexImage2D(GL_TEXTURE_2D,0,0x8814,width,height,0,GL_RGBA,GL_FLOAT,nullptr);gl::FramebufferTexture2D(gl::Framebuffer,outputs[i],GL_TEXTURE_2D,targets[i],0);}
    gl::DrawBuffers(7,outputs);require(gl::CheckFramebufferStatus(gl::Framebuffer)==gl::FramebufferComplete,"seven-output GI framebuffer incomplete");
    GLuint atlas=0;glGenTextures(1,&atlas);gl::ActiveTexture(gl::Texture0+5);glBindTexture(0x8C1A,atlas);
    std::vector<glm::vec4> data(width*height*layout.layers(),glm::vec4(0));
    for(int i=0;i<width*height;++i){for(int bank=0;bank<2;++bank){data[(bank*6)*width*height+i]=glm::vec4(0,0,0,1);data[(bank*6+1)*width*height+i]=glm::vec4(0,1,0,.5);data[(bank*6+2)*width*height+i]=glm::vec4(0,1,0,17);}data[4*width*height+i]=glm::vec4(2,3,4,1);}
    gl::TexImage3D(0x8C1A,0,0x8814,width,height,layout.layers(),0,GL_RGBA,GL_FLOAT,data.data());glTexParameteri(0x8C1A,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(0x8C1A,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    const int attachments[]={1,3,4,0,5,6};
    for(int bank=0;bank<2;++bank){fixture.use();fixture.setInt("bank",bank);glViewport(0,0,layout.columns,layout.rows);glDrawArrays(GL_TRIANGLES,0,3);
        glBindTexture(0x8C1A,atlas);for(int c=0;c<6;++c){auto dest=layout.address(bank,c);glReadBuffer(outputs[attachments[c]]);gl::CopyTexSubImage3D(0x8C1A,0,dest.x,dest.y,dest.z,0,0,layout.columns,layout.rows);}}
    glGetTexImage(0x8C1A,0,GL_RGBA,GL_FLOAT,data.data());
    for(int bank=0;bank<2;++bank)for(int c=0;c<6;++c){auto dest=layout.address(bank,c);auto value=data[dest.z*width*height+dest.y*width+dest.x];require(value.x==float(10*(attachments[c]+1)+100*bank),"dependency atlas bank/component mismatch");}
    std::cout<<"Seven-output framebuffer and six-component odd-size atlas, both banks; PASS\n";
    GLuint cache=0;glGenTextures(1,&cache);gl::ActiveTexture(gl::Texture0+6);glBindTexture(0x8C1A,cache);std::vector<glm::vec4> entries(256*256*5,glm::vec4(0));gl::TexImage3D(0x8C1A,0,0x8814,256,256,5,0,GL_RGBA,GL_FLOAT,entries.data());glTexParameteri(0x8C1A,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(0x8C1A,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    gl::BindFramebuffer(gl::Framebuffer,fbos[1]);for(int i=0;i<5;++i)gl::FramebufferTextureLayer(gl::Framebuffer,outputs[i],cache,0,i);gl::DrawBuffers(5,outputs);require(gl::CheckFramebufferStatus(gl::Framebuffer)==gl::FramebufferComplete,"world dependency framebuffer incomplete");
    world.use();world.setInt("surfaces",5);world.setVector2("viewport",{width,height});world.setInt("guideBank",0);world.setInt("baseLayer",15);world.setInt("frameIndex",30);world.setFloat("cacheEpoch",1);
    gl::ActiveTexture(gl::Texture0+5);glBindTexture(0x8C1A,atlas);glViewport(0,0,256,256);glDrawArrays(GL_POINTS,0,layout.columns*layout.rows);gl::ActiveTexture(gl::Texture0+6);glBindTexture(0x8C1A,cache);glGetTexImage(0x8C1A,0,GL_RGBA,GL_FLOAT,entries.data());
    unsigned slot=(8u*1597334677u)&65535u;require(entries[slot].w==30,"world cache position stamp missing");require(entries[2*65536+slot].x==2&&entries[2*65536+slot].w==1,"world cache surface/radiance schema changed");require(entries[3*65536+slot].x==60&&entries[4*65536+slot].x==70,"world cache lost dependency bounds");
    require(glGetError()==GL_NO_ERROR,"OpenGL error in dependency storage");std::cout<<"Actual software world-cache write preserves dependency envelopes; PASS\n";
    glDeleteTextures(7,targets);glDeleteTextures(1,&atlas);glDeleteTextures(1,&cache);gl::DeleteFramebuffers(2,fbos);gl::DeleteVertexArrays(1,&vao);
    }
    glfwDestroyWindow(window);glfwTerminate();return 0;
}catch(const std::exception& error){std::cerr<<error.what()<<"\n";return 1;}
'''
(out/'software.cpp').write_text(code,encoding='utf-8')
vcpkg=repo/'out/build/windows-release/vcpkg_installed/x64-windows-static'
subprocess.run(['cl','/nologo','/std:c++20','/EHsc','/O2','/MT','/utf-8',str(out/'software.cpp'),'/I'+str(repo/'src'),'/I'+str(vcpkg/'include'),'/Fo'+str(out/'software.obj'),'/Fe'+str(out/'software.exe'),'/link','/LIBPATH:'+str(vcpkg/'lib'),'glfw3.lib','opengl32.lib','user32.lib','gdi32.lib','shell32.lib'],check=True)
subprocess.run([str(out/'software.exe'),str(repo)],check=True)
