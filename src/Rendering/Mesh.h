#pragma once
#include "Rendering/OpenGL.h"
#include "Rendering/Shader.h"
#include "Rendering/GpuMeshQuery.h"
#include "Rendering/TerrainDrawData.h"
#include <memory>
#include <glm/glm.hpp>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <span>
#include <type_traits>
#include <utility>
#include <vector>
#include <functional>

namespace engine {
namespace detail { class DrawSupport; class MeshRenderer; class InstancedRenderer; class IndirectRenderer; class DynamicBatchRenderer; }

struct Vertex {
    glm::vec3 position{0.0f};
    glm::vec3 normal{0,1,0};
    glm::vec2 texCoord{0.0f};
    glm::vec2 texCoord1{0},texCoord2{0};glm::vec4 color{1},tangent{0};
    glm::vec4 joints{0},weights{0};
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
        for(const auto& v:vertices){low=glm::min(low,v.position);high=glm::max(high,v.position);}replacement.center_=(low+high)*.5f;replacement.halfSize_=(high-low)*.5f;replacement.geometryRevision_=++nextGeometryRevision_;replacement.extent_=std::max({high.x-low.x,high.y-low.y,high.z-low.z});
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
        bindVertexAttributes();
        gl::BindVertexArray(static_cast<GLuint>(oldVao)); gl::BindBuffer(gl::ArrayBuffer,static_cast<GLuint>(oldBuffer));
        swap(replacement);
    }
    // Keep topology/VAO stable while updating CPU geometry, bounds and ray caches.
    void updateVertices(std::span<const Vertex> vertices) {
        if(vertices.size()!=vertices_.size())throw std::invalid_argument("Dynamic mesh topology changed.");
        glm::vec3 low(std::numeric_limits<float>::max()),high(-std::numeric_limits<float>::max());
        for(const auto& v:vertices){low=glm::min(low,v.position);high=glm::max(high,v.position);}
        vertices_.assign(vertices.begin(),vertices.end());center_=(low+high)*.5f;halfSize_=(high-low)*.5f;
        extent_=std::max({high.x-low.x,high.y-low.y,high.z-low.z});geometryRevision_=++nextGeometryRevision_;
        GLint previous=0;glGetIntegerv(gl::ArrayBufferBinding,&previous);gl::BindBuffer(gl::ArrayBuffer,vbo_);
        gl::BufferSubData(gl::ArrayBuffer,0,static_cast<std::ptrdiff_t>(vertices.size_bytes()),vertices.data());gl::BindBuffer(gl::ArrayBuffer,previous);
    }
    void setGpuPositions(GLuint buffer,const std::array<GLuint,3>& textures){
        gpuPositionBuffer_=buffer;softTextures_=textures;gpuTopologyRevision_=geometryRevision_;GLint vao=0,previous=0;
        glGetIntegerv(gl::VertexArrayBinding,&vao);glGetIntegerv(gl::ArrayBufferBinding,&previous);
        gl::BindVertexArray(vao_);gl::BindBuffer(gl::ArrayBuffer,buffer);gl::VertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,4*sizeof(float),nullptr);
        gl::BindVertexArray(vao);gl::BindBuffer(gl::ArrayBuffer,previous);
    }
    // Imported soft surfaces supply authored normals/tangents transported by FEM.
    void setGpuFrame(GLuint buffer){
        gpuFrameBuffer_=buffer;if(!buffer)return;GLint vao=0,previous=0;
        glGetIntegerv(gl::VertexArrayBinding,&vao);glGetIntegerv(gl::ArrayBufferBinding,&previous);
        gl::BindVertexArray(vao_);gl::BindBuffer(gl::ArrayBuffer,buffer);
        gl::VertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,8*sizeof(float),nullptr);
        gl::VertexAttribPointer(13,4,GL_FLOAT,GL_FALSE,8*sizeof(float),reinterpret_cast<void*>(4*sizeof(float)));
        gl::BindVertexArray(vao);gl::BindBuffer(gl::ArrayBuffer,previous);
    }
    // Render-only index view. The source owns all vertex/soft buffers and must
    // outlive this view; only its VAO and subset index buffer are allocated here.
    void setGpuIndexView(const Mesh& source,std::span<const std::uint32_t> indices){
        if(!source.gpuDeformed()||indices.empty()||indices.size()%3||indices.size()>static_cast<std::size_t>(std::numeric_limits<GLsizei>::max()))throw std::invalid_argument("Invalid soft GPU index view.");
        for(auto index:indices)if(index>=static_cast<std::uint32_t>(source.vertexCount_))throw std::out_of_range("Soft view index exceeds shared storage.");
        Mesh replacement;replacement.indices_.assign(indices.begin(),indices.end());
        replacement.vertexCount_=source.vertexCount_;replacement.indexCount_=static_cast<GLsizei>(indices.size());
        replacement.center_=source.center_;replacement.halfSize_=source.halfSize_;replacement.extent_=source.extent_;
        replacement.geometryRevision_=++nextGeometryRevision_;
        GLint vao=0,buffer=0;glGetIntegerv(gl::VertexArrayBinding,&vao);glGetIntegerv(gl::ArrayBufferBinding,&buffer);
        gl::GenVertexArrays(1,&replacement.vao_);gl::BindVertexArray(replacement.vao_);
        gl::BindBuffer(gl::ArrayBuffer,source.vbo_);bindVertexAttributes();
        gl::GenBuffers(1,&replacement.ebo_);gl::BindBuffer(gl::ElementArrayBuffer,replacement.ebo_);
        gl::BufferData(gl::ElementArrayBuffer,static_cast<std::ptrdiff_t>(indices.size_bytes()),indices.data(),gl::StaticDraw);
        gl::BindVertexArray(vao);gl::BindBuffer(gl::ArrayBuffer,buffer);
        replacement.setGpuPositions(source.gpuPositionBuffer_,source.softTextures_);replacement.setGpuFrame(source.gpuFrameBuffer_);replacement.attributeSource_=&source;replacement.gpuRefresh_=[&source]{source.gpuPositions();};swap(replacement);
    }
    void setSharedGeometry(std::shared_ptr<const Mesh> source,glm::vec3 low,glm::vec3 high) {
        if(!source||source.get()==this)throw std::invalid_argument("Invalid shared mesh.");
        release();geometryOwner_=std::move(source);vao_=geometryOwner_->vao_;
        vertexCount_=geometryOwner_->vertexCount_;indexCount_=geometryOwner_->indexCount_;indices_=geometryOwner_->indices_;
        center_=(low+high)*.5f;halfSize_=(high-low)*.5f;extent_=std::max({high.x-low.x,high.y-low.y,high.z-low.z});geometryRevision_=++nextGeometryRevision_;
    }
    void setProceduralDraw(std::function<void(Shader&)> bind,std::function<void()> refresh) {
        proceduralBind_=std::move(bind);cpuRefresh_=std::move(refresh);vertices_.clear();geometryRevision_=++nextGeometryRevision_;
    }
    void setProceduralVertices(std::span<const Vertex> vertices) {
        if(vertices.size()!=static_cast<std::size_t>(vertexCount_))throw std::invalid_argument("Invalid procedural geometry.");
        vertices_.assign(vertices.begin(),vertices.end());
    }
    void invalidateProceduralPose() {vertices_.clear();++poseRevision_;}
    void updateProceduralBounds(glm::vec3 low,glm::vec3 high){center_=(low+high)*.5f;halfSize_=(high-low)*.5f;extent_=std::max({high.x-low.x,high.y-low.y,high.z-low.z});vertices_.clear();geometryRevision_=++nextGeometryRevision_;}
    void setTerrainDraw(std::shared_ptr<TerrainDrawData> value){terrainDraw_=std::move(value);}
    const TerrainDrawData* terrainDraw()const noexcept{return terrainDraw_.get();}
    bool procedural()const noexcept{return bool(proceduralBind_);}
    bool gpuDeformed()const noexcept{return gpuPositionBuffer_!=0;}
    // On-demand diagnostics only; the ordinary draw path performs no queries.
    std::array<GLint,7> positionInputState()const {
        using Query=void(APIENTRY*)(GLuint,GLenum,GLint*);
        const auto query=reinterpret_cast<Query>(glfwGetProcAddress("glGetVertexAttribiv"));
        std::array<GLint,7> value{};value[0]=static_cast<GLint>(vao_);if(!query)return value;
        GLint previous=0;glGetIntegerv(gl::VertexArrayBinding,&previous);gl::BindVertexArray(vao_);
        const GLenum fields[]={0x889F,0x8624,0x8623,0x8625,0x8622,0x88FE};
        for(int i=0;i<6;++i)query(0,fields[i],&value[i+1]);
        gl::BindVertexArray(previous);return value;
    }

    // Topology/attributes stay fixed while PhysX updates only positions.
    std::uint64_t gpuTopologyRevision()const noexcept{return gpuTopologyRevision_;}
    GLuint gpuFrame()const noexcept{return gpuFrameBuffer_;}
    GLuint gpuPositions()const{if(gpuRefresh_)gpuRefresh_();return gpuPositionBuffer_;}
    std::span<const Vertex> topologyVertices()const noexcept{return attributeSource_?attributeSource_->topologyVertices():std::span<const Vertex>(vertices_);}
    void setGeometryRefresh(std::function<void()> cpu,std::function<void()> gpu){cpuRefresh_=std::move(cpu);gpuRefresh_=std::move(gpu);}
    void refreshCpuGeometry()const{if(cpuRefresh_)cpuRefresh_();}
    void updateCpuVertices(std::span<const Vertex> vertices){
        if(vertices.size()!=vertices_.size())throw std::invalid_argument("Soft mesh topology changed.");
        vertices_.assign(vertices.begin(),vertices.end());
    }
    void markGpuGeometry(glm::vec3 low,glm::vec3 high){
        center_=(low+high)*.5f;halfSize_=(high-low)*.5f;extent_=std::max({high.x-low.x,high.y-low.y,high.z-low.z});geometryRevision_=++nextGeometryRevision_;
    }
    void setJointPalette(std::span<const glm::mat4> matrices,std::uint64_t revision) {
        if(poseRevision_==revision)return;poseRevision_=revision;palette_.assign(matrices.begin(),matrices.end());
        if(palette_.empty())return;updateSkinBounds();
        GLint maximum=0;glGetIntegerv(0x8C2B,&maximum);if(palette_.size()*4>static_cast<std::size_t>(maximum))throw std::runtime_error("Joint palette exceeds GPU buffer limit.");
        GLint active=0,binding=0;glGetIntegerv(0x84E0,&active);glGetIntegerv(0x8C2A,&binding);
        if(!jointBuffer_)gl::GenBuffers(1,&jointBuffer_);if(!jointTexture_)glGenTextures(1,&jointTexture_);
        gl::BindBuffer(0x8C2A,jointBuffer_);gl::BufferData(0x8C2A,static_cast<std::ptrdiff_t>(palette_.size()*sizeof(glm::mat4)),palette_.data(),0x88E8);gl::BindBuffer(0x8C2A,binding);
        gl::ActiveTexture(gl::Texture0+29);GLint texture=0;glGetIntegerv(0x8C2C,&texture);glBindTexture(0x8C2A,jointTexture_);gl::TexBuffer(0x8C2A,0x8814,jointBuffer_);glBindTexture(0x8C2A,texture);gl::ActiveTexture(active);
    }
    void bindSkin(Shader& shader)const {
        if(gpuRefresh_)gpuRefresh_();shader.setBool("terrainGpu",procedural());if(proceduralBind_)proceduralBind_(shader);shader.setBool("softGpu",gpuDeformed());shader.setBool("softAuthoredFrame",gpuFrameBuffer_!=0);
        shader.setBool("gelGpuFrame",gpuFrameBuffer_&&vertexCount_==6*23*23);
        if(gpuDeformed()){
            GLint active=0;glGetIntegerv(0x84E0,&active);
            const char* names[]={"softPositions","softRanges","softFaces"};
            for(int i=0;i<3;++i){gl::ActiveTexture(gl::Texture0+32+i);glBindTexture(0x8C2A,softTextures_[i]);gl::BindSampler(32+i,0);shader.setInt(names[i],32+i);}
            gl::ActiveTexture(active);
        }
        shader.setBool("skinned",!palette_.empty());if(palette_.empty())return;
        GLint active=0;glGetIntegerv(0x84E0,&active);gl::ActiveTexture(gl::Texture0+29);glBindTexture(0x8C2A,jointTexture_);gl::BindSampler(29,0);gl::ActiveTexture(active);shader.setInt("jointMatrices",29);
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
    void drawInstances(GLsizei count)const {
        gl::requireContext();if(!vao_||count<=0)return;
        GLint previous=0;glGetIntegerv(gl::VertexArrayBinding,&previous);gl::BindVertexArray(vao_);
        DrawCalls::Scope scope(std::nullopt,{},{},{},0,vao_);
        if(indexCount_)gl::DrawElementsInstanced(GL_TRIANGLES,indexCount_,GL_UNSIGNED_INT,nullptr,count);
        else gl::DrawArraysInstanced(GL_TRIANGLES,0,vertexCount_,count);
        gl::BindVertexArray(previous);
    }
    [[nodiscard]] GLsizei indexCount() const noexcept { return indexCount_; }
    std::span<const Vertex> vertices() const { if(attributeSource_)return attributeSource_->vertices();refreshCpuGeometry();return vertices_; }
    std::span<const std::uint32_t> indices() const noexcept { return indices_; }
    glm::vec3 center()const noexcept{return center_;}
    std::pair<glm::vec3,glm::vec3> worldBounds(const glm::mat4& matrix)const {
        const auto center=glm::vec3(matrix*glm::vec4(center_,1));
        const auto half=glm::abs(glm::vec3(matrix[0]))*halfSize_.x+glm::abs(glm::vec3(matrix[1]))*halfSize_.y+glm::abs(glm::vec3(matrix[2]))*halfSize_.z;
        return {center-half,center+half};
    }
    std::pair<glm::vec3,glm::vec3> selectionBounds(const glm::mat4& matrix)const {
        if(palette_.empty()||!skinBoundsValid_)return worldBounds(matrix);
        const auto center=glm::vec3(matrix*glm::vec4(skinCenter_,1));
        const auto half=glm::abs(glm::vec3(matrix[0]))*skinHalf_.x+glm::abs(glm::vec3(matrix[1]))*skinHalf_.y+glm::abs(glm::vec3(matrix[2]))*skinHalf_.z;
        return {center-half,center+half};
    }
    std::span<const glm::mat4> jointPalette()const noexcept{return palette_;}
    bool hasShadowBounds()const noexcept{return palette_.empty()||skinBoundsValid_;}
    bool skinned()const noexcept{return !palette_.empty();}
    float extent()const noexcept{return extent_;}
    std::uint64_t geometryRevision()const noexcept{return geometryRevision_;}
    std::uint64_t poseRevision()const noexcept{return poseRevision_;}
    bool visible(const glm::mat4& vp,const glm::mat4& model)const {
        if(terrainDraw_)for(const auto& cached:terrainDraw_->visibility)if(cached.valid&&cached.geometry==geometryRevision_&&cached.vp==vp&&cached.model==model)return cached.result;
        const auto evaluate=[&]{
        // Bone envelopes cover all positively weighted, normalized skin vertices.
        if(!palette_.empty()&&!skinBoundsValid_)return true;
        const auto center=skinned()?skinCenter_:center_,half=skinned()?skinHalf_:halfSize_;const auto clip=vp*model;
        for(int axis=0;axis<3;++axis)for(float sign:{-1.f,1.f}){
            glm::vec4 plane;for(int column=0;column<4;++column)plane[column]=clip[column][3]+sign*clip[column][axis];
            const float distance=glm::dot(plane,glm::vec4(center,1));
            const float radius=glm::dot(glm::abs(glm::vec3(plane)),half);
            if(distance+radius<-.00001f)return false;
        }
        return true;
        };
        const bool result=evaluate();if(terrainDraw_){auto& cached=terrainDraw_->visibility[terrainDraw_->visibilitySlot++%terrainDraw_->visibility.size()];cached={vp,model,geometryRevision_,true,result};}return result;
    }
    bool raycast(const glm::mat4& model,glm::vec3 origin,glm::vec3 ray,float& distance,glm::vec3& normal) const {
        // Reject mesh bounds before visiting triangles; bounds only filter candidates.
        // Invalid skin bounds fall through to the exact posed geometry.
        if(palette_.empty()||skinBoundsValid_) {
            const auto center=palette_.empty()?center_:skinCenter_,half=palette_.empty()?halfSize_:skinHalf_;
            const auto worldCenter=glm::vec3(model*glm::vec4(center,1));
            const auto worldHalf=glm::abs(glm::vec3(model[0]))*half.x+glm::abs(glm::vec3(model[1]))*half.y+glm::abs(glm::vec3(model[2]))*half.z;
            const auto padding=glm::max(glm::abs(worldCenter),worldHalf)*.00001f+glm::vec3(.00001f);
            const auto low=worldCenter-worldHalf-padding,high=worldCenter+worldHalf+padding;
            float nearDistance=0.f,farDistance=distance;
            for(int axis=0;axis<3;++axis) {
                if(ray[axis]==0.f){if(origin[axis]<low[axis]||origin[axis]>high[axis])return false;continue;}
                float a=(low[axis]-origin[axis])/ray[axis],b=(high[axis]-origin[axis])/ray[axis];
                if(a>b)std::swap(a,b);nearDistance=std::max(nearDistance,a);farDistance=std::min(farDistance,b);if(nearDistance>farDistance)return false;
            }
        }
        if(gpuDeformed()&&GpuCompute::supported()&&!indices_.empty()){
            if(!gpuQuery_)gpuQuery_=std::make_unique<GpuMeshQuery>();return gpuQuery_->raycast(gpuPositions(),ebo_,uint32_t(indices_.size()/3),model,origin,ray,distance,normal);
        }
        refreshCpuGeometry();
        if(palette_.empty())return raycastTriangles(vertices_,indices_,model,origin,ray,distance,normal);
        auto posed=vertices_;for(auto& v:posed){glm::mat4 skin{0};for(int j=0;j<4;++j)if(v.weights[j]>0)skin+=palette_.at(static_cast<std::size_t>(v.joints[j]))*v.weights[j];v.position=glm::vec3(skin*glm::vec4(v.position,1));}
        return raycastTriangles(posed,indices_,model,origin,ray,distance,normal);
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
    mutable std::unique_ptr<GpuMeshQuery> gpuQuery_;std::uint64_t gpuTopologyRevision_=0;GLuint gpuPositionBuffer_=0,gpuFrameBuffer_=0;const Mesh* attributeSource_=nullptr;std::array<GLuint,3> softTextures_{};
    std::shared_ptr<const Mesh> geometryOwner_;std::function<void(Shader&)> proceduralBind_;
    std::function<void()> cpuRefresh_,gpuRefresh_;
    std::shared_ptr<TerrainDrawData> terrainDraw_;
    GLuint vao_=0,vbo_=0,ebo_=0,jointBuffer_=0,jointTexture_=0;glm::vec3 center_{0},halfSize_{0};float extent_=0;
    inline static std::uint64_t nextGeometryRevision_=0;std::uint64_t geometryRevision_=0;
    std::vector<glm::mat4> palette_;std::uint64_t poseRevision_=std::numeric_limits<std::uint64_t>::max();
    struct BoneBounds {glm::vec3 low{std::numeric_limits<float>::max()},high{-std::numeric_limits<float>::max()};bool used=false;};
    std::vector<BoneBounds> boneBounds_;
    glm::vec3 skinCenter_{0},skinHalf_{0};bool skinBoundsValid_=false;
    void updateSkinBounds() {
        if(boneBounds_.size()!=palette_.size()) {
            boneBounds_.assign(palette_.size(),{});skinBoundsValid_=true;
            for(const auto& vertex:vertices_) {
                float total=0;
                for(int j=0;j<4;++j) {
                    const float weight=vertex.weights[j],joint=vertex.joints[j];total+=weight;
                    if(weight<0||!std::isfinite(weight)){skinBoundsValid_=false;return;}
                    if(weight==0)continue;
                    if(!std::isfinite(joint)||joint<0||joint!=std::floor(joint)||joint>=float(palette_.size())){skinBoundsValid_=false;return;}
                    auto& bounds=boneBounds_[static_cast<std::size_t>(joint)];bounds.used=true;
                    bounds.low=glm::min(bounds.low,vertex.position);bounds.high=glm::max(bounds.high,vertex.position);
                }
                if(std::abs(total-1.f)>0.00001f){skinBoundsValid_=false;return;}
            }
        }
        if(!skinBoundsValid_)return;
        glm::vec3 low{std::numeric_limits<float>::max()},high{-std::numeric_limits<float>::max()};
        for(std::size_t i=0;i<palette_.size();++i)if(boneBounds_[i].used) {
            const auto& bounds=boneBounds_[i];const auto& matrix=palette_[i];
            const auto center=glm::vec3(matrix*glm::vec4((bounds.low+bounds.high)*.5f,1));
            const auto half=(bounds.high-bounds.low)*.5f;
            const auto extent=glm::abs(glm::vec3(matrix[0]))*half.x+glm::abs(glm::vec3(matrix[1]))*half.y+glm::abs(glm::vec3(matrix[2]))*half.z;
            low=glm::min(low,center-extent);high=glm::max(high,center+extent);
        }
        // Include float normalization/transform error without clipping deformed limbs.
        skinCenter_=(low+high)*.5f;skinHalf_=(high-low)*.5f+glm::max(glm::abs(low),glm::abs(high))*.0001f+glm::vec3(.0001f);
    }
    GLsizei vertexCount_=0,indexCount_=0;
    std::vector<Vertex> vertices_;
    std::vector<std::uint32_t> indices_;
    static void bindVertexAttributes(){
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
        gl::EnableVertexAttribArray(14);gl::VertexAttribPointer(14,4,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,joints)));
        gl::EnableVertexAttribArray(15);gl::VertexAttribPointer(15,4,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,weights)));
    }
    void release() noexcept {
        terrainDraw_.reset();
        if(jointBuffer_)gl::DeleteBuffers(1,&jointBuffer_);if(jointTexture_)glDeleteTextures(1,&jointTexture_);jointBuffer_=jointTexture_=0;palette_.clear();
        if (ebo_) gl::DeleteBuffers(1,&ebo_);
        if (vbo_) gl::DeleteBuffers(1,&vbo_);
        if (vao_&&!geometryOwner_) gl::DeleteVertexArrays(1,&vao_);
        vao_=vbo_=ebo_=0; vertexCount_=indexCount_=0;geometryOwner_.reset();proceduralBind_={};
        gpuQuery_.reset();vertices_.clear(); indices_.clear();boneBounds_.clear();skinBoundsValid_=false;cpuRefresh_={};gpuRefresh_={};gpuPositionBuffer_=gpuFrameBuffer_=0;attributeSource_=nullptr;softTextures_={};
    }
    void swap(Mesh& other) noexcept {
        terrainDraw_.swap(other.terrainDraw_);
        geometryOwner_.swap(other.geometryOwner_);proceduralBind_.swap(other.proceduralBind_);
        std::swap(gpuFrameBuffer_,other.gpuFrameBuffer_);std::swap(attributeSource_,other.attributeSource_);gpuQuery_.swap(other.gpuQuery_);std::swap(gpuTopologyRevision_,other.gpuTopologyRevision_);std::swap(gpuPositionBuffer_,other.gpuPositionBuffer_);softTextures_.swap(other.softTextures_);cpuRefresh_.swap(other.cpuRefresh_);gpuRefresh_.swap(other.gpuRefresh_);
        std::swap(vao_,other.vao_); std::swap(vbo_,other.vbo_); std::swap(ebo_,other.ebo_);std::swap(center_,other.center_);std::swap(halfSize_,other.halfSize_);std::swap(geometryRevision_,other.geometryRevision_);std::swap(extent_,other.extent_);
        std::swap(vertexCount_,other.vertexCount_); std::swap(indexCount_,other.indexCount_);
        boneBounds_.swap(other.boneBounds_);std::swap(skinCenter_,other.skinCenter_);std::swap(skinHalf_,other.skinHalf_);std::swap(skinBoundsValid_,other.skinBoundsValid_);vertices_.swap(other.vertices_); indices_.swap(other.indices_);palette_.swap(other.palette_);std::swap(poseRevision_,other.poseRevision_);std::swap(jointBuffer_,other.jointBuffer_);std::swap(jointTexture_,other.jointTexture_);
    }
};
} // namespace engine
