#include "Core/Window.h"
#include "Rendering/Shader.h"
#include <fstream>
#include <iostream>
#include <vector>
#include <bit>
#include <random>
#include <cmath>
using namespace engine;
void require(bool ok,const char* reason){if(!ok)throw std::runtime_error(reason);}
std::string read(const std::filesystem::path& p){std::ifstream f(p,std::ios::binary);require(bool(f),"Missing test input");return {std::istreambuf_iterator<char>(f),{}};}
int main(int argc,char** argv)try{
    require(argc==2,"Assets root required");std::filesystem::path assets=argv[1];
    auto bytes=read(assets/"Textures/STBN/stbn_vec2_128x128x64.rgba8.bin");require(bytes.size()==4194304,"Invalid STBN size");
    std::string helper;
    for(auto relative:{"RayTracing/GI/RayProbeGI.glsl","RayTracing/Tracing/RayReflections.glsl"}){
        auto source=read(assets/"Shaders"/relative);auto start=source.find("uint randomState;");auto end=source.find("mat3 basis(vec3 n){",start);
        require(start!=std::string::npos&&end!=std::string::npos,"Missing production sampler");auto block=source.substr(start,end-start);
        if(helper.empty())helper=block;else require(helper==block,"GI/reflection samplers diverged");
    }
    WindowConfig config;config.width=128;config.height=128;config.visible=false;config.vsync=false;Window window(config);
    Shader shader;shader.loadSource(std::string(R"(
        #if defined(VERTEX_SHADER)
        void main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);gl_Position=vec4(p*2-1,0,1);}
        #else
        uniform usamplerBuffer samples;uniform int frame,stream,fresh;out vec4 color;
        uvec4 textureAt(int index){return texelFetch(samples,index);}
        vec4 dataFloat(int index){return uintBitsToFloat(textureAt(index));}
        int frameNumber(){return frame;}
    )")+helper+R"(
        void main(){randomState=1u;beginRaySamples(ivec2(gl_FragCoord.xy),uint(stream));rayBlueSample=uint(fresh);vec2 sampleUV=raySample2();color=vec4(sampleUV,raySample1(),1);}
        #endif
    )");
    GLuint buffer=0,texture=0,vao=0,fbo=0,color=0;gl::GenBuffers(1,&buffer);glGenTextures(1,&texture);gl::GenVertexArrays(1,&vao);gl::GenFramebuffers(1,&fbo);glGenTextures(1,&color);
    std::vector<uint32_t> packed(96*4+bytes.size()/4);std::memcpy(packed.data()+96*4,bytes.data(),bytes.size());packed[95*4]=std::bit_cast<uint32_t>(96.f);
    gl::ActiveTexture(gl::Texture0);gl::BindBuffer(0x8C2A,buffer);gl::BufferData(0x8C2A,packed.size()*4,packed.data(),0x88E4);glBindTexture(0x8C2A,texture);gl::TexBuffer(0x8C2A,0x8D70,buffer);
    glBindTexture(GL_TEXTURE_2D,color);glTexImage2D(GL_TEXTURE_2D,0,0x8814,128,128,0,GL_RGBA,GL_FLOAT,nullptr);gl::BindFramebuffer(gl::Framebuffer,fbo);gl::FramebufferTexture2D(gl::Framebuffer,0x8CE0,GL_TEXTURE_2D,color,0);glDrawBuffer(0x8CE0);glReadBuffer(0x8CE0);require(gl::CheckFramebufferStatus(gl::Framebuffer)==gl::FramebufferComplete,"Incomplete sampler target");
    glViewport(0,0,128,128);glDisable(GL_BLEND);glDisable(GL_DEPTH_TEST);glDisable(0x8DB9);gl::BindVertexArray(vao);shader.use();shader.setInt("samples",0);
    std::vector<float> pixels(128*128*4);double blueError=0,whiteError=0;std::mt19937 random(19);std::uniform_real_distribution<double> uniform(0,1);
    auto expected=[&](int x,int y,int f,int d,int sample,int channel){unsigned xx=(x+unsigned(d)*37)&127,yy=(y+unsigned(d)*73)&127,slice=(f+sample*19+d*17)&63;return (float(static_cast<unsigned char>(bytes[((slice*128+yy)*128+xx)*4+channel]))+.5f)/256;};
    for(int test=0;test<21;++test){int frame=test<16?test:test==16?63:test==17?64:12345,stream=test<18?0:test==18?8:32,fresh=test==20?3:0;
        shader.setInt("frame",frame);shader.setInt("stream",stream);shader.setInt("fresh",fresh);glDrawArrays(GL_TRIANGLES,0,3);glReadPixels(0,0,128,128,GL_RGBA,GL_FLOAT,pixels.data());
        for(int y=0;y<128;++y)for(int x=0;x<128;++x){auto i=(y*128+x)*4;require(pixels[i]==expected(x,y,frame,stream,fresh,0)&&pixels[i+1]==expected(x,y,frame,stream,fresh,1)&&pixels[i+2]==expected(x,y,frame,stream+1,fresh,0),"GPU sample decode/stream/frame mismatch");}
        if(test<16)for(int y=0;y<128;y+=8)for(int x=0;x<128;x+=8){double blue=0,white=0;for(int j=0;j<8;++j)for(int i=0;i<8;++i){blue+=pixels[((y+j)*128+x+i)*4];white+=uniform(random);}blueError+=std::pow(blue/64-.5,2);whiteError+=std::pow(white/64-.5,2);}
    }
    require(blueError<whiteError*.5,"STBN failed to reduce low-frequency sample error");
    // A zero header must use the existing PCG stream and never address the table.
    packed[95*4]=0;gl::BindBuffer(0x8C2A,buffer);gl::BufferSubData(0x8C2A,95*16,16,packed.data()+95*4);glDrawArrays(GL_TRIANGLES,0,3);glReadPixels(0,0,128,128,GL_RGBA,GL_FLOAT,pixels.data());
    uint32_t state=1;auto pcg=[&](){state=state*747796405u+2891336453u;uint32_t word=((state>>((state>>28u)+4u))^state)*277803737u;return float((word>>22u)^word)/4294967296.f;};float u=pcg(),v=pcg(),w=pcg();
    require(std::abs(pixels[0]-u)<1e-6&&std::abs(pixels[1]-v)<1e-6&&std::abs(pixels[2]-w)<1e-6,"Missing-asset fallback mismatch");require(glGetError()==GL_NO_ERROR,"Sampler produced GL error");
    std::cout<<"PASS: production GPU STBN decode, frame wrap, dimension/fresh-path separation, PCG fallback\nPASS: 8x8 filtered sampling error ratio="<<blueError/whiteError<<" (STBN/white noise)\n";
    gl::DeleteBuffers(1,&buffer);glDeleteTextures(1,&texture);glDeleteTextures(1,&color);gl::DeleteFramebuffers(1,&fbo);gl::DeleteVertexArrays(1,&vao);
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
