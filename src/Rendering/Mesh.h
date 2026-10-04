#pragma once
#include "Rendering/OpenGL.h"
#include <glm/glm.hpp>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <span>
#include <type_traits>
#include <utility>
#include <vector>

namespace engine {
namespace detail { class DrawSupport; class MeshRenderer; class InstancedRenderer; class IndirectRenderer; class DynamicBatchRenderer; }

struct Vertex {
    glm::vec3 position{0.0f};
    glm::vec3 normal{0,1,0};
    glm::vec2 texCoord{0.0f};
    glm::vec2 texCoord1{0},texCoord2{0};glm::vec4 color{1},tangent{0};
};
static_assert(std::is_standard_layout_v<Vertex>);

class Mesh final {
public:
    Mesh() = default;
    Mesh(std::span<const Vertex> vertices, std::span<const std::uint32_t> indices = {}) { upload(vertices,indices); }
    ~Mesh() { release(); }
    Mesh(const Mesh&) = delete;
    Mesh& operator=(const Mesh&) = delete;
    Mesh(Mesh&& other) noexcept { swap(other); }
    Mesh& operator=(Mesh&& other) noexcept { if (this!=&other) { release(); swap(other); } return *this; }
    void upload(std::span<const Vertex> vertices, std::span<const std::uint32_t> indices = {}) {
        gl::requireContext();
        if (vertices.empty()) throw std::invalid_argument("Mesh needs vertices.");
        const auto maxCount=static_cast<std::size_t>(std::numeric_limits<GLsizei>::max());
        const auto maxBytes=static_cast<std::size_t>(std::numeric_limits<std::ptrdiff_t>::max());
        if (vertices.size()>maxCount || indices.size()>maxCount || vertices.size_bytes()>maxBytes || indices.size_bytes()>maxBytes)
            throw std::length_error("Mesh is too large.");
        const auto count=indices.empty()?vertices.size():indices.size();
        if (count%3 != 0) throw std::invalid_argument("Triangle mesh count must be divisible by three.");
        for (auto index:indices) if (index>=vertices.size()) throw std::out_of_range("Mesh index exceeds vertex count.");
        Mesh replacement;
        // Retain source geometry for CPU dynamic batching; no GPU readback is needed.
        replacement.vertices_.assign(vertices.begin(),vertices.end());
        glm::vec3 low{std::numeric_limits<float>::max()},high{-std::numeric_limits<float>::max()};
        for(const auto& v:vertices){low=glm::min(low,v.position);high=glm::max(high,v.position);}replacement.center_=(low+high)*.5f;
        replacement.indices_.assign(indices.begin(),indices.end());
        replacement.vertexCount_=static_cast<GLsizei>(vertices.size());
        replacement.indexCount_=static_cast<GLsizei>(indices.size());
        GLint oldVao=0,oldBuffer=0;
        glGetIntegerv(gl::VertexArrayBinding,&oldVao); glGetIntegerv(gl::ArrayBufferBinding,&oldBuffer);
        gl::GenVertexArrays(1,&replacement.vao_); gl::GenBuffers(1,&replacement.vbo_);
        gl::BindVertexArray(replacement.vao_); gl::BindBuffer(gl::ArrayBuffer,replacement.vbo_);
        gl::BufferData(gl::ArrayBuffer,static_cast<std::ptrdiff_t>(vertices.size_bytes()),vertices.data(),gl::StaticDraw);
        if (!indices.empty()) {
            gl::GenBuffers(1,&replacement.ebo_); gl::BindBuffer(gl::ElementArrayBuffer,replacement.ebo_);
            gl::BufferData(gl::ElementArrayBuffer,static_cast<std::ptrdiff_t>(indices.size_bytes()),indices.data(),gl::StaticDraw);
        }
        const GLsizei stride=sizeof(Vertex);
        gl::EnableVertexAttribArray(0);
        gl::VertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,position)));
        gl::EnableVertexAttribArray(1);
        gl::VertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,normal)));
        gl::EnableVertexAttribArray(2);
        gl::VertexAttribPointer(2,2,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,texCoord)));
        gl::EnableVertexAttribArray(10);gl::VertexAttribPointer(10,2,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,texCoord1)));
        gl::EnableVertexAttribArray(11);gl::VertexAttribPointer(11,2,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,texCoord2)));
        gl::EnableVertexAttribArray(12);gl::VertexAttribPointer(12,4,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,color)));
        gl::EnableVertexAttribArray(13);gl::VertexAttribPointer(13,4,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,tangent)));
        gl::BindVertexArray(static_cast<GLuint>(oldVao)); gl::BindBuffer(gl::ArrayBuffer,static_cast<GLuint>(oldBuffer));
        swap(replacement);
    }
    void draw() const {
        gl::requireContext();
        if (!vao_) throw std::logic_error("Mesh has no vertex data.");
        GLint previous=0; glGetIntegerv(gl::VertexArrayBinding,&previous);
        gl::BindVertexArray(vao_);
        DrawCalls::Scope resourceScope(std::nullopt,{},{},{},0,vao_);
        if (indexCount_) glDrawElements(GL_TRIANGLES,indexCount_,GL_UNSIGNED_INT,nullptr);
        else glDrawArrays(GL_TRIANGLES,0,vertexCount_);
        gl::BindVertexArray(static_cast<GLuint>(previous));
    }
    [[nodiscard]] GLsizei vertexCount() const noexcept { return vertexCount_; }
    [[nodiscard]] GLsizei indexCount() const noexcept { return indexCount_; }
    std::span<const Vertex> vertices() const noexcept { return vertices_; }
    glm::vec3 center()const noexcept{return center_;}
    bool raycast(const glm::mat4& model,glm::vec3 origin,glm::vec3 ray,float& distance,glm::vec3& normal) const {
        return raycastTriangles(vertices_,indices_,model,origin,ray,distance,normal);
    }
    // Hit the displayed triangles, including holes and non-convex surfaces.
    static bool raycastTriangles(std::span<const Vertex> vertices,std::span<const std::uint32_t> indices,
        const glm::mat4& model,glm::vec3 origin,glm::vec3 ray,float& distance,glm::vec3& normal) {
        bool found=false;
        const auto count=indices.empty()?vertices.size():indices.size();
        for(std::size_t i=0;i+2<count;i+=3) {
            const auto point=[&](std::size_t j) { return glm::vec3(model*glm::vec4(vertices[indices.empty()?j:indices[j]].position,1)); };
            const auto a=point(i),e1=point(i+1)-a,e2=point(i+2)-a;
            const auto p=glm::cross(ray,e2);
            const float determinant=glm::dot(e1,p);
            if(std::abs(determinant)<1e-8f) continue;
            const float inverse=1.0f/determinant;
            const auto offset=origin-a;
            const float u=glm::dot(offset,p)*inverse;
            if(u<0 || u>1) continue;
            const auto q=glm::cross(offset,e1);
            const float v=glm::dot(ray,q)*inverse;
            if(v<0 || u+v>1) continue;
            const float hit=glm::dot(e2,q)*inverse;
            if(hit<=0 || hit>=distance) continue;
            distance=hit; normal=glm::normalize(glm::cross(e1,e2));
            if(glm::dot(normal,ray)>0) normal=-normal;
            found=true;
        }
        return found;
    }
    static Mesh plane(float halfSize=3.0f) {
        if (!(halfSize>0)) throw std::invalid_argument("Plane size must be positive.");
        const std::array<Vertex,4> vertices{{
            {{-halfSize,0,-halfSize},{0,1,0},{0,0}}, {{-halfSize,0,halfSize},{0,1,0},{0,1}},
            {{halfSize,0,halfSize},{0,1,0},{1,1}}, {{halfSize,0,-halfSize},{0,1,0},{1,0}} }};
        const std::array<std::uint32_t,6> indices{0,1,2,0,2,3}; return Mesh(vertices,indices);
    }
    static Mesh cube() {
        std::vector<Vertex> vertices; std::vector<std::uint32_t> indices;
        auto face=[&](glm::vec3 normal,glm::vec3 a,glm::vec3 b,glm::vec3 c,glm::vec3 d) {
            const auto base=static_cast<std::uint32_t>(vertices.size());
            vertices.insert(vertices.end(),{{a,normal,{0,0}},{b,normal,{1,0}},{c,normal,{1,1}},{d,normal,{0,1}}});
            indices.insert(indices.end(),{base,base+1,base+2,base,base+2,base+3});
        };
        face({0,0,1},{-.5f,-.5f,.5f},{.5f,-.5f,.5f},{.5f,.5f,.5f},{-.5f,.5f,.5f});
        face({0,0,-1},{.5f,-.5f,-.5f},{-.5f,-.5f,-.5f},{-.5f,.5f,-.5f},{.5f,.5f,-.5f});
        face({1,0,0},{.5f,-.5f,.5f},{.5f,-.5f,-.5f},{.5f,.5f,-.5f},{.5f,.5f,.5f});
        face({-1,0,0},{-.5f,-.5f,-.5f},{-.5f,-.5f,.5f},{-.5f,.5f,.5f},{-.5f,.5f,-.5f});
        face({0,1,0},{-.5f,.5f,.5f},{.5f,.5f,.5f},{.5f,.5f,-.5f},{-.5f,.5f,-.5f});
        face({0,-1,0},{-.5f,-.5f,-.5f},{.5f,-.5f,-.5f},{.5f,-.5f,.5f},{-.5f,-.5f,.5f});
        return Mesh(vertices,indices);
    }
private:
    friend class detail::DrawSupport;
    friend class detail::MeshRenderer;
    friend class detail::InstancedRenderer;
    friend class detail::IndirectRenderer;
    friend class detail::DynamicBatchRenderer;
    GLuint vao_=0,vbo_=0,ebo_=0;glm::vec3 center_{0};
    GLsizei vertexCount_=0,indexCount_=0;
    std::vector<Vertex> vertices_;
    std::vector<std::uint32_t> indices_;
    void release() noexcept {
        if (ebo_) gl::DeleteBuffers(1,&ebo_);
        if (vbo_) gl::DeleteBuffers(1,&vbo_);
        if (vao_) gl::DeleteVertexArrays(1,&vao_);
        vao_=vbo_=ebo_=0; vertexCount_=indexCount_=0;
        vertices_.clear(); indices_.clear();
    }
    void swap(Mesh& other) noexcept {
        std::swap(vao_,other.vao_); std::swap(vbo_,other.vbo_); std::swap(ebo_,other.ebo_);std::swap(center_,other.center_);
        std::swap(vertexCount_,other.vertexCount_); std::swap(indexCount_,other.indexCount_);
        vertices_.swap(other.vertices_); indices_.swap(other.indices_);
    }
};
} // namespace engine
