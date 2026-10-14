#pragma once
#include "Rendering/Mesh.h"
#include "Rendering/Material.h"
#include "Rendering/Graphics/GpuBuffer.h"
#include <optional>

namespace engine {
// Main scene settings; shadow and UI passes keep their own render state.
enum class LightingModel { BlinnPhong=0, CookTorranceGGX=1 };
struct LightingSettings {
    float exposureEV=0.76f;
    float environmentStrength=0.60f;
};
struct RayTracingSettings {
    float resolution=1.f;
    int samples=10,bounces=2,giSamples=2;
    bool denoise=true,reuse=true;
    bool hardware=true;
    bool directTextureSampling=true;
    int textureResolution=0; // 0: automatic; fixed resolution permits equal-quality comparisons.
    bool radianceCascades=false;
    bool spatialProbeLod=false;
    bool probeLodDebug=false;
    bool showProbes=false;
    float probeLodPixels=64.f;
    int cascadeCount=3,gatherCascade=0;
    float cascadeDistanceMultiplier=1.f,probeStepMultiplier=1.f;
    bool screenProbeGI=true;
    bool worldSpaceGI=true;
    bool roughReflectionReuse=true;
    bool giFallbackQueue=true; // Hardware-only scheduling; no lighting approximation.
    bool operator==(const RayTracingSettings&)const=default;
};
// Probe banks are tiled into the existing shared image. Keep this layout in
// sync with probeAddress() in RayProbeGI.glsl, including tiny viewports.
struct ScreenProbeLayout {
    static constexpr int spacing=4,components=6,banks=2;
    int columns,rows,tileColumns,tileRows,baseLayer;
    ScreenProbeLayout(int width,int height,bool soft):
        columns((width+spacing-1)/spacing),rows((height+spacing-1)/spacing),
        tileColumns(width/columns),tileRows(height/rows),baseLayer(soft?15:13){}
    int capacity()const{return tileColumns*tileRows;}
    int layers()const{return baseLayer+(components*banks+capacity()-1)/capacity();}
    glm::ivec3 address(int bank,int component)const{
        int slot=bank*components+component,tile=slot%capacity();
        return {tile%tileColumns*columns,tile/tileColumns*rows,baseLayer+slot/capacity()};
    }
};
struct VolumetricFogSettings {
    bool enabled=true;
    float density=.035f,anisotropy=.5f,distance=40.f;
    float heightFalloff=.1f,baseHeight=0.f;
    glm::vec3 albedo{.9f};
    bool operator==(const VolumetricFogSettings&)const=default;
};
struct BloomSettings {
    bool enabled=true;
    float strength=.15f,threshold=1.f,radius=1.f;
    bool operator==(const BloomSettings&)const=default;
};
struct LensFlareSettings {
    bool enabled=true;
    float strength=.15f,threshold=4.f,ghostSpacing=.4f,haloRadius=.3f,chromaticAberration=.003f;
    float starStrength=.2f,starLength=.12f,rotation=0.f,apertureSoftness=.25f;
    int apertureShape=0;
    bool operator==(const LensFlareSettings&)const=default;
};
struct CausticSettings {
    bool enabled=false;
    int photonResolution=128;
    // Retain the saved radius field for compatibility; PDS smoothing s=radius/.035*2.
    float radius=.0875f,strength=1.f,maxDistance=1.5f;
    bool operator==(const CausticSettings&)const=default;
};
struct RenderSettings {
    LightingModel lightingModel=LightingModel::CookTorranceGGX;
    LightingSettings blinnPhong{0.0f,1.0f};
    LightingSettings cookTorranceGGX{0.76f,0.60f};
    LightingSettings& lighting() noexcept {
        return lightingModel==LightingModel::BlinnPhong?blinnPhong:cookTorranceGGX;
    }
    const LightingSettings& lighting() const noexcept {
        return lightingModel==LightingModel::BlinnPhong?blinnPhong:cookTorranceGGX;
    }
    VolumetricFogSettings volumetricFog{};
    BloomSettings bloom{};
    LensFlareSettings lensFlare{};
    CausticSettings caustics{};
    bool skybox=true;
    bool rayTracing=false;
    RayTracingSettings rayParameters{};
    bool wireframe=false;
    bool depthTest=true,depthWrite=true,cullBackFaces=true;
    float lineWidth=1.0f;
    glm::vec3 background{0.10f,0.16f,0.24f};
};
// Per-object values shared by ordinary, instanced and batched rendering.
struct DrawStyle {
    glm::vec2 textureTiling{1.0f};
    // Omit overrides to retain the material's values.
    std::optional<float> specularStrength;
    std::optional<float> shininess;
    glm::mat4 instanceRotation{1.0f}; // Shared local rotation, applied after each instance model.
    bool uniformScaleInstances=false; // Only enable for rotation + uniform nonzero scale.
};
struct MeshDraw {
    const Mesh* mesh=nullptr; // Non-owning; must remain alive during the call.
    glm::mat4 model{1.0f};
    DrawStyle style{};
};
struct IndirectRange {
    std::uint32_t firstElement=0; // Index offset for indexed meshes, otherwise vertex offset.
    std::uint32_t elementCount=0;
    std::uint32_t firstInstance=0;
    std::uint32_t instanceCount=0;
};
enum class DrawPath { NoDraw, NativeIndirect, InstancedFallback };
enum class IndirectPolicy { AllowFallback, RequireNative, ForceFallback };

} // namespace engine

