#pragma once
#include "Rendering/Material.h"
#include <fstream>
#include <array>
#include <cmath>
#include <functional>
#include "Rendering/SkyboxRenderer.h"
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
            loadSheen(path.parent_path()/(path.stem().string()+".sheen.ibl"),data);
        }catch(...){glDeleteTextures(5,textures_.data());textures_={};throw;}
    }
    ~EnvironmentLighting(){LiveFiles::forget(this);glDeleteTextures(5,textures_.data());if(filterFbo_)gl::DeleteFramebuffers(1,&filterFbo_);if(filterVao_)gl::DeleteVertexArrays(1,&filterVao_);}
    EnvironmentLighting(const EnvironmentLighting&)=delete;EnvironmentLighting& operator=(const EnvironmentLighting&)=delete;
    void update(SkyboxRenderer& sky,glm::vec3 sun,const std::filesystem::path& shaderPath){
        const GLuint source=sky.texture(sun);if(sourceRevision_==sky.revision())return;
        GLint active,cube,draw,read,program,vao,viewport[4],polygon[2],sampler,pack;GLboolean colors[4];
        glGetIntegerv(0x84E0,&active);gl::ActiveTexture(gl::Texture0);glGetIntegerv(0x8514,&cube);glGetIntegerv(0x8919,&sampler);glGetIntegerv(0x8CA6,&draw);glGetIntegerv(0x8CAA,&read);glGetIntegerv(gl::CurrentProgram,&program);glGetIntegerv(0x85B5,&vao);glGetIntegerv(GL_VIEWPORT,viewport);glGetIntegerv(GL_POLYGON_MODE,polygon);glGetIntegerv(GL_PACK_ALIGNMENT,&pack);glGetBooleanv(GL_COLOR_WRITEMASK,colors);
        const std::array<GLenum,6> flags{GL_DEPTH_TEST,GL_BLEND,GL_CULL_FACE,GL_SCISSOR_TEST,0x8DB9,0x884F};std::array<GLboolean,6> enabled{};for(int i=0;i<6;++i){enabled[i]=glIsEnabled(flags[i]);glDisable(flags[i]);}
        struct Restore{std::function<void()> restore;~Restore(){restore();}} restore{[&]{gl::BindFramebuffer(0x8CA9,draw);gl::BindFramebuffer(0x8CA8,read);gl::UseProgram(program);gl::BindVertexArray(vao);gl::ActiveTexture(gl::Texture0);glBindTexture(0x8513,cube);gl::BindSampler(0,sampler);gl::ActiveTexture(active);glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);glPolygonMode(GL_FRONT_AND_BACK,polygon[0]);glColorMask(colors[0],colors[1],colors[2],colors[3]);glPixelStorei(GL_PACK_ALIGNMENT,pack);for(int i=0;i<6;++i)if(enabled[i])glEnable(flags[i]);else glDisable(flags[i]);}};
        if(!filter_){LiveFiles::watch(this,shaderPath,[this]{sourceRevision_=0;});filter_=std::make_unique<Shader>(shaderPath);gl::GenFramebuffers(1,&filterFbo_);gl::GenVertexArrays(1,&filterVao_);}
        glEnable(0x884F);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);glPolygonMode(GL_FRONT_AND_BACK,GL_FILL);glPixelStorei(GL_PACK_ALIGNMENT,1);
        gl::BindFramebuffer(gl::Framebuffer,filterFbo_);glDrawBuffer(0x8CE0);glReadBuffer(0x8CE0);gl::BindVertexArray(filterVao_);gl::BindSampler(0,0);glBindTexture(0x8513,source);filter_->use();filter_->setInt("sourceSky",0);
        sky.configureSkyGrade(*filter_);
        const std::array<int,3> slots{0,1,3},sizes{32,128,64},levels{1,8,7};
        for(int mode=0;mode<3;++mode){filter_->setInt("mode",mode);for(int level=0;level<levels[mode];++level){const int size=sizes[mode]>>level;glViewport(0,0,size,size);filter_->setFloat("roughness",levels[mode]==1?0.f:float(level)/float(levels[mode]-1));for(int face=0;face<6;++face){gl::FramebufferTexture2D(gl::Framebuffer,0x8CE0,0x8515+face,textures_[slots[mode]],level);if(gl::CheckFramebufferStatus(gl::Framebuffer)!=0x8CD5)throw std::runtime_error("Environment filter framebuffer incomplete");filter_->setInt("face",face);glDrawArrays(GL_TRIANGLES,0,3);}}}
        sourceRevision_=sky.revision();++revision_;
    }
    const auto& filtered(){
        if(filteredRevision_==revision_)return filtered_;
        // Hardware/raster rendering uses GPU textures. Read CPU copies only
        // when the ray texture table requests a changed environment, after all
        // convolution draws have been queued (not once per rendered face).
        GLint active,cube,pack,pbo;glGetIntegerv(0x84E0,&active);gl::ActiveTexture(gl::Texture0);glGetIntegerv(0x8514,&cube);glGetIntegerv(GL_PACK_ALIGNMENT,&pack);glGetIntegerv(0x88ED,&pbo);
        struct Restore{std::function<void()> restore;~Restore(){restore();}} restore{[&]{gl::BindBuffer(0x88EB,pbo);glPixelStorei(GL_PACK_ALIGNMENT,pack);glBindTexture(0x8513,cube);gl::ActiveTexture(active);}};
        gl::BindBuffer(0x88EB,0);glPixelStorei(GL_PACK_ALIGNMENT,1);
        std::array<std::vector<glm::vec4>,3> next;const std::array<int,3> slots{0,1,3},sizes{32,128,64},levels{1,8,7};
        for(int mode=0;mode<3;++mode){glBindTexture(0x8513,textures_[slots[mode]]);for(int level=0;level<levels[mode];++level){const int size=sizes[mode]>>level;for(int face=0;face<6;++face){const auto start=next[mode].size();next[mode].resize(start+size*size);glGetTexImage(0x8515+face,level,GL_RGBA,GL_FLOAT,next[mode].data()+start);}}}
        filtered_=std::move(next);filteredRevision_=revision_;return filtered_;
    }
    GLuint irradianceMap()const{return textures_[0];}
    std::uint64_t revision()const{return revision_;}
    static void configure(Material& material) {
        material.set("hasEnvironmentMap",true);material.set("environmentIrradiance",7);material.set("environmentSpecular",8);material.set("environmentBrdf",9);material.set("environmentMaxLod",7.f);material.set("environmentCharlie",27);material.set("environmentCharlieLut",9);material.set("charlieMaxLod",6.f);
    }
    void bind() const {
        GLint active=0;glGetIntegerv(0x84E0,&active);
        gl::ActiveTexture(gl::Texture0+7);glBindTexture(0x8513,textures_[0]);gl::BindSampler(7,0);
        gl::ActiveTexture(gl::Texture0+8);glBindTexture(0x8513,textures_[1]);gl::BindSampler(8,0);
        gl::ActiveTexture(gl::Texture0+9);glBindTexture(GL_TEXTURE_2D,textures_[2]);gl::BindSampler(9,0);
        gl::ActiveTexture(gl::Texture0+27);glBindTexture(0x8513,textures_[3]);gl::BindSampler(27,0);
        gl::ActiveTexture(active);
        glEnable(0x884F); // Seamless filtering across cubemap faces (OpenGL 3.3).
    }
