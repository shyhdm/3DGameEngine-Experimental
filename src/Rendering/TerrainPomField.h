#pragma once
#include "Rendering/TerrainPomFieldData.h"
#include "Rendering/Graphics/GpuBuffer.h"
#include "Rendering/Shader.h"
namespace engine {
class TerrainPomField final {
public:
    TerrainPomFieldData data;
    ~TerrainPomField(){if(texture_)glDeleteTextures(1,&texture_);}
    void bind(Shader& shader) {
        const bool ready=data.nodes.size()>=2&&!data.heights.empty();shader.setBool("terrainPomFieldEnabled",ready);if(!ready)return;
        GLint active=0;glGetIntegerv(0x84E0,&active);
        struct Restore {GLint value;~Restore(){gl::ActiveTexture(value);}} restore{active};
        if(uploaded_!=data.revision){
            const auto packed=data.packed();GLint maximum=0;glGetIntegerv(0x8C2B,&maximum);
            if(packed.size()>std::size_t(maximum))throw std::length_error("POM world field exceeds texture buffer capacity");
            field_.Upload(packed.data(),packed.size()*sizeof(glm::vec4));uploaded_=data.revision;
        }
        if(!texture_)glGenTextures(1,&texture_);
        gl::ActiveTexture(gl::Texture0+45);glBindTexture(0x8C2A,texture_);gl::TexBuffer(0x8C2A,0x8814,field_.id());gl::BindSampler(45,0);
        shader.setInt("terrainPomField",45);shader.setInt("terrainPomHeightOffset",int(data.nodes.size()));shader.setVector4("terrainPomFieldBounds",data.bounds);
    }
private:
    GpuBuffer field_;GLuint texture_=0;std::uint64_t uploaded_=0;
};
}
