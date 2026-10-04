#pragma once
#include "Rendering/Material.h"
#include <fstream>
#include <array>
#include <cmath>
namespace engine {
// Offline diffuse convolution, GGX roughness mips and split-sum BRDF integration.
class EnvironmentLighting final {
public:
    explicit EnvironmentLighting(const std::filesystem::path& path) {
        gl::requireContext();
        std::ifstream file(path,std::ios::binary);if(!file)throw std::runtime_error("Cannot open environment: "+path.string());
        std::array<std::uint32_t,6> header{};file.read(reinterpret_cast<char*>(header.data()),sizeof(header));
        if(!file||header[0]!=0x4c424945||header[1]!=1||header[2]!=128||header[3]!=8||header[4]!=32||header[5]!=128)throw std::runtime_error("Invalid prefiltered environment: "+path.string());
        GLint active=0,cube=0,texture=0,alignment=0;
        glGetIntegerv(0x84E0,&active);glGetIntegerv(0x8514,&cube);glGetIntegerv(GL_TEXTURE_BINDING_2D,&texture);glGetIntegerv(GL_UNPACK_ALIGNMENT,&alignment);
        struct Restore {GLint active,cube,texture,alignment;~Restore(){gl::ActiveTexture(active);glBindTexture(0x8513,cube);glBindTexture(GL_TEXTURE_2D,texture);glPixelStorei(GL_UNPACK_ALIGNMENT,alignment);}} restore{active,cube,texture,alignment};
        glGenTextures(5,textures_.data());glPixelStorei(GL_UNPACK_ALIGNMENT,1);
        try {
            const auto read=[&](std::size_t count){std::vector<float> data(count);file.read(reinterpret_cast<char*>(data.data()),count*sizeof(float));if(!file)throw std::runtime_error("Truncated environment data.");for(auto x:data)if(!std::isfinite(x)||x<0)throw std::runtime_error("Invalid environment radiance.");return data;};
            glBindTexture(0x8513,textures_[0]);
            for(int face=0;face<6;++face){auto data=read(32*32*3);glTexImage2D(0x8515+face,0,0x881B,32,32,0,GL_RGB,GL_FLOAT,data.data());}
            cubeParameters(false);glTexParameteri(0x8513,0x813D,0);
            glBindTexture(0x8513,textures_[1]);
            for(int level=0;level<8;++level){const int size=128>>level;for(int face=0;face<6;++face){auto data=read(size*size*3);glTexImage2D(0x8515+face,level,0x881B,size,size,0,GL_RGB,GL_FLOAT,data.data());}}
            cubeParameters(true);glTexParameteri(0x8513,0x813D,7);
            auto data=read(128*128*2);glBindTexture(GL_TEXTURE_2D,textures_[2]);glTexImage2D(GL_TEXTURE_2D,0,0x822F,128,128,0,0x8227,GL_FLOAT,data.data());
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,gl::ClampToEdge);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,gl::ClampToEdge);
            if(file.peek()!=std::char_traits<char>::eof())throw std::runtime_error("Unexpected environment payload.");
            loadSheen(path.parent_path()/(path.stem().string()+".sheen.ibl"));
        }catch(...){glDeleteTextures(5,textures_.data());textures_={};throw;}
    }
    ~EnvironmentLighting(){glDeleteTextures(5,textures_.data());}
    EnvironmentLighting(const EnvironmentLighting&)=delete;EnvironmentLighting& operator=(const EnvironmentLighting&)=delete;
    void configure(Material& material) const {
        material.set("hasEnvironmentMap",true);material.set("environmentIrradiance",7);material.set("environmentSpecular",8);material.set("environmentBrdf",9);material.set("environmentMaxLod",7.f);material.set("environmentCharlie",27);material.set("environmentCharlieLut",28);material.set("charlieMaxLod",6.f);
    }
    void bind() const {
        GLint active=0;glGetIntegerv(0x84E0,&active);
        gl::ActiveTexture(gl::Texture0+7);glBindTexture(0x8513,textures_[0]);gl::BindSampler(7,0);
        gl::ActiveTexture(gl::Texture0+8);glBindTexture(0x8513,textures_[1]);gl::BindSampler(8,0);
        gl::ActiveTexture(gl::Texture0+9);glBindTexture(GL_TEXTURE_2D,textures_[2]);gl::BindSampler(9,0);
        gl::ActiveTexture(gl::Texture0+27);glBindTexture(0x8513,textures_[3]);gl::BindSampler(27,0);
        gl::ActiveTexture(gl::Texture0+28);glBindTexture(GL_TEXTURE_2D,textures_[4]);gl::BindSampler(28,0);gl::ActiveTexture(active);
        glEnable(0x884F); // Seamless filtering across cubemap faces (OpenGL 3.3).
    }
private:
    std::array<GLuint,5> textures_{};
    void loadSheen(const std::filesystem::path& path) {
        std::ifstream file(path,std::ios::binary);std::array<std::uint32_t,5> header{};file.read(reinterpret_cast<char*>(header.data()),sizeof(header));
        if(!file||header[0]!=0x4c424953||header[1]!=1||header[2]!=64||header[3]!=7||header[4]!=128)throw std::runtime_error("Invalid sheen environment: "+path.string());
        const auto read=[&](std::size_t count){std::vector<float> data(count);file.read(reinterpret_cast<char*>(data.data()),count*sizeof(float));if(!file)throw std::runtime_error("Truncated sheen environment.");for(float x:data)if(!std::isfinite(x)||x<0)throw std::runtime_error("Invalid sheen radiance.");return data;};
        glBindTexture(0x8513,textures_[3]);for(int level=0;level<7;++level){const int size=64>>level;for(int face=0;face<6;++face){auto data=read(size*size*3);glTexImage2D(0x8515+face,level,0x881B,size,size,0,GL_RGB,GL_FLOAT,data.data());}}cubeParameters(true);glTexParameteri(0x8513,0x813D,6);
        auto data=read(128*128*2);glBindTexture(GL_TEXTURE_2D,textures_[4]);glTexImage2D(GL_TEXTURE_2D,0,0x822F,128,128,0,0x8227,GL_FLOAT,data.data());glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,gl::ClampToEdge);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,gl::ClampToEdge);
        if(file.peek()!=std::char_traits<char>::eof())throw std::runtime_error("Unexpected sheen payload.");
    }
    static void cubeParameters(bool mipmaps){glTexParameteri(0x8513,GL_TEXTURE_MIN_FILTER,mipmaps?GL_LINEAR_MIPMAP_LINEAR:GL_LINEAR);glTexParameteri(0x8513,GL_TEXTURE_MAG_FILTER,GL_LINEAR);for(auto wrap:{GL_TEXTURE_WRAP_S,GL_TEXTURE_WRAP_T,0x8072})glTexParameteri(0x8513,wrap,gl::ClampToEdge);}
};
}