namespace engine {
namespace detail { class DrawSupport; class MeshRenderer; class InstancedRenderer; class IndirectRenderer; class DynamicBatchRenderer; }
// Persistent GPU storage. Upload only when data changes; drawing never rewrites it.
// Destroy on its owning render thread with its context current, before the window.
// Raw handles are for future compute integration, not ownership transfer. Producers
// must stay within allocated bounds and call Graphics::NotifyGpuWrites after dispatch.
class GpuDrawBatch final {
public:
    struct ElementsCommand {
        std::uint32_t count,instanceCount,firstIndex;
        std::int32_t baseVertex;
        std::uint32_t baseInstance;
    };
    struct ArraysCommand { std::uint32_t count,instanceCount,first,baseInstance; };
    static_assert(sizeof(ElementsCommand)==20 && sizeof(ArraysCommand)==16);
    GpuDrawBatch()=default;
    ~GpuDrawBatch() { release(); }
    GpuDrawBatch(const GpuDrawBatch&)=delete;
    GpuDrawBatch& operator=(const GpuDrawBatch&)=delete;
    GpuDrawBatch(GpuDrawBatch&& other) noexcept { swap(other); }
    GpuDrawBatch& operator=(GpuDrawBatch&& other) noexcept {
        if (this!=&other) { release(); swap(other); }
        return *this;
    }
    [[nodiscard]] GLuint instanceBuffer() const noexcept { return instances_.id(); }
    [[nodiscard]] GLuint colorBuffer() const noexcept { return colors_.id(); }
    [[nodiscard]] GLuint commandBuffer() const noexcept { return commands_.id(); }
    [[nodiscard]] std::size_t instanceCount() const noexcept { return count_; }
    [[nodiscard]] bool hasIndirectCommand() const noexcept { return commandReady_; }
private:
    friend class detail::DrawSupport;
    friend class detail::MeshRenderer;
    friend class detail::InstancedRenderer;
    friend class detail::IndirectRenderer;
    friend class detail::DynamicBatchRenderer;
    GLFWwindow* context_=nullptr;
    GpuBuffer instances_,commands_,colors_;
    std::size_t count_=0;
    const Mesh* mesh_=nullptr;
    GLuint meshVbo_=0,meshEbo_=0;
    GLsizei meshVertices_=0,meshIndices_=0;
    IndirectRange range_{};
    bool commandReady_=false,gpuCommands_=false;
    void release() noexcept {
        commands_=GpuBuffer{}; instances_=GpuBuffer{}; colors_=GpuBuffer{}; context_=nullptr; count_=0; mesh_=nullptr;
        meshVbo_=meshEbo_=0; meshVertices_=meshIndices_=0;
        range_={}; commandReady_=gpuCommands_=false;
    }
    void swap(GpuDrawBatch& other) noexcept {
        std::swap(context_,other.context_); std::swap(instances_,other.instances_);
        std::swap(colors_,other.colors_); std::swap(commands_,other.commands_); std::swap(count_,other.count_);
        std::swap(mesh_,other.mesh_); std::swap(meshVbo_,other.meshVbo_); std::swap(meshEbo_,other.meshEbo_);
        std::swap(meshVertices_,other.meshVertices_); std::swap(meshIndices_,other.meshIndices_);
        std::swap(range_,other.range_); std::swap(commandReady_,other.commandReady_); std::swap(gpuCommands_,other.gpuCommands_);
    }
};

} // namespace engine

