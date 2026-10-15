#pragma once
#include "Rendering/Graphics/RenderCommon.h"

#include <cmath>
namespace engine::detail {
class DynamicBatchRenderer final : private DrawSupport {
public:
    ~DynamicBatchRenderer() {
        if (batchVao_) gl::DeleteVertexArrays(1,&batchVao_);
    }
    // One indexed draw per nonempty batch. Custom shaders must accept world-space
    // geometry and identity model; varying surface values require dynamicBatch/location 3.
    void DrawDynamicBatch(std::span<const MeshDraw> draws,Material& material,const glm::mat4& viewProjection,
                    const std::string& pass="Default") {
        checkContext();
        loadUniformReader();
        std::size_t vertexCount=0,indexCount=0;
        for (const auto& draw:draws) {
            if (!draw.mesh) throw std::invalid_argument("DrawDynamicBatch received a null mesh.");
            checkMesh(*draw.mesh);draw.mesh->refreshCpuGeometry();
            validateBatchTransform(draw.model);
            if (!std::isfinite(draw.style.textureTiling.x) || !std::isfinite(draw.style.textureTiling.y) ||
                (draw.style.specularStrength && !std::isfinite(*draw.style.specularStrength)) ||
                (draw.style.shininess && !std::isfinite(*draw.style.shininess)))
                throw std::invalid_argument("Dynamic batch style must be finite.");
            vertexCount+=draw.mesh->vertices_.size();
            indexCount+=static_cast<std::size_t>(elementCount(*draw.mesh));
            const auto maxCount=static_cast<std::size_t>(std::numeric_limits<GLsizei>::max());
            const auto maxBytes=static_cast<std::size_t>(std::numeric_limits<std::ptrdiff_t>::max());
            if (vertexCount>maxCount || indexCount>maxCount || vertexCount>maxBytes/sizeof(BatchVertex) ||
                indexCount>maxBytes/sizeof(std::uint32_t))
                throw std::length_error("Dynamic batch exceeds a single draw's limits.");
        }
        if (draws.empty()) return;
        DrawCalls::Scope passScope(std::nullopt,pass,{},"DynamicBatch");
        material.use(pass);
        auto& shader=material.shader();
        const GLint specular=gl::GetUniformLocation(shader.id(),"specularStrength");
        const GLint shininess=gl::GetUniformLocation(shader.id(),"shininess");
        GLfloat baseSpecular=0,baseShininess=0;
        if (specular>=0) getUniformfv_(shader.id(),specular,&baseSpecular);
        if (shininess>=0) getUniformfv_(shader.id(),shininess,&baseShininess);
        const bool surfaceAttributes=gl::GetUniformLocation(shader.id(),"dynamicBatch")>=0;
        const glm::vec2 commonSurface{draws.front().style.specularStrength.value_or(baseSpecular),
            draws.front().style.shininess.value_or(baseShininess)};
        batchVertices_.clear(); batchIndices_.clear();
        batchVertices_.reserve(vertexCount); batchIndices_.reserve(indexCount);
        for (const auto& draw:draws) {
            const glm::vec2 surface{draw.style.specularStrength.value_or(baseSpecular),draw.style.shininess.value_or(baseShininess)};
            if (!surfaceAttributes && ((specular>=0 && surface.x!=commonSurface.x) ||
                (shininess>=0 && surface.y!=commonSurface.y)))
                throw std::invalid_argument("Different per-object surface values require a dynamicBatch-aware shader.");
            const auto base=static_cast<std::uint32_t>(batchVertices_.size());
            const auto normalMatrix=glm::transpose(glm::inverse(glm::mat3(draw.model)));
            for (const auto& source:draw.mesh->vertices_) {
                Vertex vertex=source;
                vertex.position=glm::vec3(draw.model*glm::vec4(source.position,1.0f));
                vertex.normal=normalMatrix*source.normal;vertex.tangent=glm::vec4(glm::mat3(draw.model)*glm::vec3(source.tangent),source.tangent.w*(glm::determinant(glm::mat3(draw.model))<0?-1.f:1.f));
                vertex.texCoord=source.texCoord*draw.style.textureTiling;vertex.texCoord1*=draw.style.textureTiling;vertex.texCoord2*=draw.style.textureTiling;
                if (!finite(vertex.position) || !finite(vertex.normal) ||
                    !std::isfinite(vertex.texCoord.x) || !std::isfinite(vertex.texCoord.y))
                    throw std::invalid_argument("Dynamic batch produced non-finite vertex data.");
                batchVertices_.push_back({vertex,surface});
            }
            if (draw.mesh->indices_.empty()) {
                for (std::uint32_t i=0;i<static_cast<std::uint32_t>(draw.mesh->vertexCount_);++i)
                    batchIndices_.push_back(base+i);
            } else {
                for (auto index:draw.mesh->indices_) batchIndices_.push_back(base+index);
            }
        }
        Bindings restore;
        prepareBatch();
        setDrawUniforms(shader,false,glm::mat4{1},viewProjection,{});
        shader.setBool("dynamicBatch",surfaceAttributes);
        shader.setFloat("specularStrength",commonSurface.x);
        shader.setFloat("shininess",commonSurface.y);
        glDrawElements(GL_TRIANGLES,static_cast<GLsizei>(batchIndices_.size()),GL_UNSIGNED_INT,nullptr);
        shader.setBool("dynamicBatch",false);
        shader.setFloat("specularStrength",baseSpecular);
        shader.setFloat("shininess",baseShininess);
    }
private:
    using GetUniformfv=void(APIENTRY*)(GLuint,GLint,GLfloat*);
    GetUniformfv getUniformfv_=nullptr;
    void loadUniformReader() {
        if (!getUniformfv_) {
            getUniformfv_=reinterpret_cast<GetUniformfv>(glfwGetProcAddress("glGetUniformfv"));
            if (!getUniformfv_) throw std::runtime_error("glGetUniformfv unavailable.");
        }
    }
    struct BatchVertex { Vertex vertex; glm::vec2 surface; };
    static_assert(std::is_standard_layout_v<BatchVertex>);
    GLuint batchVao_=0;
    GpuBuffer batchVerticesBuffer_,batchIndicesBuffer_;
    std::vector<BatchVertex> batchVertices_;
    std::vector<std::uint32_t> batchIndices_;
    static bool finite(const glm::vec3& v) {
        return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
    }
    static void validateBatchTransform(const glm::mat4& model) {
        for (int column=0;column<4;++column) for (int row=0;row<4;++row)
            if (!std::isfinite(model[column][row])) throw std::invalid_argument("Non-finite batch transform.");
        if (model[0][3]!=0 || model[1][3]!=0 || model[2][3]!=0 || model[3][3]!=1)
            throw std::invalid_argument("Dynamic batching requires affine model transforms.");
        const float determinant=glm::determinant(glm::mat3(model));
        if (!std::isfinite(determinant) || determinant==0)
            throw std::invalid_argument("Dynamic batching requires an invertible normal transform.");
    }
    void prepareBatch() {
        if (!batchVao_) gl::GenVertexArrays(1,&batchVao_);
        if (!batchVao_) throw std::runtime_error("Cannot allocate batch vertex array.");
        batchVerticesBuffer_.Upload(batchVertices_.data(),batchVertices_.size()*sizeof(BatchVertex),streamDraw);
        batchIndicesBuffer_.Upload(batchIndices_.data(),batchIndices_.size()*sizeof(std::uint32_t),streamDraw);
        gl::BindVertexArray(batchVao_);
        gl::BindBuffer(gl::ArrayBuffer,batchVerticesBuffer_.id());
        gl::BindBuffer(gl::ElementArrayBuffer,batchIndicesBuffer_.id());
        const GLsizei stride=sizeof(BatchVertex);
        gl::EnableVertexAttribArray(0); gl::VertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,stride,
            reinterpret_cast<void*>(offsetof(BatchVertex,vertex)+offsetof(Vertex,position)));
        gl::EnableVertexAttribArray(1); gl::VertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,stride,
            reinterpret_cast<void*>(offsetof(BatchVertex,vertex)+offsetof(Vertex,normal)));
        gl::EnableVertexAttribArray(2); gl::VertexAttribPointer(2,2,GL_FLOAT,GL_FALSE,stride,
            reinterpret_cast<void*>(offsetof(BatchVertex,vertex)+offsetof(Vertex,texCoord)));
        gl::EnableVertexAttribArray(10);gl::VertexAttribPointer(10,2,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(BatchVertex,vertex)+offsetof(Vertex,texCoord1)));
        gl::EnableVertexAttribArray(11);gl::VertexAttribPointer(11,2,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(BatchVertex,vertex)+offsetof(Vertex,texCoord2)));
        gl::EnableVertexAttribArray(12);gl::VertexAttribPointer(12,4,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(BatchVertex,vertex)+offsetof(Vertex,color)));
        gl::EnableVertexAttribArray(13);gl::VertexAttribPointer(13,4,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(BatchVertex,vertex)+offsetof(Vertex,tangent)));
        gl::EnableVertexAttribArray(3); gl::VertexAttribPointer(3,2,GL_FLOAT,GL_FALSE,stride,
            reinterpret_cast<void*>(offsetof(BatchVertex,surface)));
    }
};
} // namespace engine::detail
