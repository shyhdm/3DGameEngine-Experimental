#pragma once
#include "Rendering/Draw/InstancedRenderer.h"

namespace engine::detail {
class IndirectRenderer final : private DrawSupport {
public:
    explicit IndirectRenderer(InstancedRenderer& instances):instances_(instances) {
        gl::requireContext();
        context_=glfwGetCurrentContext();
        const int major=glfwGetWindowAttrib(context_,GLFW_CONTEXT_VERSION_MAJOR);
        const bool supported=major>=4 || glfwExtensionSupported("GL_ARB_draw_indirect");
        if (supported) {
            drawArraysIndirect_=reinterpret_cast<DrawArraysIndirect>(glfwGetProcAddress("glDrawArraysIndirect"));
            drawElementsIndirect_=reinterpret_cast<DrawElementsIndirect>(glfwGetProcAddress("glDrawElementsIndirect"));
        }
        if (major>4 || (major==4 && glfwGetWindowAttrib(context_,GLFW_CONTEXT_VERSION_MINOR)>=2) ||
            glfwExtensionSupported("GL_ARB_shader_image_load_store"))
            memoryBarrier_=reinterpret_cast<MemoryBarrier>(glfwGetProcAddress("glMemoryBarrier"));
    }
    [[nodiscard]] bool SupportsIndirect() const noexcept {
        return drawArraysIndirect_ && drawElementsIndirect_;
    }
    [[nodiscard]] bool SupportsGpuWriteBarrier() const noexcept { return memoryBarrier_!=nullptr; }
    void UploadIndirectCommand(GpuDrawBatch& batch,const Mesh& mesh,
                               std::optional<IndirectRange> range=std::nullopt) {
        checkContext(); checkMesh(mesh); checkBatch(batch);
        const auto command=range.value_or(IndirectRange{0,static_cast<std::uint32_t>(elementCount(mesh)),
            0,static_cast<std::uint32_t>(batch.count_)});
        checkRange(mesh,batch.count_,command);
        Bindings restore;
        // Buffer storage is target-independent: ARRAY_BUFFER also works on GL 3.3,
        // where CPU-authored commands can be executed through the fallback path.
        if (mesh.indexCount_) {
            const ElementsCommand gpu{command.elementCount,command.instanceCount,command.firstElement,0,0};
            batch.commands_.Upload(&gpu,sizeof(gpu),streamDraw);
        } else {
            const ArraysCommand gpu{command.elementCount,command.instanceCount,command.firstElement,0};
            batch.commands_.Upload(&gpu,sizeof(gpu),streamDraw);
        }
        batch.range_=command; batch.mesh_=&mesh; batch.meshVbo_=mesh.vbo_; batch.meshEbo_=mesh.ebo_;
        batch.meshVertices_=mesh.vertexCount_; batch.meshIndices_=mesh.indexCount_;
        batch.commandReady_=true; batch.gpuCommands_=false;
    }
    void NotifyGpuWrites(GpuDrawBatch& batch,bool commandsChanged=true) {
        checkContext(); checkBatch(batch);
        if (!memoryBarrier_) throw std::runtime_error("GPU buffer writes require an OpenGL memory barrier.");
        if (commandsChanged && (!SupportsIndirect() || !batch.commandReady_))
            throw std::logic_error("Prepare a native indirect command before GPU command writes.");
        if (commandsChanged) batch.gpuCommands_=true;
        // Vertex attribute and indirect-command consumers; producer is responsible
        // for any additional barriers between its own compute passes.
        memoryBarrier_(0x00000001u | (commandsChanged?0x00000040u:0u));
    }
    DrawPath DrawMeshIndirect(const Mesh& mesh,Shader& shader,GpuDrawBatch& batch,
                              const glm::mat4& viewProjection,
                              IndirectPolicy policy=IndirectPolicy::AllowFallback,const DrawStyle& style={}) {
        checkContext(); checkMesh(mesh); checkBatchCommand(batch,mesh);
        const auto& command=batch.range_;
        if (!batch.gpuCommands_ && (!command.elementCount || !command.instanceCount)) return DrawPath::NoDraw;
        const bool native=SupportsIndirect() && policy!=IndirectPolicy::ForceFallback;
        if (!native && (policy==IndirectPolicy::RequireNative || batch.gpuCommands_))
            throw std::runtime_error("GPU-authored or native-only commands cannot use the CPU fallback.");
        Bindings restore(native);
        instances_.prepare(mesh,batch,command.firstInstance);
        shader.use(); setDrawUniforms(shader,true,glm::mat4{1},viewProjection,style);
        shader.setBool("instanceColors",bool(batch.colors_));if(mesh.gpuDeformed())mesh.bindSkin(shader);
        if (!native) {
            instances_.drawInstanced(mesh,command.firstElement,static_cast<GLsizei>(command.elementCount),
                static_cast<GLsizei>(command.instanceCount));
            return DrawPath::InstancedFallback;
        }
        DrawCalls::Scope resourceScope(std::nullopt,{},{},{},0,mesh.vao_);
        gl::BindBuffer(drawIndirectBuffer,batch.commands_.id());
        if (mesh.indexCount_) drawElementsIndirect_(GL_TRIANGLES,GL_UNSIGNED_INT,nullptr);
        else drawArraysIndirect_(GL_TRIANGLES,nullptr);
        DrawCalls::record(mesh.indexCount_?"glDrawElementsIndirect":"glDrawArraysIndirect",GL_TRIANGLES,command.elementCount,command.instanceCount,!batch.gpuCommands_);
        return DrawPath::NativeIndirect;
    }
    DrawPath DrawMeshIndirect(const Mesh& mesh,Material& material,GpuDrawBatch& batch,
                              const glm::mat4& viewProjection,const std::string& pass="Default",
                              IndirectPolicy policy=IndirectPolicy::AllowFallback,const DrawStyle& style={}) {
        checkContext(); checkMesh(mesh); checkBatchCommand(batch,mesh);
        if (!batch.gpuCommands_ && (!batch.range_.elementCount || !batch.range_.instanceCount)) return DrawPath::NoDraw;
        DrawCalls::Scope passScope(std::nullopt,pass);
        material.use(pass);
        return DrawMeshIndirect(mesh,material.shader(),batch,viewProjection,policy,style);
    }
    DrawPath DrawMeshIndirect(const Mesh& mesh,Shader& shader,std::span<const glm::mat4> models,
                              const glm::mat4& viewProjection,
                              std::optional<IndirectRange> range=std::nullopt,
                              IndirectPolicy policy=IndirectPolicy::AllowFallback,const DrawStyle& style={}) {
        checkContext(); checkMesh(mesh); checkInstances(models);
        const auto command=range.value_or(IndirectRange{0,static_cast<std::uint32_t>(elementCount(mesh)),
            0,static_cast<std::uint32_t>(models.size())});
        checkRange(mesh,models.size(),command);
        if (!command.elementCount || !command.instanceCount) return DrawPath::NoDraw;
        const bool native=SupportsIndirect() && policy!=IndirectPolicy::ForceFallback;
        if (!native && policy==IndirectPolicy::RequireNative)
            throw std::runtime_error("Indirect drawing requires OpenGL 4.0 or GL_ARB_draw_indirect.");
        instances_.UploadInstances(streamBatch_,models);
        UploadIndirectCommand(streamBatch_,mesh,command);
        return DrawMeshIndirect(mesh,shader,streamBatch_,viewProjection,policy,style);
    }
    DrawPath DrawMeshIndirect(const Mesh& mesh,Material& material,std::span<const glm::mat4> models,
                              const glm::mat4& viewProjection,const std::string& pass="Default",
                              std::optional<IndirectRange> range=std::nullopt,
                              IndirectPolicy policy=IndirectPolicy::AllowFallback,const DrawStyle& style={}) {
        checkContext(); checkMesh(mesh); checkInstances(models);
        checkRange(mesh,models.size(),range.value_or(IndirectRange{0,
            static_cast<std::uint32_t>(elementCount(mesh)),0,static_cast<std::uint32_t>(models.size())}));
        if (models.empty() || (range && (!range->elementCount || !range->instanceCount))) return DrawPath::NoDraw;
        DrawCalls::Scope passScope(std::nullopt,pass);
        material.use(pass);
        return DrawMeshIndirect(mesh,material.shader(),models,viewProjection,range,policy,style);
    }
private:
    using DrawArraysIndirect=void(APIENTRY*)(GLenum,const void*);
    using DrawElementsIndirect=void(APIENTRY*)(GLenum,GLenum,const void*);
    using MemoryBarrier=void(APIENTRY*)(GLbitfield);
    using ElementsCommand=GpuDrawBatch::ElementsCommand;
    using ArraysCommand=GpuDrawBatch::ArraysCommand;
    DrawArraysIndirect drawArraysIndirect_=nullptr;
    DrawElementsIndirect drawElementsIndirect_=nullptr;
    MemoryBarrier memoryBarrier_=nullptr;
    InstancedRenderer& instances_;
    GpuDrawBatch streamBatch_;
};
} // namespace engine::detail