namespace engine::detail {
// Shared validation and GL state restoration; contains no draw submission policy.
class DrawSupport {
protected:
    DrawSupport() { gl::requireContext(); context_=glfwGetCurrentContext(); }
    DrawSupport(const DrawSupport&)=delete;
    DrawSupport& operator=(const DrawSupport&)=delete;
    GLFWwindow* context_=nullptr;
    static constexpr GLenum streamDraw=0x88E0,drawIndirectBuffer=0x8F3F,drawIndirectBinding=0x8F43;
    struct Bindings {
        GLint vao=0,array=0,indirect=0;
        bool restoreIndirect;
        explicit Bindings(bool withIndirect=false):restoreIndirect(withIndirect) {
            glGetIntegerv(gl::VertexArrayBinding,&vao);
            glGetIntegerv(gl::ArrayBufferBinding,&array);
            if (restoreIndirect) glGetIntegerv(drawIndirectBinding,&indirect);
        }
        ~Bindings() {
            gl::BindVertexArray(static_cast<GLuint>(vao));
            gl::BindBuffer(gl::ArrayBuffer,static_cast<GLuint>(array));
            if (restoreIndirect) gl::BindBuffer(drawIndirectBuffer,static_cast<GLuint>(indirect));
        }
    };

    void checkContext() const {
        gl::requireContext();
        if (glfwGetCurrentContext()!=context_) throw std::logic_error("Graphics used with a different OpenGL context.");
    }
    void checkBatchContext(const GpuDrawBatch& batch) const {
        if (batch.context_ && batch.context_!=context_)
            throw std::logic_error("GPU batch belongs to a different OpenGL context.");
    }
    void checkBatch(const GpuDrawBatch& batch) const {
        checkBatchContext(batch);
        if (!batch.instances_) throw std::logic_error("Upload instance data before drawing a GPU batch.");
    }
    void checkBatchCommand(const GpuDrawBatch& batch,const Mesh& mesh) const {
        checkBatch(batch);
        if (!batch.commandReady_ || batch.mesh_!=&mesh || batch.meshVbo_!=mesh.vbo_ ||
            batch.meshEbo_!=mesh.ebo_ || batch.meshVertices_!=mesh.vertexCount_ || batch.meshIndices_!=mesh.indexCount_)
            throw std::logic_error("Prepare an indirect command for this mesh and instance storage before drawing.");
        checkRange(mesh,batch.count_,batch.range_);
    }
    static void checkMesh(const Mesh& mesh) {
        if (!mesh.vao_) throw std::logic_error("Mesh has no vertex data or has been moved.");
    }
    static void checkInstances(std::span<const glm::mat4> models) {
        if (models.size()>static_cast<std::size_t>(std::numeric_limits<GLsizei>::max()) ||
            models.size_bytes()>static_cast<std::size_t>(std::numeric_limits<std::ptrdiff_t>::max()))
            throw std::length_error("Too many mesh instances.");
    }
    static GLsizei elementCount(const Mesh& mesh) { return mesh.indexCount_?mesh.indexCount_:mesh.vertexCount_; }
    static void checkRange(const Mesh& mesh,std::size_t instances,const IndirectRange& range) {
        if (static_cast<std::uint64_t>(range.firstElement)+range.elementCount>static_cast<std::uint64_t>(elementCount(mesh)) ||
            static_cast<std::uint64_t>(range.firstInstance)+range.instanceCount>instances)
            throw std::out_of_range("Indirect draw range exceeds mesh or instance data.");
        if (range.firstElement%3 || range.elementCount%3)
            throw std::invalid_argument("Indirect triangle ranges must start and end on triangle boundaries.");
    }
    static void setDrawUniforms(Shader& shader,bool instanced,const glm::mat4& model,
                                const glm::mat4& viewProjection,const DrawStyle& style) {
        auto batch=shader.uniformBatch();
        shader.setBool("instanced",instanced);shader.setBool("skinned",false);
        shader.setBool("dynamicBatch",false);
        shader.setBool("indexedTransforms",false);
        shader.setBool("instanceColors",false);
        shader.setBool("uniformScaleInstances",instanced && style.uniformScaleInstances);
        shader.setMatrix4("instanceRotation",style.instanceRotation);
        shader.setBool("softGpu",false);
        shader.setMatrix4("model",model);
        shader.setMatrix4("mvp",instanced?viewProjection:viewProjection*model);
        shader.setVector2("textureTiling",style.textureTiling);
        if (style.specularStrength) shader.setFloat("specularStrength",*style.specularStrength);
        if (style.shininess) shader.setFloat("shininess",*style.shininess);
    }
};
} // namespace engine::detail
