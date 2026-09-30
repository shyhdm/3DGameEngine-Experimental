#pragma once
#include "Rendering/Draw/MeshRenderer.h"
#include "Rendering/Draw/InstancedRenderer.h"
#include "Rendering/Draw/IndirectRenderer.h"
#include "Rendering/Draw/DynamicBatchRenderer.h"

namespace engine {
// Unified public entry point. Destroy with the owning GL context current, before
// the window. Implementations own their resources; meshes/materials stay caller-owned.
// Shader contract: model/mvp/instanced; instance mat4 uses locations 4..7.
// VAO/array/indirect bindings are restored; selected shader/textures/uniforms remain.
class Graphics final {
public:
    Graphics():indirect_(instances_) {}
    Graphics(const Graphics&)=delete;
    Graphics& operator=(const Graphics&)=delete;
    Graphics(Graphics&&)=delete;
    Graphics& operator=(Graphics&&)=delete;

    // 能力查询
    [[nodiscard]] bool SupportsIndirect() const noexcept {
        return indirect_.SupportsIndirect();
    }
    [[nodiscard]] bool SupportsGpuWriteBarrier() const noexcept {
        return indirect_.SupportsGpuWriteBarrier();
    }

    // GPU 数据上传与同步；数据变化时调用
    // 上传实例后，需重新 UploadIndirectCommand 才能间接绘制。
    void UploadInstances(GpuDrawBatch& batch,std::span<const glm::mat4> models,
                         std::span<const glm::vec4> colors={}) {
        instances_.UploadInstances(batch,models,colors);
    }
    void UploadIndirectCommand(GpuDrawBatch& batch,const Mesh& mesh,
                               std::optional<IndirectRange> range=std::nullopt) {
        indirect_.UploadIndirectCommand(batch,mesh,range);
    }
    // GPU 写入完成后调用；命令的 baseVertex/baseInstance 必须为 0，数量与偏移不能越界。
    // firstInstance 由 UploadIndirectCommand 固定；GPU 更新命令后不允许 CPU 回退。
    void NotifyGpuWrites(GpuDrawBatch& batch,bool commandsChanged=true) {
        indirect_.NotifyGpuWrites(batch,commandsChanged);
    }

    // 普通网格绘制
    void DrawMesh(const Mesh& mesh,Shader& shader,const glm::mat4& model,
                  const glm::mat4& viewProjection,const DrawStyle& style={}) {
        mesh_.DrawMesh(mesh,shader,model,viewProjection,style);
    }
    void DrawMesh(const Mesh& mesh,Material& material,const glm::mat4& model,
                  const glm::mat4& viewProjection,const std::string& pass="Default",const DrawStyle& style={}) {
        mesh_.DrawMesh(mesh,material,model,viewProjection,pass,style);
    }

    // 实例化绘制：GpuDrawBatch 重用 GPU 数据，span 每次上传
    void DrawMeshInstanced(const Mesh& mesh,Shader& shader,GpuDrawBatch& batch,
                           const glm::mat4& viewProjection,const DrawStyle& style={}) {
        instances_.DrawMeshInstanced(mesh,shader,batch,viewProjection,style);
    }
    void DrawMeshInstanced(const Mesh& mesh,Material& material,GpuDrawBatch& batch,
                           const glm::mat4& viewProjection,const std::string& pass="Default",const DrawStyle& style={}) {
        instances_.DrawMeshInstanced(mesh,material,batch,viewProjection,pass,style);
    }
    void DrawMeshInstanced(const Mesh& mesh,Shader& shader,std::span<const glm::mat4> models,
                           const glm::mat4& viewProjection,const DrawStyle& style={}) {
        instances_.DrawMeshInstanced(mesh,shader,models,viewProjection,style);
    }
    void DrawMeshInstanced(const Mesh& mesh,Material& material,std::span<const glm::mat4> models,
                           const glm::mat4& viewProjection,const std::string& pass="Default",const DrawStyle& style={}) {
        instances_.DrawMeshInstanced(mesh,material,models,viewProjection,pass,style);
    }

    // 间接绘制：GpuDrawBatch 重用命令，span 每次生成命令
    DrawPath DrawMeshIndirect(const Mesh& mesh,Shader& shader,GpuDrawBatch& batch,
                              const glm::mat4& viewProjection,
                              IndirectPolicy policy=IndirectPolicy::AllowFallback,const DrawStyle& style={}) {
        return indirect_.DrawMeshIndirect(mesh,shader,batch,viewProjection,policy,style);
    }
    DrawPath DrawMeshIndirect(const Mesh& mesh,Material& material,GpuDrawBatch& batch,
                              const glm::mat4& viewProjection,const std::string& pass="Default",
                              IndirectPolicy policy=IndirectPolicy::AllowFallback,const DrawStyle& style={}) {
        return indirect_.DrawMeshIndirect(mesh,material,batch,viewProjection,pass,policy,style);
    }
    DrawPath DrawMeshIndirect(const Mesh& mesh,Shader& shader,std::span<const glm::mat4> models,
                              const glm::mat4& viewProjection,
                              std::optional<IndirectRange> range=std::nullopt,
                              IndirectPolicy policy=IndirectPolicy::AllowFallback,const DrawStyle& style={}) {
        return indirect_.DrawMeshIndirect(mesh,shader,models,viewProjection,range,policy,style);
    }
    DrawPath DrawMeshIndirect(const Mesh& mesh,Material& material,std::span<const glm::mat4> models,
                              const glm::mat4& viewProjection,const std::string& pass="Default",
                              std::optional<IndirectRange> range=std::nullopt,
                              IndirectPolicy policy=IndirectPolicy::AllowFallback,const DrawStyle& style={}) {
        return indirect_.DrawMeshIndirect(mesh,material,models,viewProjection,pass,range,policy,style);
    }

    // 动态批绘制：不同网格共享材质，一次 Draw Call
    void DrawDynamicBatch(std::span<const MeshDraw> draws,Material& material,const glm::mat4& viewProjection,
                          const std::string& pass="Default") {
        dynamic_.DrawDynamicBatch(draws,material,viewProjection,pass);
    }

private:
    detail::MeshRenderer mesh_;
    detail::InstancedRenderer instances_;
    detail::IndirectRenderer indirect_;
    detail::DynamicBatchRenderer dynamic_;
};
} // namespace engine
