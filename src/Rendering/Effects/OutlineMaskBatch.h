#pragma once
#include "Rendering/Mesh.h"
#include "Rendering/Graphics/GpuBuffer.h"

namespace engine {
// Selection ignores materials. Keep local vertices cached and let each mesh
// retain its own clip transform, so moving parts do not require geometry baking.
class OutlineMaskBatch final {
public:
    ~OutlineMaskBatch(){if(vao_)gl::DeleteVertexArrays(1,&vao_);if(texture_)glDeleteTextures(1,&texture_);}
    bool prepare(std::span<const std::pair<const Mesh*,glm::mat4>> meshes,const glm::mat4& vp) {
        nextKeys_.clear();nextMatrices_.clear();first_=meshes.size();
        for(std::size_t i=0;i<meshes.size();++i) {
            const auto& [mesh,matrix]=meshes[i];
            if(mesh->skinned()||mesh->gpuDeformed()||mesh->procedural())continue;
            if(first_==meshes.size())first_=i;
            nextKeys_.push_back({mesh,mesh->geometryRevision()});nextMatrices_.push_back(vp*matrix);
        }
        if(nextKeys_.size()<2)return false;
        if(!maxMeshes_){GLint maximum=0;glGetIntegerv(0x8C2B,&maximum);maxMeshes_=std::min<std::size_t>(static_cast<std::size_t>(maximum)/4,16777216);}
        if(nextKeys_.size()>maxMeshes_)return false;
        if(keys_!=nextKeys_) {
            std::size_t vertices=0,indices=0;
            for(const auto& key:nextKeys_){vertices+=key.mesh->vertices().size();indices+=key.mesh->indexCount()?key.mesh->indexCount():key.mesh->vertexCount();}
            if(vertices>static_cast<std::size_t>(std::numeric_limits<GLsizei>::max())||indices>static_cast<std::size_t>(std::numeric_limits<GLsizei>::max()))return false;
            std::vector<Position> positions;std::vector<std::uint32_t> elements;
            positions.reserve(vertices);elements.reserve(indices);
            for(std::size_t i=0;i<nextKeys_.size();++i) {
                const auto& mesh=*nextKeys_[i].mesh;const auto base=static_cast<std::uint32_t>(positions.size());
                for(const auto& vertex:mesh.vertices())positions.push_back({vertex.position,static_cast<float>(i)});
                if(mesh.indices().empty())for(std::uint32_t j=0;j<static_cast<std::uint32_t>(mesh.vertexCount());++j)elements.push_back(base+j);
                else for(const auto index:mesh.indices())elements.push_back(base+index);
            }
            geometry_.Upload(positions.data(),positions.size()*sizeof(Position),gl::StaticDraw);
            elements_.Upload(elements.data(),elements.size()*sizeof(std::uint32_t),gl::StaticDraw);
            if(!vao_)gl::GenVertexArrays(1,&vao_);
            GLint previousVao=0,previousBuffer=0;
            glGetIntegerv(gl::VertexArrayBinding,&previousVao);glGetIntegerv(gl::ArrayBufferBinding,&previousBuffer);
            gl::BindVertexArray(vao_);gl::BindBuffer(gl::ArrayBuffer,geometry_.id());gl::BindBuffer(gl::ElementArrayBuffer,elements_.id());
            gl::EnableVertexAttribArray(0);gl::VertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(Position),nullptr);
            gl::EnableVertexAttribArray(8);gl::VertexAttribPointer(8,1,GL_FLOAT,GL_FALSE,sizeof(Position),reinterpret_cast<void*>(offsetof(Position,transform)));
            gl::BindVertexArray(previousVao);gl::BindBuffer(gl::ArrayBuffer,previousBuffer);
            count_=static_cast<GLsizei>(elements.size());keys_=nextKeys_;
        }
        if(matrices_!=nextMatrices_) {
            const auto bytes=nextMatrices_.size()*sizeof(glm::mat4);
            if(transforms_.sizeBytes()!=bytes)transforms_.Upload(nextMatrices_.data(),bytes);
            else transforms_.Update(0,std::as_bytes(std::span(nextMatrices_)));
            matrices_=nextMatrices_;
        }
        return true;
    }
    std::size_t first()const noexcept{return first_;}
    void draw(Shader& shader) {
        if(!texture_)glGenTextures(1,&texture_);
        gl::ActiveTexture(gl::Texture0+31);glBindTexture(0x8C2A,texture_);gl::TexBuffer(0x8C2A,0x8814,transforms_.id());gl::BindSampler(31,0);
        shader.setInt("transformMatrices",31);shader.setBool("terrainGpu",false);shader.setBool("indexedTransforms",true);shader.setBool("skinned",false);
        gl::BindVertexArray(vao_);
        DrawCalls::Scope scope(std::nullopt,{},{},"OutlineBatch",0,vao_);
        glDrawElements(GL_TRIANGLES,count_,GL_UNSIGNED_INT,nullptr);
        shader.setBool("indexedTransforms",false);
    }
private:
    struct Key {const Mesh* mesh;std::uint64_t revision;bool operator==(const Key&)const=default;};
    struct Position {glm::vec3 position;float transform;};
    std::vector<Key> keys_,nextKeys_;
    std::vector<glm::mat4> matrices_,nextMatrices_;
    GpuBuffer geometry_,elements_,transforms_;
    GLuint vao_=0,texture_=0;GLsizei count_=0;
    std::size_t first_=0,maxMeshes_=0;
};
}
