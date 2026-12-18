#pragma once
#include "Rendering/Graphics/RenderCommon.h"

namespace engine::detail {
class InstancedRenderer final : private DrawSupport {
    friend class IndirectRenderer;
public:
    ~InstancedRenderer() { if (vao_) gl::DeleteVertexArrays(1,&vao_); if (colorVao_) gl::DeleteVertexArrays(1,&colorVao_); if(materialVao_)gl::DeleteVertexArrays(1,&materialVao_); }
    void UploadInstances(GpuDrawBatch& batch,std::span<const glm::mat4> models,
                         std::span<const glm::vec4> colors={}) {
        checkContext(); checkBatchContext(batch); checkInstances(models);
        if (!colors.empty() && colors.size()!=models.size())
            throw std::invalid_argument("Instance color count must equal transform count.");
        if(batch.instances_&&batch.count_==models.size()&&bool(batch.colors_)==!colors.empty()) {
            batch.instances_.Update(0,std::as_bytes(models));
            if(!colors.empty())batch.colors_.Update(0,std::as_bytes(colors));
            batch.commandReady_=false;return;
        }
        Bindings restore;
        // Validate first and build new storage before replacing the existing batch.
        GpuBuffer instanceData,colorData;
        instanceData.Upload(models.data(),models.size_bytes(),gl::StaticDraw);
        if (!colors.empty()) colorData.Upload(colors.data(),colors.size_bytes(),gl::StaticDraw);
        batch.instances_=std::move(instanceData); batch.colors_=std::move(colorData);
        batch.context_=context_; batch.count_=models.size(); batch.commandReady_=false;
    }
    void DrawMeshInstanced(const Mesh& mesh,Shader& shader,GpuDrawBatch& batch,
                           const glm::mat4& viewProjection,const DrawStyle& style={}) {
        checkContext(); checkMesh(mesh); checkBatch(batch);
        if (!batch.count_) return;
        Bindings restore;
        if(style.instanceMaterialBuffer&&(batch.colors_||mesh.gpuDeformed()||mesh.skinned()))
            throw std::invalid_argument("Instance material attributes require a rigid uncolored batch.");
        prepare(mesh,batch,0,style.instanceMaterialBuffer);
        shader.use(); setDrawUniforms(shader,true,glm::mat4{1},viewProjection,style);
        if(style.instanceMaterialBuffer)shader.setBool("instanceMaterials",true);
        shader.setBool("instanceColors",bool(batch.colors_));if(mesh.gpuDeformed())mesh.bindSkin(shader);
        drawInstanced(mesh,0,elementCount(mesh),static_cast<GLsizei>(batch.count_));
        if(style.instanceMaterialBuffer)shader.setBool("instanceMaterials",false);
    }
    void DrawMeshInstanced(const Mesh& mesh,Material& material,GpuDrawBatch& batch,
                           const glm::mat4& viewProjection,const std::string& pass="Default",const DrawStyle& style={}) {
        checkContext(); checkMesh(mesh); checkBatch(batch);
        if (!batch.count_) return;
        DrawCalls::Scope passScope(std::nullopt,pass);
        material.use(pass);
        DrawMeshInstanced(mesh,material.shader(),batch,viewProjection,style);
    }
    void DrawMeshInstanced(const Mesh& mesh,Shader& shader,std::span<const glm::mat4> models,
                           const glm::mat4& viewProjection,const DrawStyle& style={}) {
        checkContext(); checkMesh(mesh); checkInstances(models);
        if (models.empty()) return;
        UploadInstances(streamBatch_,models);
        DrawMeshInstanced(mesh,shader,streamBatch_,viewProjection,style);
    }
    void DrawMeshInstanced(const Mesh& mesh,Material& material,std::span<const glm::mat4> models,
                           const glm::mat4& viewProjection,const std::string& pass="Default",const DrawStyle& style={}) {
        checkContext(); checkMesh(mesh); checkInstances(models);
        if (models.empty()) return;
        DrawCalls::Scope passScope(std::nullopt,pass);
        material.use(pass);
        DrawMeshInstanced(mesh,material.shader(),models,viewProjection,style);
    }
private:
    GLuint vao_=0,colorVao_=0,materialVao_=0;
    GpuDrawBatch streamBatch_;
    static_assert(sizeof(glm::mat4)==16*sizeof(float));
    void prepare(const Mesh& mesh,const GpuDrawBatch& batch,std::uint32_t firstInstance,GLuint materialBuffer=0) {
        auto& vao=materialBuffer?materialVao_:(batch.colors_?colorVao_:vao_);
        if (!vao) gl::GenVertexArrays(1,&vao);
        if (!vao) throw std::runtime_error("Cannot allocate Graphics vertex array.");
        gl::BindVertexArray(vao);
        gl::BindBuffer(gl::ArrayBuffer,mesh.vbo_);
        gl::BindBuffer(gl::ElementArrayBuffer,mesh.ebo_);
        const GLsizei stride=sizeof(Vertex);
        gl::EnableVertexAttribArray(0); if(mesh.gpuDeformed()){gl::BindBuffer(gl::ArrayBuffer,mesh.gpuPositionBuffer_);gl::VertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,4*sizeof(float),nullptr);gl::BindBuffer(gl::ArrayBuffer,mesh.vbo_);}
        else gl::VertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,position)));
        gl::EnableVertexAttribArray(1); gl::VertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,normal)));
        gl::EnableVertexAttribArray(2); gl::VertexAttribPointer(2,2,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,texCoord)));
        gl::EnableVertexAttribArray(10);gl::VertexAttribPointer(10,2,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,texCoord1)));
        gl::EnableVertexAttribArray(11);gl::VertexAttribPointer(11,2,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,texCoord2)));
        gl::EnableVertexAttribArray(12);gl::VertexAttribPointer(12,4,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,color)));
        gl::EnableVertexAttribArray(13);gl::VertexAttribPointer(13,4,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,tangent)));
        if(materialBuffer){
            // Rigid instances can reuse the color and two skinning slots. Keep a
            // separate VAO so divisors never leak into skin or indirect draws.
            gl::BindBuffer(gl::ArrayBuffer,materialBuffer);
            constexpr GLuint slots[]={9,14,15};
            for(unsigned i=0;i<3;++i){
                gl::EnableVertexAttribArray(slots[i]);
                gl::VertexAttribPointer(slots[i],4,GL_FLOAT,GL_FALSE,sizeof(InstanceMaterialData),
                    reinterpret_cast<void*>(firstInstance*sizeof(InstanceMaterialData)+i*sizeof(glm::vec4)));
                gl::VertexAttribDivisor(slots[i],1);
            }
        }
        if (batch.colors_) {
            gl::BindBuffer(gl::ArrayBuffer,batch.colors_.id());
            gl::EnableVertexAttribArray(9);
            gl::VertexAttribPointer(9,4,GL_FLOAT,GL_FALSE,sizeof(glm::vec4),
                reinterpret_cast<void*>(static_cast<std::size_t>(firstInstance)*sizeof(glm::vec4)));
            gl::VertexAttribDivisor(9,1);
        }
        gl::BindBuffer(gl::ArrayBuffer,batch.instances_.id());
        for (GLuint column=0;column<4;++column) {
            const auto offset=static_cast<std::size_t>(firstInstance)*sizeof(glm::mat4)+column*sizeof(glm::vec4);
            gl::EnableVertexAttribArray(4+column);
            gl::VertexAttribPointer(4+column,4,GL_FLOAT,GL_FALSE,sizeof(glm::mat4),reinterpret_cast<void*>(offset));
            gl::VertexAttribDivisor(4+column,1);
        }
    }
    static void drawInstanced(const Mesh& mesh,std::uint32_t first,GLsizei count,GLsizei instances) {
        DrawCalls::Scope resourceScope(std::nullopt,{},{},{},0,mesh.vao_);
        if (mesh.indexCount_) gl::DrawElementsInstanced(GL_TRIANGLES,count,GL_UNSIGNED_INT,
            reinterpret_cast<void*>(static_cast<std::size_t>(first)*sizeof(std::uint32_t)),instances);
        else gl::DrawArraysInstanced(GL_TRIANGLES,static_cast<GLint>(first),count,instances);
    }
};
} // namespace engine::detail