private:
    std::array<GLuint,5> textures_{};
    std::unique_ptr<Shader> filter_;GLuint filterFbo_=0,filterVao_=0;std::uint64_t sourceRevision_=0,revision_=0,filteredRevision_=0;std::array<std::vector<glm::vec4>,3> filtered_;
    void loadSheen(const std::filesystem::path& path,const std::vector<float>& specularBrdf) {
        std::ifstream file(path,std::ios::binary);std::array<std::uint32_t,5> header{};file.read(reinterpret_cast<char*>(header.data()),sizeof(header));
        if(!file||header[0]!=0x4c424953||header[1]!=1||header[2]!=64||header[3]!=7||header[4]!=128)throw std::runtime_error("Invalid sheen environment: "+path.string());
        const auto read=[&](std::size_t count){std::vector<float> data(count);file.read(reinterpret_cast<char*>(data.data()),count*sizeof(float));if(!file)throw std::runtime_error("Truncated sheen environment.");for(float x:data)if(!std::isfinite(x)||x<0)throw std::runtime_error("Invalid sheen radiance.");return data;};
        glBindTexture(0x8513,textures_[3]);for(int level=0;level<7;++level){const int size=64>>level;for(int face=0;face<6;++face){auto data=read(size*size*3);glTexImage2D(0x8515+face,level,0x881B,size,size,0,GL_RGB,GL_FLOAT,data.data());}}cubeParameters(true);glTexParameteri(0x8513,0x813D,6);
        auto data=read(128*128*2);std::vector<glm::vec4> combined(128*128);
        for(std::size_t i=0;i<combined.size();++i)combined[i]={specularBrdf[i*2],specularBrdf[i*2+1],data[i*2],data[i*2+1]};
        // RG: GGX, BA: Charlie. Keep caustic texture unit 28 independent.
        glBindTexture(GL_TEXTURE_2D,textures_[2]);glTexImage2D(GL_TEXTURE_2D,0,0x881A,128,128,0,GL_RGBA,GL_FLOAT,combined.data());glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,gl::ClampToEdge);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,gl::ClampToEdge);
        if(file.peek()!=std::char_traits<char>::eof())throw std::runtime_error("Unexpected sheen payload.");
    }
    static void cubeParameters(bool mipmaps){glTexParameteri(0x8513,GL_TEXTURE_MIN_FILTER,mipmaps?GL_LINEAR_MIPMAP_LINEAR:GL_LINEAR);glTexParameteri(0x8513,GL_TEXTURE_MAG_FILTER,GL_LINEAR);for(auto wrap:{GL_TEXTURE_WRAP_S,GL_TEXTURE_WRAP_T,0x8072})glTexParameteri(0x8513,wrap,gl::ClampToEdge);}
};
}
