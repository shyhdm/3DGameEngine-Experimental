#pragma once
#include "Scene/Scene.h"
#include <map>
#include "Rendering/TerrainRaycast.h"
#include "Rendering/TerrainWorldLod.h"
#include "Rendering/RayTracing/RayReflections.h"
#include "Rendering/ShadowMap.h"
#include "Rendering/DirectionalShadowView.h"
#include "Rendering/ShaderAssets.h"
#include "Rendering/PunctualShadowMap.h"
#include "Rendering/EnvironmentLighting.h"
#include "Rendering/SkyboxRenderer.h"
#include "Rendering/Graphics/Graphics.h"
#include "Rendering/Models/ModelLibrary.h"
#include "Rendering/Models/StaticModelBatches.h"
#include "Rendering/SceneInstanceBatches.h"
#include "Rendering/TerrainBatchRenderer.h"
#include "Rendering/RayTracing/RayMotionHistory.h"
#include "Rendering/MaterialLibrary.h"
#include "Rendering/SpecialSurfaceRenderer.h"
#include "Rendering/PbrLighting.h"
#include "Rendering/Effects/OutlineEffect.h"
#include "Rendering/Effects/VolumetricFog.h"
#include "Rendering/Effects/BloomEffect.h"
#include "Rendering/Effects/AntiAliasingEffect.h"
#include "Rendering/Effects/CausticEffect.h"
#include "Rendering/Effects/LocalCaustics.h"
#include "Rendering/Effects/SubsurfaceEffect.h"
#include "Rendering/Effects/AmbientOcclusion.h"
#include "Rendering/Effects/ScreenSpaceGI.h"
#include "Rendering/Effects/ScreenSpaceReflections.h"
#include "Rendering/Effects/ScatterThickness.h"
#include "Physics/DebugTools/PhysicsDebugRenderer.h"

namespace engine {
class SceneRenderer final {
public:
    SceneRenderer(Scene& scene,const std::filesystem::path& shaderPath,std::shared_ptr<SceneRenderResources> resources={})
        :scene_(scene),resources_(std::move(resources)),shaderOwner_(acquireLighting(resources_,shaderPath)),shader_(*shaderOwner_),cube_(Mesh::cube()),plane_(ground()),environmentOwner_(acquireEnvironment(resources_,shaderPath)),environment_(*environmentOwner_),skyboxOwner_(acquireSkybox(resources_,shaderPath)),skybox_(*skyboxOwner_),material_(shader_),shadowMaterial_(shader_),outline_(shaderPath),subsurface_(ShaderAssets::rootFromLighting(shaderPath)/"PostProcess"/"Subsurface.glsl"),screenSpaceReflections_(ShaderAssets::rootFromLighting(shaderPath)/"PostProcess"/"ScreenSpaceReflections.glsl"),screenSpaceGI_(ShaderAssets::rootFromLighting(shaderPath)/"PostProcess"/"ScreenSpaceGI.glsl"),ambientOcclusion_(ShaderAssets::rootFromLighting(shaderPath)/"PostProcess"/"AmbientOcclusion.glsl"),fog_(ShaderAssets::rootFromLighting(shaderPath)/"Environment"/"VolumetricFog.comp"),bloom_(ShaderAssets::rootFromLighting(shaderPath)/"PostProcess"/"Bloom.glsl"),antiAliasing_(ShaderAssets::rootFromLighting(shaderPath)/"PostProcess"/"AntiAliasing.glsl") {
        if(resources_&&!resources_->terrainSurfaces)resources_->terrainSurfaces=TerrainSurfaceGpu::acquire();
        TerrainSurfaceLibrary::instance().initialize(ShaderAssets::rootFromLighting(shaderPath).parent_path());
        rayShaderPath_=ShaderAssets::rootFromLighting(shaderPath);
        environment_.configure(material_);
        material_.set("hasShadowMap",true);material_.set("shadowMap",1);
        material_.set("shadowBias",.0002f);material_.set("shadowStrength",.85f);
        material_.set("shadowFilterRadius",2);
    }
    void setRenderResources(const std::shared_ptr<SceneRenderResources>& resources) {if(!resources_)resources_=resources;if(resources_&&!resources_->terrainSurfaces)resources_->terrainSurfaces=TerrainSurfaceGpu::acquire();}
    std::string rasterDebugText()const{return rasterDiagnostics_.text();}
    RasterDiagnostics::Sample rasterDebugFrame()const noexcept{return rasterDiagnostics_.latest();}
    std::string volumetricFogStatus()const{return fog_.status();}
    std::uint64_t shadowTriangleCount()const{return shadowTriangles_;}
    std::uint64_t triangleCount()const{return renderedTriangles_;}
    nlohmann::json softDiagnostics()const{return instanceBatches_.softDiagnostics();}
    Shader& shader() noexcept { return shader_; }
    const Mesh& objectMesh(const Object& object) {
        if(object.surfaceBody)return object.surfaceBody->mesh();
        if(object.softBody)return object.softBody->GetMesh();
        if(object.meshRenderer->terrainEnabled&&object.meshRenderer->terrain)return object.meshRenderer->terrainMesh();
        if(object.meshRenderer->groundSlab) {
            auto& renderer=*object.meshRenderer;const auto matrix=objectMatrix(object);
            const float repeat=renderer.material.groundRepeatMeters;
            if(!renderer.groundGpu||renderer.groundGpuMatrix!=matrix||renderer.groundGpuRepeat!=repeat) {
                const auto source=plane_.vertices();std::vector<Vertex> vertices(source.begin(),source.end());
                const auto textureMatrix=terrainTextureScale(matrix);
                for(auto& vertex:vertices)vertex.texCoord=vertex.texCoord1=vertex.texCoord2=groundTextureCoordinate(glm::vec3(textureMatrix*glm::vec4(vertex.position,1)),repeat);
                renderer.groundGpu=std::make_shared<Mesh>(vertices,plane_.indices());renderer.groundGpuMatrix=matrix;renderer.groundGpuRepeat=repeat;
            }
            return *renderer.groundGpu;
        }
        if(object.meshRenderer->importedModel) return models_.Get(object.meshRenderer->importedModel);
        return object.meshRenderer->model==ModelType::Box?cube_:models_.Get(object.meshRenderer->model);
    }
    std::array<glm::mat4,5> terrainShadowViews()const {
        std::array<glm::mat4,5> views;views[0]=scene_.camera()->projection(float(std::max(1,renderWidth_))/std::max(1,renderHeight_))*scene_.camera()->view();
        for(int c=0;c<cascades_.count;++c)views[c+1]=cascades_.matrices[c];return views;
    }
    template<class Visitor> void visitMeshes(const Object& object,Visitor&& visitor,bool geometryOnly=false,bool preserveCull=true,float rayRadius=0) {
        if(object.meshRenderer&&object.meshRenderer->terrainResizeHidden)return;
        if(object.meshRenderer&&object.meshRenderer->terrainOwner&&object.meshRenderer->terrainOwner!=object.id()){const auto* root=scene_.findObject(object.meshRenderer->terrainOwner);if(!root||!root->meshRenderer||!root->meshRenderer->terrainEnabled||root->meshRenderer->terrainOwner!=root->id())return;}
        if(object.meshRenderer&&object.meshRenderer->terrainOwner==object.id()) {
            if(geometryOnly){if(auto* world=scene_.terrainWorldLod(object.id());world&&world->owner()&&scene_.camera()){
                auto views=terrainShadowViews();auto activeViews=std::span<const glm::mat4>(views.data(),cascades_.count+1);
                if(rayRadius>0){views[0]=glm::ortho(-rayRadius,rayRadius,-rayRadius,rayRadius,-rayRadius,rayRadius)*glm::translate(glm::mat4(1),-scene_.camera()->position);activeViews=std::span<const glm::mat4>(views.data(),1);}
                world->prepare(scene_.camera()->position,activeViews);for(const auto& patch:world->patches())visitor(*patch.mesh,patch.matrix,static_cast<const ImportedPart*>(nullptr));
            } else for(const auto& tile:scene_.objects())if(tile->id()!=object.id()&&tile->meshRenderer&&tile->meshRenderer->terrainOwner==object.id())visitMeshes(*tile,visitor,true,preserveCull,rayRadius);}
            return;
        }
        if(!geometryOnly)if(auto* world=scene_.terrainWorldLod(object.id());world&&world->owns(object.id())) {
            if(!world->drawOwner(object.id()))return;
            const auto* camera=scene_.camera();if(!camera)return;
            std::array<glm::mat4,5> views{};std::span<const glm::mat4> activeViews;
            if(preserveCull&&terrainCulling_&&renderWidth_>0&&renderHeight_>0){views=terrainShadowViews();activeViews=std::span<const glm::mat4>(views.data(),cascades_.count+1);}
            if(rayRadius>0){views[0]=glm::ortho(-rayRadius,rayRadius,-rayRadius,rayRadius,-rayRadius,rayRadius)*glm::translate(glm::mat4(1),-camera->position);activeViews=std::span<const glm::mat4>(views.data(),1);}
            world->prepare(camera->position,activeViews);
            for(const auto& patch:world->patches())if(patch.owner==object.id())visitor(*patch.mesh,patch.matrix,static_cast<const ImportedPart*>(nullptr));
            return;
        }
        if(object.softBody){
            const auto data=object.meshRenderer->importedModel;
            if(object.softBody->IsImported()&&data&&!data->parts.empty()) {
                for(std::size_t i=0;i<data->parts.size();++i)visitor(object.softBody->GetPartMesh(i),glm::mat4(1),&data->parts[i]);
            }else visitor(object.softBody->GetMesh(),glm::mat4(1),static_cast<const ImportedPart*>(nullptr));return;
        }
        if(object.meshRenderer&&object.meshRenderer->terrainEnabled&&object.meshRenderer->terrain) {
            auto& renderer=*object.meshRenderer;if(!renderer.terrainLodGpu)renderer.terrainLodGpu=std::make_shared<TerrainLodMesh>();
            const auto matrix=objectMatrix(object);const auto* camera=scene_.camera();
                        std::array<glm::mat4,5> views{};std::span<const glm::mat4> activeViews;
            if(camera&&preserveCull&&terrainCulling_&&renderWidth_>0&&renderHeight_>0){views=terrainShadowViews();activeViews=std::span<const glm::mat4>(views.data(),cascades_.count+1);}
            if(camera&&rayRadius>0){views[0]=glm::ortho(-rayRadius,rayRadius,-rayRadius,rayRadius,-rayRadius,rayRadius)*glm::translate(glm::mat4(1),-camera->position);activeViews=std::span<const glm::mat4>(views.data(),1);}
            auto textureMatrix=terrainTextureScale(matrix);
            if(renderer.terrainOwner)if(const auto* root=scene_.findObject(renderer.terrainOwner))textureMatrix=glm::inverse(root->matrix())*matrix;
            renderer.terrainLodGpu->prepare(renderer.terrain,matrix,camera?camera->position:glm::vec3(matrix[3]),renderer.terrainLodEnabled&&camera,activeViews,&textureMatrix,renderer.terrainLodStrength);
            for(const auto& patch:renderer.terrainLodGpu->patches())visitor(*patch.mesh,matrix,static_cast<const ImportedPart*>(nullptr));
            return;
        }
        if(object.assembly)object.assembly->sync();
        if(object.assembly&&object.assembly->hasSoft()) {
            const auto& data=*object.meshRenderer->importedModel;std::vector<std::size_t> offsets(object.assembly->parts().size());
            for(const auto& part:data.parts){const auto& nodes=object.assembly->parts();auto it=std::find_if(nodes.begin(),nodes.end(),[&](const auto& node){return node.node==part.node;});
                if(it!=nodes.end()&&it->soft){const auto i=std::size_t(it-nodes.begin());visitor(it->softCache->GetPartMesh(offsets[i]++),glm::mat4(1),&part);}
                else {const auto fallback=objectMatrix(object)*part.transform;visitor(models_.Get(part.mesh),object.assembly->matrix(part.node,fallback),&part);}}
            return;
        }
        const auto data=object.meshRenderer->importedModel;
        if(data&&!data->parts.empty()) {
            if(auto* pose=object.meshRenderer->pose()) {
                const auto rootMatrix=objectMatrix(object);
                std::vector<std::optional<glm::mat4>> editedNodes;
                if(object.assembly)for(const auto& node:object.assembly->parts())if(node.body->poseRevision()>0&&node.node<data->nodes.size()) {
                    if(editedNodes.empty())editedNodes.resize(data->nodes.size());
                    editedNodes[node.node]=node.body->GetMatrix()*node.meshTransform;
                }
                for(std::size_t i=0;i<data->parts.size();++i) {
                    const auto& part=data->parts[i];auto matrix=rootMatrix*pose->transforms[i];
                    if(part.node<editedNodes.size()&&editedNodes[part.node]) {
                        const auto original=rootMatrix*part.transform;
                        if(std::abs(glm::determinant(original))>1e-12f)matrix=*editedNodes[part.node]*glm::inverse(original)*matrix;
                    }
                    visitor(models_.Get(pose->meshes[i]),matrix,&part);
                }
                return;
            }
            if(geometryOnly&&!data->nodes.empty()) {
                for(std::size_t node=0;node<data->nodes.size();++node) {
                    const ImportedPart* first=nullptr;bool compatible=true;
                    const auto sided=[&](const ImportedPart& p){const auto i=static_cast<std::size_t>(&p-data->parts.data());return i<object.meshRenderer->materialSlots.size()?object.meshRenderer->materialSlots[i].material.doubleSided:p.material.doubleSided;};
                    for(const auto& part:data->parts)if(part.node==node){if(!first)first=&part;else if(preserveCull&&sided(part)!=sided(*first))compatible=false;
                        const auto i=static_cast<std::size_t>(&part-data->parts.data());const auto& settings=i<object.meshRenderer->materialSlots.size()?object.meshRenderer->materialSlots[i].material:part.material;if(preserveCull&&(settings.alphaMode!=0||settings.transparent(usesPbr())))compatible=false;}
                    if(!first)continue;
                    if(compatible) {
                        const auto fallback=objectMatrix(object)*first->transform;
                        visitor(models_.Get(data->nodes[node].mesh),object.assembly?object.assembly->matrix(node,fallback):fallback,first);
                    } else for(const auto& part:data->parts)if(part.node==node){const auto fallback=objectMatrix(object)*part.transform;visitor(models_.Get(part.mesh),object.assembly?object.assembly->matrix(node,fallback):fallback,&part);}
                }
            } else for(const auto& part:data->parts){const auto fallback=objectMatrix(object)*part.transform;
                visitor(models_.Get(part.mesh),object.assembly?object.assembly->matrix(part.node,fallback):fallback,&part);}
        } else visitor(objectMesh(object),objectMatrix(object),static_cast<const ImportedPart*>(nullptr));
    }
    bool raycastObject(const Object& object,glm::vec3 origin,glm::vec3 ray,float& distance,glm::vec3& normal,std::size_t* node=nullptr) {
        if(object.surfaceBody){
            if(node)*node=Scene::noNode;
            return object.surfaceBody->raycast(origin,ray,distance,normal);
        }
        if(object.meshRenderer&&object.meshRenderer->terrainOwner&&object.meshRenderer->terrainOwner!=object.id()){const auto* root=scene_.findObject(object.meshRenderer->terrainOwner);if(!root||!root->meshRenderer||!root->meshRenderer->terrainEnabled||root->meshRenderer->terrainOwner!=root->id())return false;}
        if(object.meshRenderer&&object.meshRenderer->terrainOwner==object.id())return false;
        if(object.meshRenderer&&object.meshRenderer->terrainEnabled&&object.meshRenderer->terrain){if(node)*node=Scene::noNode;return raycastTerrain(*object.meshRenderer->terrain,objectMatrix(object),origin,ray,distance,normal);}
        bool hit=false;visitMeshes(object,[&](const Mesh& mesh,const glm::mat4& matrix,const ImportedPart* part){if(mesh.raycast(matrix,origin,ray,distance,normal)){hit=true;if(node)*node=part?part->node:Scene::noNode;}});return hit;
    }
    static glm::mat4 objectMatrix(const Object& object) {
        if(object.surfaceBody)return glm::mat4(1);
        auto matrix=object.matrix();
        if(object.meshRenderer->groundSlab) {
            if(object.meshRenderer->terrainEnabled)return object.terrainMatrix();
            matrix=glm::scale(matrix,glm::vec3{0.005f,1,0.005f});
        }
        return matrix;
    }
    void resetRayTracingScene() {
        rayFailed_=false;rayError_.clear();rayMotion_.clear();taaMotion_.clear();antiAliasing_.resetHistory();caustics_.reset();causticFailed_=false;
        if(reflections_)reflections_->resetScene();
        else {rayCapabilityChecked_=false;glFinish();}
        for(const auto* name:materialMapNames)material_.clearTexture(name);
        materialTextures_.clear();
        transparentDraws_.clear();scatterDraws_.clear();bodyDraws_.clear();preparedMainDraws_.clear();preparedShadowDraws_.clear();
        transparentBuffers_.clear();instanceBatches_.clear();staticBatches_.clear();models_.clearImported();
        directionalShadowCache_={};punctualShadowStates_.clear();++fogShadowRevision_;
        cascadeCount_=0;
    }
    bool rayTracingHardwareSupported() {
        if(!usesPbr())return false;
        if(!reflections_&&!rayCapabilityChecked_) {
            rayCapabilityChecked_=true;
            try{ensureRayTracing();}
            catch(const std::exception& e){rayError_=e.what();}
        }
        return reflections_&&reflections_->hardwareSupported();
    }
    bool rayTracingHardwareActive()const noexcept{return usesPbr()&&!scene_.renderSettings().wireframe&&scene_.renderSettings().rayTracing&&reflections_&&reflections_->hardwareActive();}
    void setRayTracingDiagnostics(bool value){rayDiagnostics_=value;if(reflections_)reflections_->setDiagnosticsEnabled(value);}
    std::vector<double> rayTracingDebugSamples()const {
        return usesPbr()&&scene_.renderSettings().rayTracing&&rayTracingStatus().empty()&&reflections_?reflections_->debugCpuSamples():std::vector<double>{};
    }
    std::string rayTracingDebugText()const {
        const auto& settings=scene_.renderSettings();const auto& p=settings.rayParameters;
        if(!usesPbr()||!settings.rayTracing)return "RayTracing OFF\n";
        const auto status=rayTracingStatus();
        const char* backend=rayTracingHardwareActive()?"Hardware":reflections_&&reflections_->preparing()?"Hardware preparing":"Software BVH";
        char line[256];std::snprintf(line,sizeof(line),"RayTracing ON | %s | Scale %.2fx\nSamples %d | Bounces %d | Denoise %s | Reuse %s\n",backend,p.resolution,p.samples,p.bounces,p.denoise?"ON":"OFF",p.reuse?"ON":"OFF");std::string text=line;
        if(!status.empty())text+="Status: "+status+'\n';
        if(reflections_&&reflections_->active()&&status.empty())text+=reflections_->debugText();return text;
    }
    std::string rayTracingStatus()const {
        const auto& settings=scene_.renderSettings();
        if(!usesPbr()||!settings.rayTracing)return {};
        if(settings.wireframe)return "线框模式下不运行光追";
        if(!settings.depthTest||!settings.depthWrite)return "光追需要开启深度测试和深度写入";
        if(rayFailed_)return "光追未运行："+rayError_;
        if(settings.rayParameters.hardware&&reflections_&&!reflections_->hardwareError().empty())
            return "硬件光追已回退："+reflections_->hardwareError()+"（切换或重载场景时重试）";
        if(settings.rayParameters.hardware&&reflections_&&!reflections_->hardwareSupported())return "硬件光追不可用，使用软件光追";
        if(reflections_&&reflections_->noGeometry())return "光追范围内没有可追踪的几何体";
        if(reflections_&&reflections_->preparing())return "正在准备光追…";
        if(reflections_&&reflections_->active())return {};
        return "光追尚未产生画面";
    }
    void render(PhysicsWorld& physics,int width,int height,const Object* preview=nullptr) {
        shader_.pollSurfaces();
        TextureFiltering::setLevel(scene_.renderSettings().anisotropicFiltering);
        renderedTriangles_=shadowTriangles_=0;
        if (width<=0 || height<=0) return;
        RasterDiagnostics::Frame diagnosticFrame(rasterDiagnostics_);
        const auto diagnosticStart=SceneInstanceBatches::instanceBatchStats();
        const auto diagnosticCamera=scene_.camera()?scene_.camera()->view():glm::mat4(1);
        rasterDiagnostics_.add(RasterDiagnostics::CameraChanged,diagnosticCamera!=diagnosticView_);diagnosticView_=diagnosticCamera;
        auto diagnosticStage=RasterDiagnostics::Clock::now();
        const auto diagnosticMark=[&](RasterDiagnostics::Phase phase){const auto now=RasterDiagnostics::Clock::now();diagnosticFrame.owner.mark(phase,std::chrono::duration<double,std::milli>(now-diagnosticStage).count());diagnosticStage=now;};
        renderWidth_=width;renderHeight_=height;staticBatches_.beginFrame();
        DrawCalls::Scope sceneScope(DrawCalls::Stage::Scene,"Lit");
        transparentDraws_.clear();scatterDraws_.clear();TransparentState restoreTransparency;glDisable(GL_BLEND);material_.set("hasSceneReflections",false);material_.set("hasSceneGi",false);material_.set("hasSceneAo",false);material_.set("hasSceneColor",false);material_.set("hasRayReflections",false);material_.set("hasCaustics",false);if(!scene_.renderSettings().caustics.enabled)causticFailed_=false;
        if(!scene_.camera()) {
            const auto& background=scene_.renderSettings().background;
            glClearColor(background.x,background.y,background.z,1);
            glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);return;
        }
        struct RenderStateGuard {
            GLint mode[2]{},depthFunc=GL_LESS,cullMode=GL_BACK,frontFace=GL_CCW;
            GLboolean seamless=glIsEnabled(0x884F),srgb=glIsEnabled(0x8DB9),depth=glIsEnabled(GL_DEPTH_TEST),cull=glIsEnabled(GL_CULL_FACE),write=GL_TRUE;
            GLfloat width=1;
            RenderStateGuard() {
                glGetIntegerv(GL_POLYGON_MODE,mode); glGetIntegerv(GL_DEPTH_FUNC,&depthFunc);
                glGetIntegerv(GL_CULL_FACE_MODE,&cullMode); glGetIntegerv(GL_FRONT_FACE,&frontFace);
                glGetBooleanv(GL_DEPTH_WRITEMASK,&write); glGetFloatv(GL_LINE_WIDTH,&width);
            }
            ~RenderStateGuard() {
                if(seamless)glEnable(0x884F);else glDisable(0x884F);
                if(srgb) glEnable(0x8DB9); else glDisable(0x8DB9);
                glPolygonMode(GL_FRONT_AND_BACK,static_cast<GLenum>(mode[0]));
                if(depth) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
                if(cull) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
                glDepthFunc(depthFunc); glDepthMask(write); glCullFace(cullMode); glFrontFace(frontFace); glLineWidth(width);
            }
        } renderStateGuard;
        const auto& settings=scene_.renderSettings();
        material_.set("lightingModel",static_cast<int>(settings.lightingModel));
        material_.set("exposureEV",settings.lighting().exposureEV);
        material_.set("environmentStrength",settings.lighting().environmentStrength);
        glDisable(0x8DB9 /* FRAMEBUFFER_SRGB: shader encodes the final color */);
        glPolygonMode(GL_FRONT_AND_BACK,GL_FILL);
        glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LESS); glDepthMask(GL_TRUE);
        const auto& cameraPosition=(*scene_.camera()).position;
        shadowMaterial_.set("terrainPomShadows",settings.terrainPomShadows);
        material_.set("terrainPomShadows",settings.terrainPomShadows);
        terrainPomFadeOrigin_=glm::round(cameraPosition*4.f)*.25f;
        for(auto* target:{&material_,&shadowMaterial_}){target->set("terrainPomFadeOrigin",terrainPomFadeOrigin_);target->set("terrainPomFadeRange",glm::vec2(terrainPomFadeStart_,terrainPomFadeEnd_));}
        const auto* source=scene_.light();
        const auto direction=source?-source->direction():glm::vec3{0,1,0};
        const auto radiance=source?source->radiance():glm::vec3{0};
        material_.set("lightDirection",-direction);
        material_.set("lightColor",radiance);
        const auto* shadowCamera=scene_.camera();
        cascades_=directionalCascades(shadowCamera->view(),shadowCamera->projection(float(width)/height),direction,shadowCamera->nearPlane,shadowCamera->farPlane,settings.directionalShadows.distance,4096,settings.directionalShadows.cascaded);
        if(cascadeCount_!=cascades_.count){directionalShadowCache_={};cascadeCount_=cascades_.count;}
        const auto lightSpace=cascades_.matrices[0];
        material_.set("shadowCascadeCount",cascades_.count);material_.set("shadowCascadeSplits",cascades_.splits);material_.set("shadowCascadeBiasScales",cascades_.biasScales);material_.set("shadowCameraView",shadowCamera->view());
        for(int c=0;c<4;++c)material_.set("shadowCascadeMatrices["+std::to_string(c)+"]",cascades_.matrices[c]);
        const DrawStyle cubeStyle{{1,1},0.4f,48.0f};
        instanceBatches_.beginFrame();
        for(const auto& object:scene_.objects())if(object->meshRenderer&&object->meshRenderer->terrainOwner==object->id())
            if(auto* world=scene_.terrainWorldLod(object->id()))world->beginFrame(settings.rayTracing);
        std::vector<const Object*> softObjects;
        for(const auto& object:scene_.objects())if(object->softBody&&object->meshRenderer)softObjects.push_back(object.get());
        if(preview&&preview->softBody&&preview->meshRenderer)softObjects.push_back(preview);
        instanceBatches_.prepareSoftBodies(softObjects);
        std::vector<SoftBody*> importedSoft;for(const auto& object:scene_.objects())if(object->assembly)object->assembly->forEachSoftBody([&](SoftBody& body){importedSoft.push_back(&body);});for(const auto* object:softObjects)if(object->softBody->IsImported())importedSoft.push_back(object->softBody.get());
        SoftBody::SyncBatch(importedSoft);
        material_.set("lightSpaceMatrix",lightSpace);shadowMaterial_.set("lightSpaceMatrix",lightSpace);shadowMaterial_.set("radialShadow",false);
        material_.set("cameraPosition",cameraPosition);
        const auto punctualLights=scenePunctualLights(scene_);setPunctualLights(material_,punctualLights);
        material_.set("hasPunctualShadowMap",false);material_.set("punctualShadowMap",31);material_.set("radialShadow",false);
        lightSpace_=lightSpace;
        terrainCulling_=punctualLights.empty();
        const float rayRadius=std::isfinite(settings.rayParameters.sceneRadius)?std::clamp(settings.rayParameters.sceneRadius,10.f,10000.f):200.f;
        material_.set("raySceneRadius",rayRadius);
        diagnosticMark(RasterDiagnostics::Setup);
        prepareBodyDraws(cubeStyle,preview);
        diagnosticMark(RasterDiagnostics::Prepare);
        directionalPass_=!settings.wireframe;
        if(directionalPass_)prepareReceivers(shadowCamera->view(),shadowCamera->projection(float(width)/height),direction,width,height);
        if(directionalPass_)for(int cascade=0;cascade<cascades_.count;++cascade){
            if(receivers_[cascade].empty())continue;
            lightSpace_=cascades_.matrices[cascade];shadowMaterial_.set("lightSpaceMatrix",lightSpace_);
            auto& cache=directionalShadowCache_[cascade];const int columns=cascades_.count==4?2:1;
            selectCasters(cascade);
            auto [fixed,moving]=shadowStates(preview);
            const bool fixedChanged=!cache.valid||fixed!=cache.fixed;
            const bool hasMoving=!moving.draws.empty();
            // An empty static set needs only the normal depth clear, not a
            // full-resolution copy of an empty cached shadow map.
            const bool redrawStatic=fixed.draws.empty();
            if(hasMoving&&redrawStatic) {
                if(fixedChanged||!cache.valid||moving!=cache.moving||moving.animated||!cache.hadDynamic||cache.staticValid) {
                    ++fogShadowRevision_;auto target=shadow_.bindTile(cascade,columns);drawBodies(glm::mat4(1),"Shadow",cubeStyle,preview);
                }
                cache.staticValid=false;
            } else if(hasMoving) {
                if(!staticShadow_)staticShadow_=std::make_unique<ShadowMap>(8192,4096);
                if(fixedChanged||!cache.staticValid) {
                    auto target=staticShadow_->bindTile(cascade,columns);drawBodies(glm::mat4(1),"Shadow",cubeStyle,preview,ShadowSubset::Static);
                    cache.staticValid=true;
                }
                if(fixedChanged||!cache.valid||moving!=cache.moving||moving.animated||!cache.hadDynamic) {
                    ++fogShadowRevision_;auto target=shadow_.bindTile(cascade,columns);shadow_.copyDepthFrom(*staticShadow_,cascade,columns);
                    drawBodies(glm::mat4(1),"Shadow",cubeStyle,preview,ShadowSubset::Dynamic);
                }
            } else {
                if(fixedChanged||cache.hadDynamic) {++fogShadowRevision_;auto target=shadow_.bindTile(cascade,columns);drawBodies(glm::mat4(1),"Shadow",cubeStyle,preview,ShadowSubset::Static);}
                cache.staticValid=false;
            }
            cache.fixed=std::move(fixed);cache.moving=std::move(moving);cache.hadDynamic=hasMoving;cache.valid=true;
        }
        directionalPass_=false;
        diagnosticMark(RasterDiagnostics::Shadows);
        lightSpace_=lightSpace;shadowMaterial_.set("lightSpaceMatrix",lightSpace);
        const bool probeLodDebug=usesPbr()&&settings.rayTracing&&settings.rayParameters.radianceCascades&&settings.rayParameters.probeLodDebug;
        const auto view=scene_.camera()->view();
        auto antiAliasingSettings=settings.antiAliasing;if(probeLodDebug||settings.wireframe||!settings.depthTest||!settings.depthWrite)antiAliasingSettings.mode=AntiAliasingMode::Off;
        const bool antialiased=antiAliasing_.begin(width,height,antiAliasingSettings,scene_.camera()->projection(float(width)/height),view);
        struct AntiAliasingGuard{AntiAliasingEffect& effect;~AntiAliasingGuard(){effect.cancel();}} antiAliasingGuard{antiAliasing_};
        const auto projection=antiAliasing_.projection();
        const bool hdr=bloom_.begin(width,height,!probeLodDebug&&!settings.wireframe&&((settings.bloom.enabled&&settings.bloom.strength>0)||(settings.lensFlare.enabled&&settings.lensFlare.strength>0)),settings.lensFlare.enabled&&settings.lensFlare.strength>0);
        struct BloomGuard{BloomEffect& effect;~BloomGuard(){effect.cancel();}} bloomGuard{bloom_};
        material_.set("hdrOutput",hdr);
        glViewport(0,0,width,height);
        const auto background=hdr?BloomEffect::inverseDisplay(settings.background):settings.background;
        glClearColor(background.x,background.y,background.z,1);
        glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);bloom_.clearEmission();
        const auto viewProjection=projection*view;
        // Keep the original analytic jelly footprint in ray mode.
        int jellyCount=0;
        localCaustics_.begin();
        if(usesPbr()&&settings.rayTracing)for(const auto& prepared:preparedMainDraws_){
            const auto& d=prepared.draw;
            if(!d.settings->useJelly()||!d.mesh->visible(viewProjection,d.matrix))continue;
            const auto [lo,hi]=d.mesh->selectionBounds(d.matrix);
            auto i="["+std::to_string(jellyCount)+"]";
            material_.set("jellyCenter"+i,(lo+hi)*.5f);
            material_.set("jellyHalf"+i,glm::max((hi-lo)*.5f,glm::vec3(.001f)));
            if(++jellyCount==4)break;
        }
        material_.set("jellyCount",jellyCount);
        if(usesPbr()&&!settings.rayTracing&&direction.y>0){
            for(const auto& prepared:preparedMainDraws_){
                const auto& d=prepared.draw;
                const bool gel=d.settings->useJelly();
                if(!gel&&(!prepared.transparent||!surfaces_.diamondPlanes(d,true,false)))continue;
                if(!d.mesh->visible(viewProjection,d.matrix)&&
                    !LocalCaustics::receiverVisible(viewProjection,d,-direction,gel))continue;
                if(gel)localCaustics_.jelly(d);
                else localCaustics_.diamond(d,-direction);
            }
        }
        material_.clearTexture("diamondTree");
        material_.set("diamondCount",0);
        material_.set("terrainViewProjection",viewProjection);
        auto fogSettings=settings.volumetricFog;fogSettings.enabled=fogSettings.enabled&&!settings.wireframe&&!probeLodDebug;
        const bool fogLocalShadows=fogSettings.enabled&&!punctualLights.empty();
        if(fogLocalShadows)renderPunctualShadows(punctualLights,cubeStyle,preview);
        material_.set("hasPunctualShadowMap",false);
        skybox_.setEnvironment(settings.skyEnvironment);
        environment_.update(skybox_,direction,rayShaderPath_/"Environment"/"EnvironmentFilter.glsl");
        const bool fogReady=fog_.prepare(width,height,projection,view,cameraPosition,direction,radiance,lightSpace,shadow_.textureId(),fogSettings,punctualLights,punctualShadowInfo_,punctualShadowMatrices_,fogLocalShadows?punctualShadows_.textureId():0,&cascades_,fogShadowRevision_,
            fogSettings.enabled?skybox_.texture(direction):0,environment_.revision(),settings.lighting().environmentStrength);
        fog_.bind(material_);
        bloom_.emissionOutput(false);
        if(settings.skybox)skybox_.draw(projection,view,direction,hdr,fogReady,settings.lighting().exposureEV,fog_.depthRange(),fogSettings.heightFalloff,fogSettings.skyInfluence,!fogSettings.referenceFogSampling);
        bloom_.emissionOutput(true);
        if(settings.depthTest) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
        glDepthMask(settings.depthWrite?GL_TRUE:GL_FALSE);
        if(settings.cullBackFaces) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
        glCullFace(GL_BACK); glFrontFace(GL_CCW);
        if(settings.wireframe) {
            GLfloat range[2]={1,1}; glGetFloatv(0x846E /* GL_ALIASED_LINE_WIDTH_RANGE */,range);
            glLineWidth(std::clamp(settings.lineWidth,range[0],range[1]));
            glPolygonMode(GL_FRONT_AND_BACK,GL_LINE);
            terrainDraws_.clear();
            shader_.usePass("Wireframe");
            for(const auto& owned:scene_.objects()) {
                const auto& item=*owned;
                if(!item.meshRenderer)continue;
                DrawCalls::Scope objectScope(DrawCalls::Stage::Scene,"Wireframe",item.name,item.meshRenderer->modelLabel,item.id());
                visitMeshes(item,[&](const Mesh& mesh,const glm::mat4& matrix,const ImportedPart* part){
                    if(!mesh.visible(viewProjection,matrix))return;
                    renderedTriangles_+=std::uint64_t(mesh.indexCount()?mesh.indexCount():mesh.vertexCount())/3;
                    const auto& data=item.meshRenderer->importedModel;
                    const std::string_view name=part&&data&&part->node<data->nodes.size()?std::string_view(data->nodes[part->node].name):std::string_view(item.meshRenderer->modelLabel);
                    SceneMeshDraw draw{&item,&mesh,matrix,&item.meshRenderer->material,item.meshRenderer->color,cubeStyle,name};
                    if(terrainBatches_.accepts(draw)){terrainDraws_.push_back(draw);return;}
                    DrawCalls::Scope meshScope(std::nullopt,{},{},name);graphics_.DrawMesh(mesh,shader_,matrix,viewProjection);
                });
            }
            if(preview&&preview->meshRenderer) {
                DrawCalls::Scope objectScope(DrawCalls::Stage::Scene,"Wireframe",preview->name,preview->meshRenderer->modelLabel,preview->id());
                visitMeshes(*preview,[&](const Mesh& mesh,const glm::mat4& matrix,const ImportedPart*){graphics_.DrawMesh(mesh,shader_,matrix,viewProjection);});
            }
            terrainBatches_.draw(terrainDraws_,material_,viewProjection,"Wireframe",[](const SceneMeshDraw&){});
            drawSelectionOutline(width,height,preview);staticBatches_.endFrame();
            return;
        }
        shadow_.bindTexture(1);
        if(usesPbr())environment_.bind();
        if(!usesPbr()||!settings.rayTracing){rayFailed_=false;if(reflections_){reflections_->resetHistory();reflections_->releaseDenoiseTargets();}}
        diagnosticMark(RasterDiagnostics::Environment);
        bool traced=false;
        if(usesPbr()&&settings.rayTracing&&!rayFailed_&&settings.depthTest&&settings.depthWrite) {
          try {
            if(!reflections_)ensureRayTracing();
            reflections_->setDiagnosticsEnabled(rayDiagnostics_);
            // Vulkan consumes the individual PhysX position buffers. Synchronize
            // them together before building ray entries, preserving CUDA batching.
            if(GpuCompute::supported()||(settings.rayParameters.hardware&&reflections_->hardwareSupported())){
                std::vector<SoftBody*> soft;for(const auto* object:softObjects)soft.push_back(object->softBody.get());SoftBody::SyncBatch(soft);
            }
            std::vector<RayReflections::Entry> entries;
            // Share one adjusted material across the patches of a terrain owner.
            std::map<const MaterialSettings*,MaterialSettings> rayTerrainMaterials;
            const auto collectRay=[&](const Object& object){if(!object.meshRenderer)return;
                // A managed world is submitted once through its live LOD nodes.
                // Raw source tiles are collision/editing inputs, not additional ray surfaces.
                if(object.meshRenderer->terrainOwner&&object.meshRenderer->terrainOwner!=object.id())return;
                visitDrawMeshes(object,[&](const Mesh& mesh,const glm::mat4& matrix,const ImportedPart* part,bool){
                    if(!rayTransformInvertible(matrix))return;
                    const auto [low,high]=mesh.selectionBounds(matrix);
                    const auto separation=cameraPosition-glm::clamp(cameraPosition,low,high);
                    if(glm::dot(separation,separation)>rayRadius*rayRadius)return;
                    const auto& renderer=*object.meshRenderer;const auto index=part?static_cast<std::size_t>(part-renderer.importedModel->parts.data()):0;
                    const auto* slot=part&&index<renderer.materialSlots.size()?&renderer.materialSlots[index]:nullptr;
                    const auto& m=slot?slot->material:part?part->material:renderer.material;
                    
                    const auto color=part?(slot?slot->color:part->color)*renderer.color:renderer.color;
                    // Hybrid jelly is composited once over the ray-lit opaque scene.
                    if(usesPbr()&&m.useJelly())return;
                    const Texture* base=m.images[0]?&materialTextures_.get(m.images[0]):m.texture.empty()?nullptr:&materialTextures_.get(m.texture);
                    const auto* raySettings=&m;
                    if(renderer.terrainEnabled&&m.groundRepeatMeters>0){
                        auto& adjusted=rayTerrainMaterials.try_emplace(&m,m).first->second;
                        adjusted.tiling=m.terrainTiling();
                        raySettings=&adjusted;
                    }
                    entries.push_back({&mesh,matrix,color,m.metallic,m.roughness,raySettings,base,RayReflections::materialMaps(m,materialTextures_),slot?slot->surface:renderer.surface,object.id()});
                },true,false,rayRadius);
            };
            for(const auto& object:scene_.objects())collectRay(*object);if(preview)collectRay(*preview);
            reflections_->setEnvironment(environment_.filtered(),environment_.revision());
            reflections_->setCameraMatrices(view,projection);
            if(reflections_->render(entries,width,height,viewProjection,cameraPosition,direction,radiance,[&]{drawBodies(viewProjection,"RayInputs",cubeStyle,preview);},DrawCalls::Stage::Scene,scenePunctualLights(scene_),settings.lighting().environmentStrength,!usesPbr(),source?source->angularDiameter:0.f,settings.rayParameters,settings.caustics.enabled&&!causticFailed_&&usesPbr()&&caustics_.ready()?std::clamp(settings.caustics.strength,0.f,1.f):0.f,settings.caustics.maxDistance)){traced=true;rayMotion_.commit();reflections_->bind(material_);
                if(settings.caustics.enabled&&!causticFailed_&&usesPbr()&&settings.caustics.strength>0){try{caustics_.prepare(rayShaderPath_,entries,*reflections_,width,height,viewProjection,direction,radiance,settings.caustics);caustics_.bind(material_);}catch(const std::exception& e){causticFailed_=true;material_.set("hasCaustics",false);std::cerr<<"Glass caustics unavailable: "<<e.what()<<char(10);}}
            }
          }catch(const std::exception& e){rayFailed_=true;rayError_=e.what();std::cerr<<"Ray reflections unavailable: "<<e.what()<<char(10);material_.set("hasRayReflections",false);}
        }
        if(!traced&&!punctualLights.empty()){
            if(!fogLocalShadows)renderPunctualShadows(punctualLights,cubeStyle,preview);
            else{punctualShadows_.bindTexture();material_.set("hasPunctualShadowMap",true);}
        }
        if(!traced&&usesPbr()&&settings.screenSpaceGI.enabled&&settings.screenSpaceGI.strength>0&&settings.depthTest&&settings.depthWrite&&!probeLodDebug){
            material_.set("giViewMatrix",view);
            screenSpaceGI_.prepare(width,height,projection,settings.screenSpaceGI,[&]{drawBodies(viewProjection,"GIInputs",cubeStyle,preview);},view);
            screenSpaceGI_.bind(material_,width,height);
        }else screenSpaceGI_.invalidateHistory();
        const bool aoActive=!traced&&settings.ambientOcclusion.enabled&&settings.ambientOcclusion.strength>0&&settings.depthTest&&settings.depthWrite&&!probeLodDebug;
        if(aoActive||!localCaustics_.empty()){
            material_.set("aoViewMatrix",view);
            ambientOcclusion_.prepare(width,height,projection,settings.ambientOcclusion,[&]{drawBodies(viewProjection,"AODepth",cubeStyle,preview);},!aoActive);
            if(aoActive)ambientOcclusion_.bind(material_,width,height);
        }
        if(!traced&&usesPbr()&&settings.screenSpaceReflections.enabled&&settings.screenSpaceReflections.strength>0&&settings.depthTest&&settings.depthWrite&&!probeLodDebug){
            const auto cutoff=std::clamp(settings.screenSpaceReflections.maxRoughness,.1f,.9f);
            const bool visibleReceiver=std::any_of(preparedMainDraws_.begin(),preparedMainDraws_.end(),[&](const PreparedDraw& draw){const auto& m=*draw.draw.settings;return !draw.transparent&&!m.unlit&&(m.roughness<cutoff||m.images[3]||!m.roughnessTexture.empty())&&draw.draw.mesh->visible(viewProjection,draw.draw.matrix);});
            if(visibleReceiver){
                material_.set("reflectionViewMatrix",view);
                screenSpaceReflections_.prepare(width,height,projection,settings.screenSpaceReflections,[&]{drawBodies(viewProjection,"ReflectionInputs",cubeStyle,preview);});
                screenSpaceReflections_.bind(material_,width,height);
            }
        }
        diagnosticMark(RasterDiagnostics::ScreenSpace);
        localCaustics_.bind(material_,rayShaderPath_,width,height,viewProjection,-direction,ambientOcclusion_.receiverDepth());
        drawBodies(viewProjection,"Lit",cubeStyle,preview);
        material_.set("hasLocalDecals",false);
        diagnosticMark(RasterDiagnostics::Opaque);
        if(!probeLodDebug&&!scatterDraws_.empty()&&settings.depthTest&&settings.depthWrite) {
            bloom_.emissionOutput(false);
            subsurface_.apply(width,height,projection,settings.lighting().exposureEV,hdr,[&]{
                for(const auto& draw:scatterDraws_){materialTextures_.apply(material_,*draw.settings,draw.color,true);material_.set("thicknessScale",std::max({glm::length(glm::vec3(draw.matrix[0])),glm::length(glm::vec3(draw.matrix[1])),glm::length(glm::vec3(draw.matrix[2]))}));if(draw.settings->doubleSided)glDisable(GL_CULL_FACE);else if(settings.cullBackFaces)glEnable(GL_CULL_FACE);glFrontFace(glm::determinant(glm::mat3(draw.matrix))<0?GL_CW:GL_CCW);DrawCalls::Scope scope(DrawCalls::Stage::Scene,"Scatter",draw.object->name,draw.meshName,draw.object->id());captureScatterThickness(*draw.mesh,draw.matrix,viewProjection,draw.style);graphics_.DrawMesh(*draw.mesh,material_,draw.matrix,viewProjection,"Scatter",draw.style);}
            });
        }
        bloom_.emissionOutput(true);
        material_.set("hasSceneReflections",false);material_.set("hasSceneGi",false);material_.set("hasSceneAo",false);
        if(!probeLodDebug){
            // The native particle passes write only color 0. Keep blits out of the emission attachment.
            bloom_.emissionOutput(false);
            std::function<void(unsigned)> behind;
            if(!transparentDraws_.empty())behind=[&](unsigned front){
                // AO is disabled for transparent surfaces. Reuse its shader
                // sampler on a spare combined unit so transmission can use 26.
                GLint active=0,previous=0;
                glGetIntegerv(0x84E0,&active);
                gl::ActiveTexture(gl::Texture0+32);
                glGetIntegerv(GL_TEXTURE_BINDING_2D,&previous);
                glBindTexture(GL_TEXTURE_2D,front);
                gl::ActiveTexture(active);
                material_.set("sceneAoImage",32);
                material_.set("behindWater",true);
                material_.set("particleBackground",true);
                const auto restore=[&]{
                    material_.set("behindWater",false);
                    material_.set("particleBackground",false);
                    material_.set("sceneAoImage",26);
                    gl::ActiveTexture(gl::Texture0+32);
                    glBindTexture(GL_TEXTURE_2D,previous);
                    gl::ActiveTexture(active);
                };
                try{drawTransparent(viewProjection,width,height);}
                catch(...){restore();throw;}
                restore();
            };
            const auto drawParticles=[&]{scene_.drawParticles(view,projection,skybox_.texture(direction),width,height,direction,behind);};
            if(hdr&&scene_.hasDrawableParticles())bloom_.drawDisplayParticles(settings.background,drawParticles);
            else drawParticles();
            bloom_.emissionOutput(true);
        }
        const auto populations=scene_.particleStats();
        // GPU particles are rasterized after the ray pass and are absent from its transmission image.
        material_.set("particleBackground",!probeLodDebug&&(populations.water||populations.sand));
        drawTransparent(viewProjection,width,height);
        material_.set("particleBackground",false);
        if(traced&&settings.rayParameters.showProbes)reflections_->drawProbes(viewProjection);
        material_.set("hasRayReflections",false);
        diagnosticMark(RasterDiagnostics::Transparent);
        glm::vec4 flareSun{-10,-10,0,0};
        const auto solarClip=scene_.camera()->projection(float(width)/height)*scene_.camera()->view()*glm::vec4(SkyboxRenderer::panoramaSun(),0);
        if(settings.skybox&&settings.skyEnvironment==SkyEnvironment::Sky&&solarClip.w>0&&glm::any(glm::greaterThan(radiance,glm::vec3(0)))){
            flareSun=glm::vec4(glm::vec2(solarClip)/solarClip.w*.5f+.5f,scene_.camera()->projection(float(width)/height)[1][1]*std::tan(glm::radians(std::max(source?source->angularDiameter*.5f:0.f,.27f)))*.5f,std::clamp(glm::length(radiance),0.f,1.f));
        }
        if(hdr)bloom_.finish(settings.bloom,settings.lensFlare,flareSun,glm::min(radiance*8.f*std::exp2(settings.lighting().exposureEV),glm::vec3(512)));
        material_.set("hdrOutput",false);
        if(antialiased){
            const bool temporal=antiAliasing_.temporal();
            if(temporal){material_.set("aaPreviousViewProjection",antiAliasing_.previousViewProjection());material_.set("aaPreviousView",antiAliasing_.previousView());antiAliasing_.motion([&]{drawBodies(viewProjection,"AAInputs",cubeStyle,preview);});}
            antiAliasing_.finish(antiAliasingSettings);if(temporal)taaMotion_.commit();
        }
        if(scene_.wireframe()) {
            DrawCalls::Scope debugScope(DrawCalls::Stage::Physics,"Collision","World","CollisionLines");physicsDebug_.Draw(physics,viewProjection);
            std::vector<SoftBody*> bodies;for(const auto& object:scene_.objects())object->forEachSoftBody([&](SoftBody& body){bodies.push_back(&body);});
            SoftBody::SyncBatch(bodies);for(auto* body:bodies)physicsDebug_.DrawSoft(body->GetMesh(),viewProjection,body->IsStatic());
        }
        diagnosticMark(RasterDiagnostics::Post);
        drawSelectionOutline(width,height,preview,antialiased&&antiAliasingSettings.mode==AntiAliasingMode::TAA,&cubeStyle);staticBatches_.endFrame();
        diagnosticMark(RasterDiagnostics::Outline);
        const auto diagnosticEnd=SceneInstanceBatches::instanceBatchStats();const auto& terrainStats=terrainBatches_.statistics();
        rasterDiagnostics_.add(RasterDiagnostics::PlanBuilds,diagnosticEnd.planBuilds-diagnosticStart.planBuilds);
        rasterDiagnostics_.add(RasterDiagnostics::PlanReuses,diagnosticEnd.planReuses-diagnosticStart.planReuses);
        rasterDiagnostics_.add(RasterDiagnostics::OrderTests,diagnosticEnd.orderTests-diagnosticStart.orderTests);
        rasterDiagnostics_.add(RasterDiagnostics::InstanceUploads,diagnosticEnd.uploads-diagnosticStart.uploads);
        rasterDiagnostics_.add(RasterDiagnostics::CompatibilityChecks,diagnosticEnd.compatibilityChecks-diagnosticStart.compatibilityChecks);
        rasterDiagnostics_.add(RasterDiagnostics::TerrainPlans,terrainStats.planBuilds);
        rasterDiagnostics_.add(RasterDiagnostics::TerrainParameters,terrainStats.parameterUploads);
        rasterDiagnostics_.add(RasterDiagnostics::TerrainTextureBytes,terrainStats.textureBytes);
    }
private:
    void drawSelectionOutline(int width,int height,const Object* preview,bool stableDepth=false,const DrawStyle* style=nullptr) {
        if(!preview&&scene_.selectedIds().empty())return;
        std::vector<std::pair<const Mesh*,glm::mat4>> meshes;
        for(const auto& owned:scene_.objects()) {
            const auto* object=owned.get();bool selected=preview?object==preview:scene_.isSelected(object->id());
            if(!preview)for(auto* parent=scene_.findObject(object->parentId());!selected&&parent;parent=scene_.findObject(parent->parentId()))selected=scene_.isSelectionItem(parent->id());
            if(!selected||!object->meshRenderer)continue;
            const bool whole=preview||scene_.isSelectionItem(object->id())||!scene_.isSelected(object->id());
            visitMeshes(*object,[&](const Mesh& mesh,const glm::mat4& matrix,const ImportedPart* part){
                bool included=whole;
                if(!included&&part&&object->assembly)for(auto item:scene_.selectionItems())if(item.id==object->id()&&item.node<object->assembly->parts().size()&&object->assembly->parts()[item.node].node==part->node){included=true;break;}
                if(included)meshes.emplace_back(&mesh,matrix);
            },true,object->meshRenderer->terrainOwner!=0);
        }
        if(preview&&preview->meshRenderer)visitMeshes(*preview,[&](const Mesh& mesh,const glm::mat4& matrix,const ImportedPart*){meshes.emplace_back(&mesh,matrix);},true,false);
        if(meshes.empty())return;
        DrawCalls::Scope scope(DrawCalls::Stage::Outline,preview?"Placement":"Selection","Selected objects","",0);
        std::function<void(const glm::mat4&)> depth;
        if(stableDepth&&style)depth=[&](const glm::mat4& vp){
            DrawCalls::Scope scope(DrawCalls::Stage::Outline,"Selection stable depth");
            const auto& settings=scene_.renderSettings();
            if(settings.cullBackFaces)glEnable(GL_CULL_FACE);else glDisable(GL_CULL_FACE);
            material_.set("terrainViewProjection",vp);
            material_.set("aoViewMatrix",scene_.camera()->view());
            drawBodies(vp,"AODepth",*style,preview);
        };
        outline_.DrawGroup(meshes,*scene_.camera(),width,height,&terrainBatches_,depth);
    }
    static std::shared_ptr<Shader> acquireLighting(const std::shared_ptr<SceneRenderResources>& resources,const std::filesystem::path& path) {
        if(resources&&resources->lighting&&resources->lightingPath==path)return resources->lighting;
        auto shader=std::make_shared<Shader>(path,std::initializer_list<std::string>{"Lit","LitBasic","LitBasicPunctual","LitClassic","LitClassicPunctual","Shadow","AODepth","AOOpaque","GIInputs","ReflectionInputs","AAInputs","Wireframe","Scatter","ScatterDepth","RayInputs"});
        if(resources&&!resources->lighting){resources->lightingPath=path;resources->lighting=shader;}
        return shader;
    }
    static std::shared_ptr<EnvironmentLighting> acquireEnvironment(const std::shared_ptr<SceneRenderResources>& resources,const std::filesystem::path& path) {
        const auto root=ShaderAssets::rootFromLighting(path);
        if(resources&&resources->environment&&resources->environmentPath==root)return resources->environment;
        auto environment=std::make_shared<EnvironmentLighting>(root.parent_path()/"Environments"/"kiara_1_dawn.ibl");
        if(resources&&!resources->environment){resources->environmentPath=root;resources->environment=environment;}
        return environment;
    }
    static std::shared_ptr<SkyboxRenderer> acquireSkybox(const std::shared_ptr<SceneRenderResources>& resources,const std::filesystem::path& path) {
        const auto root=ShaderAssets::rootFromLighting(path);
        if(resources&&resources->skybox&&resources->environmentPath==root)return resources->skybox;
        auto skybox=std::make_shared<SkyboxRenderer>(root/"Environment"/"Skybox.glsl");
        if(resources&&!resources->skybox&&resources->environmentPath==root)resources->skybox=skybox;
        return skybox;
    }
    void ensureRayTracing() {
        if(reflections_)return;
        if(resources_&&resources_->rayTracing&&resources_->rayTracingPath==rayShaderPath_)reflections_=resources_->rayTracing;
        else {
            reflections_=std::make_shared<RayReflections>(rayShaderPath_);
            if(resources_&&!resources_->rayTracing){resources_->rayTracingPath=rayShaderPath_;resources_->rayTracing=reflections_;}
        }
    }
    Scene& scene_;
    std::shared_ptr<SceneRenderResources> resources_;
    std::shared_ptr<Shader> shaderOwner_;
    Shader& shader_;
    Mesh cube_,plane_;
    std::shared_ptr<EnvironmentLighting> environmentOwner_;
    EnvironmentLighting& environment_;
    std::shared_ptr<SkyboxRenderer> skyboxOwner_;
    SkyboxRenderer& skybox_;
    bool usesPbr()const{return scene_.renderSettings().lightingModel==LightingModel::CookTorranceGGX;}
    bool causticFailed_=false;bool rayFailed_=false;std::string rayError_;std::filesystem::path rayShaderPath_;bool rayDiagnostics_=false;bool rayCapabilityChecked_=false;std::shared_ptr<RayReflections> reflections_;
    MaterialTextures materialTextures_;
    LocalCaustics localCaustics_;

    SpecialSurfaceRenderer surfaces_;
    struct TransparentDraw {const Object* object;const Mesh* mesh;glm::mat4 matrix;const MaterialSettings* settings;glm::vec3 color;DrawStyle style;std::string_view meshName;float depth;
        bool rigid=false;
        SceneMeshDraw surface(InstanceLayout layout=InstanceLayout::Uniform)const{
            SceneMeshDraw result{object,mesh,matrix,settings,color,style,meshName};
            result.layout=layout;return result;
        }
    };
    enum class TransparentKind { Single, Alpha, Gem };
    static InstanceLayout transparentLayout(TransparentKind kind){
        if(kind==TransparentKind::Gem)return InstanceLayout::Diamond;
        if(kind==TransparentKind::Alpha)return InstanceLayout::Surface;
        return InstanceLayout::Uniform;
    }
    struct TransparentGroup {size_t first,last,count;TransparentKind kind;};
    struct TransparentNode {
        size_t next=0;
        std::optional<glm::vec4> rect;
        float thicknessScale=0;
    };
    std::vector<TransparentGroup> transparentGroups_;
    std::vector<TransparentNode> transparentNodes_;
    std::vector<glm::mat4> transparentMatrices_;
    std::vector<InstanceMaterialData> transparentParams_;
    struct TransparentBuffer {
        GpuDrawBatch gpu;
        std::vector<glm::mat4> models;
        InstanceMaterialBuffer parameters;
    };
    std::vector<TransparentBuffer> transparentBuffers_;

    TransparentKind transparentKind(const TransparentDraw& d) {
        const auto& m=*d.settings;
        if(scene_.renderSettings().rayTracing||!d.rigid||m.useJelly())return TransparentKind::Single;
        if(m.transmission<=0&&m.alphaMode==2)return TransparentKind::Alpha;
        // Per-object framebuffer or thickness captures are ordering barriers.
        if(m.volumeScatter<=0&&surfaces_.diamondPlanes(d.surface(),usesPbr(),false))return TransparentKind::Gem;
        return TransparentKind::Single;
    }
    void planTransparent(const glm::mat4& vp,int width,int height) {
        transparentGroups_.clear();
        transparentNodes_.assign(transparentDraws_.size(),{});
        auto rect=[&](size_t i)->glm::vec4 {
            auto& cached=transparentNodes_[i].rect;
            if(cached)return *cached;
            const auto& d=transparentDraws_[i];
            const auto [lo,hi]=d.mesh->worldBounds(d.matrix);
            glm::vec2 low(1),high(-1);
            for(int k=0;k<8;++k){
                const auto p=vp*glm::vec4(k&1?hi.x:lo.x,k&2?hi.y:lo.y,k&4?hi.z:lo.z,1);
                if(!(p.w>0.00001f)){low=glm::vec2(-1);high=glm::vec2(1);break;}
                auto xy=glm::clamp(glm::vec2(p)/p.w,glm::vec2(-1),glm::vec2(1));
                low=glm::min(low,xy);high=glm::max(high,xy);
            }
            const glm::vec2 pad(2.f/width,2.f/height);
            cached=glm::vec4(low-pad,high+pad);
            return *cached;
        };
        size_t begin=0;
        auto previous=TransparentKind::Single;
        for(size_t i=0;i<transparentDraws_.size();++i){
            const auto& d=transparentDraws_[i];
            const auto kind=transparentKind(d);
            if(kind!=previous||kind==TransparentKind::Single)begin=transparentGroups_.size();
            previous=kind;
            if(kind==TransparentKind::Gem)
                for(int k=0;k<3;++k)transparentNodes_[i].thicknessScale=std::max(
                    transparentNodes_[i].thicknessScale,glm::length(glm::vec3(d.matrix[k])));
            // Preserve sorted instance order. Cross a group only if every intervening
            // footprint is disjoint. Bound CPU work and fall back to a new draw.
            int budget=128;
            bool joined=false;
            for(size_t j=transparentGroups_.size();j>begin&&budget>0;--j){
                auto& g=transparentGroups_[j-1];
                const auto layout=transparentLayout(kind);
                if(SceneInstanceBatches::sameInstanceState(transparentDraws_[g.first].surface(layout),d.surface(layout))){
                    transparentNodes_[g.last].next=i;
                    g.last=i;++g.count;joined=true;break;
                }
                if(j==begin+1)break;
                const auto a=rect(i);
                for(size_t n=g.first;;n=transparentNodes_[n].next){
                    const auto b=rect(n);
                    if(!(a.z<b.x||b.z<a.x||a.w<b.y||b.w<a.y)){budget=0;break;}
                    if(--budget<=0||n==g.last)break;
                }
            }
            if(!joined)transparentGroups_.push_back({i,i,1,kind});
        }
    }
    std::vector<TransparentDraw> transparentDraws_,scatterDraws_;
    bool glassBox(const TransparentDraw& draw)const {
        const auto& m=*draw.settings;
        return draw.mesh==&cube_&&draw.rigid&&m.transmission>0&&!m.useJelly()&&!m.diamond&&
               !m.unlit&&rayTransformInvertible(draw.matrix);
    }
    // A long pane can be nearer than another pane even when its centre is farther.
    // Order small contiguous glass assemblies using separating faces. Unrelated draws
    // keep their stable depth order. Intersecting/cyclic groups use the original order.
    void orderGlassPanes(){
        const auto eye=glm::vec4(scene_.camera()->position,1);
        for(size_t first=0;first<transparentDraws_.size();){
            if(!glassBox(transparentDraws_[first])){++first;continue;}
            auto end=first+1;
            while(end<transparentDraws_.size()&&glassBox(transparentDraws_[end]))++end;
            const auto n=end-first;
            if(n>=2&&n<=32){
                std::array<glm::mat4,32> inv;
                for(size_t k=0;k<n;k++)inv[k]=glm::inverse(transparentDraws_[first+k].matrix);
                auto behind=[&](size_t a,size_t b){
                    const auto relative=inv[b]*transparentDraws_[first+a].matrix;
                    const auto half=.5f*(glm::abs(relative[0])+glm::abs(relative[1])+glm::abs(relative[2]));
                    const auto camera=inv[b]*eye;
                    for(int axis=0;axis<3;++axis){
                        const float side=relative[3][axis]<0?-1.f:1.f;
                        if(side*relative[3][axis]-half[axis]>=.4999f&&side*camera[axis]<-.5f)return true;
                    }
                    return false;
                };
                std::array<unsigned,32> prior{},order{};
                for(size_t a=0;a<n;a++)for(size_t b=0;b<a;b++){
                    bool ab=behind(a,b),ba=behind(b,a);
                    if(ab!=ba)prior[ab?b:a]|=1u<<(ab?a:b);
                }
                unsigned done=0;
                for(size_t k=0;k<n;k++){
                    unsigned j=0;
                    while(j<n&&((done&(1u<<j))||(prior[j]&~done)))++j;
                    if(j==n)break;
                    order[k]=j;done|=1u<<j;
                    if(k+1==n){
                        auto begin=transparentDraws_.begin()+first;
                        std::vector<TransparentDraw> sorted;sorted.reserve(n);
                        for(size_t t=0;t<n;t++)sorted.push_back(begin[order[t]]);
                        std::copy(sorted.begin(),sorted.end(),begin);
                    }
                }
            }
            first=end;
        }
    }
    // A finite, textured plane is an exact off-screen intersection for a
    // flat Ground. Share the SSR sampler only after opaque SSR has finished.
    void bindGlassReceiver(){
        material_.set("glassGroundFromWorld",glm::mat4(0));
        if(!usesPbr()||scene_.renderSettings().rayTracing||
           std::none_of(transparentDraws_.begin(),transparentDraws_.end(),[this](const auto& d){return glassBox(d);}))return;
        const SceneMeshDraw* best=nullptr;
        float bestArea=0;
        for(const auto& entry:preparedMainDraws_){
            const auto& d=entry.draw;
            const auto& r=*d.object->meshRenderer;
            const auto& m=*d.settings;
            if(!r.groundSlab||r.terrainEnabled||entry.transparent||m.alphaMode!=0||
               (!m.images[0]&&m.texture.empty())||!rayTransformInvertible(d.matrix))continue;
            const float area=glm::length(glm::cross(glm::vec3(d.matrix[0]),glm::vec3(d.matrix[2])));
            if(area>bestArea){bestArea=area;best=&d;}
        }
        if(!best)return;
        const auto& d=*best;
        const auto& m=*d.settings;
        const auto& mapping=m.mappings[0];
        const auto uv=[&](glm::vec3 p){
            const auto scaled=glm::vec3(terrainTextureScale(d.matrix)*glm::vec4(p,1));
            const auto q=groundTextureCoordinate(scaled,m.groundRepeatMeters)*d.style.textureTiling*mapping.scale;
            const float c=std::cos(mapping.rotation),s=std::sin(mapping.rotation);
            return glm::vec2(c*q.x-s*q.y,s*q.x+c*q.y)+mapping.offset;
        };
        const auto offset=uv({0,0,0});
        const auto x=(uv({100,0,0})-offset)*.01f,z=(uv({0,0,100})-offset)*.01f;
        material_.set("glassGroundUv",glm::vec4(x,z));
        material_.set("glassGroundOffset",offset);
        material_.set("glassGroundTint",glm::vec4(d.color,m.unlit?-1.f:m.ambient));
        material_.set("glassGroundFromWorld",glm::inverse(d.matrix));
        material_.setTexture("sceneReflectionImage",m.images[0]?materialTextures_.get(m.images[0]):materialTextures_.get(m.texture),28);
    }
    void drawTransparent(const glm::mat4& viewProjection,int width,int height) {
        if(transparentDraws_.empty()){transparentBuffers_.clear();return;}
        std::stable_sort(transparentDraws_.begin(),transparentDraws_.end(),[](const auto& a,const auto& b){return a.depth>b.depth;});
        orderGlassPanes();
        bindGlassReceiver();
        TransparentState restore;
        std::vector<SoftBody*> soft;for(const auto& draw:transparentDraws_)if(draw.object->softBody)soft.push_back(draw.object->softBody.get());
        std::sort(soft.begin(),soft.end());soft.erase(std::unique(soft.begin(),soft.end()),soft.end());SoftBody::SyncBatch(soft);
        surfaces_.beginTransparent();
        planTransparent(viewProjection,width,height);
        transparentBuffers_.resize(std::count_if(transparentGroups_.begin(),transparentGroups_.end(),
            [](const auto& group){return group.count>1;}));
        size_t slot=0;
        for(const auto& group:transparentGroups_){
            const auto& draw=transparentDraws_[group.first];
            const auto& settings=*draw.settings;
            const SceneMeshDraw surface{draw.object,draw.mesh,draw.matrix,draw.settings,draw.color,draw.style,draw.meshName};
            const bool box=glassBox(draw);
            surfaces_.prepare(surface,material_,materialTextures_,restore,viewProjection,width,height,
                              usesPbr(),scene_.renderSettings().rayTracing,[&]{
                captureScatterThickness(*draw.mesh,draw.matrix,viewProjection,draw.style);
            },box);
            DrawCalls::Scope scope(DrawCalls::Stage::Scene,settings.alphaMode==2?"Transparent":"Transmission",draw.object->name,
                group.count>1?"TransparentBatch":draw.meshName,draw.object->id());
            material_.set("glassFromWorld",box?glm::inverse(draw.matrix):glm::mat4(0));
            const auto cull=glIsEnabled(GL_CULL_FACE);
            if(settings.doubleSided)glDisable(GL_CULL_FACE);
            glFrontFace(glm::determinant(glm::mat3(draw.matrix))<0?GL_CW:GL_CCW);
            if(group.count>1){
                transparentMatrices_.clear();
                transparentParams_.clear();
                for(size_t i=group.first;;i=transparentNodes_[i].next){
                    const auto& item=transparentDraws_[i];
                    transparentMatrices_.push_back(item.matrix);
                    transparentParams_.push_back(packInstanceMaterial(transparentLayout(group.kind),
                        *item.settings,item.color,item.style,transparentNodes_[i].thicknessScale));
                    if(i==group.last)break;
                }
                auto& buffer=transparentBuffers_[slot++];
                if(buffer.models!=transparentMatrices_){
                    graphics_.UploadInstances(buffer.gpu,transparentMatrices_);
                    buffer.models=transparentMatrices_;
                }
                auto style=draw.style;
                style.instanceMaterialBuffer=buffer.parameters.update(transparentParams_);
                graphics_.DrawMeshInstanced(*draw.mesh,material_,buffer.gpu,viewProjection,"Lit",style);
            }else graphics_.DrawMesh(*draw.mesh,material_,draw.matrix,viewProjection,"Lit",draw.style);
            if(cull)glEnable(GL_CULL_FACE);
        }glFrontFace(GL_CCW);
        material_.clearTexture("sceneReflectionImage");
        material_.set("glassGroundFromWorld",glm::mat4(0));
        material_.set("glassFromWorld",glm::mat4(0));
        material_.set("diamondCount",0);
    }
    ShadowMap shadow_{8192,4096};PunctualShadowMap punctualShadows_;
    Material material_,shadowMaterial_;
    Graphics graphics_;
    OutlineEffect outline_;
    ModelLibrary models_;
    SubsurfaceEffect subsurface_;
    ScreenSpaceReflections screenSpaceReflections_;
    ScreenSpaceGI screenSpaceGI_;
    AntiAliasingEffect antiAliasing_;
    AmbientOcclusion ambientOcclusion_;
    std::uint64_t renderedTriangles_=0,shadowTriangles_=0;bool terrainCulling_=true;
    VolumetricFog fog_;std::uint64_t fogShadowRevision_=0;
    BloomEffect bloom_;
    CausticEffect caustics_;
    ScatterThickness scatterThickness_;
    int renderWidth_=0,renderHeight_=0;
    PhysicsDebugRenderer physicsDebug_;
    enum class ShadowSubset {All,Static,Dynamic};
    bool dynamicShadow(const Object& object,const Mesh& mesh,const ImportedPart* part)const {
        if(object.surfaceBody||object.softBody||(object.assembly&&object.assembly->hasSoft())||mesh.skinned())return true;
        if(part&&object.meshRenderer->importedModel->animation) {
            const auto i=static_cast<std::size_t>(part-object.meshRenderer->importedModel->parts.data());
            if(object.meshRenderer->pose()->animatedParts[i])return true;
        }
        if(object.body&&object.body->GetActor()->is<physx::PxRigidDynamic>())return true;
        if(part&&object.assembly)for(const auto& item:object.assembly->parts())if(item.node==part->node&&item.body->GetActor()->is<physx::PxRigidDynamic>())return true;
        return false;
    }
    void drawBodies(const glm::mat4& viewProjection,const std::string& pass,const DrawStyle& style,const Object* preview,ShadowSubset subset=ShadowSubset::All) {
        DrawCalls::Scope passScope(DrawCalls::Stage::Scene,pass);
        bodyDraws_.clear();terrainDraws_.clear();
        const bool shadow=pass=="Shadow",aaInputs=pass=="AAInputs",rayInputs=pass=="RayInputs"||aaInputs,aoDepth=pass=="AODepth",giInputs=pass=="GIInputs",reflectionInputs=pass=="ReflectionInputs";
        const bool depthOnly=shadow||aoDepth;
        const auto eye=scene_.camera()->position;
        const auto configuredRadius=scene_.renderSettings().rayParameters.sceneRadius;
        const float rayRadius=std::isfinite(configuredRadius)?std::clamp(configuredRadius,10.f,10000.f):200.f;
        const bool canReorder=shadow||(scene_.renderSettings().depthTest&&scene_.renderSettings().depthWrite);
        {RasterDiagnostics::Scope diagnosticCull(RasterDiagnostics::Cull);
        for(const auto& prepared:shadow?preparedShadowDraws_:preparedMainDraws_){
            auto draw=prepared.draw;const auto& item=*draw.object;const auto& mesh=*draw.mesh;const auto& settings=*draw.settings;
            if(shadow&&directionalPass_?!prepared.selected:!mesh.visible(shadow?lightSpace_:viewProjection,draw.matrix))continue;
            if(rayInputs&&!aaInputs&&usesPbr()&&settings.useJelly())continue;
            if(rayInputs&&!aaInputs){const auto [low,high]=mesh.selectionBounds(draw.matrix);const auto delta=eye-glm::clamp(eye,low,high);if(glm::dot(delta,delta)>rayRadius*rayRadius)continue;}
            if((depthOnly||giInputs||reflectionInputs)&&prepared.transparent)continue;
            if(shadow&&subset!=ShadowSubset::All&&(prepared.live!=(subset==ShadowSubset::Dynamic)))continue;
            if(shadow)shadowTriangles_+=std::uint64_t(mesh.indexCount()?mesh.indexCount():mesh.vertexCount())/3;
            if(pass=="Lit"&& &item!=preview)renderedTriangles_+=std::uint64_t(mesh.indexCount()?mesh.indexCount():mesh.vertexCount())/3;
            if(!depthOnly&&!rayInputs&&!giInputs&&!reflectionInputs&&prepared.transparent){
                const auto center=draw.matrix*glm::vec4(mesh.center(),1);const auto camera=scene_.camera()->view()*center;
                transparentDraws_.push_back({&item,&mesh,draw.matrix,&settings,draw.color,draw.style,draw.meshName,-camera.z,
                    !item.surfaceBody&&!item.softBody&&!(item.assembly&&item.assembly->hasSoft())&&!prepared.animated&&!mesh.skinned()&&!mesh.procedural()});continue;
            }
            draw.canInstance=!item.surfaceBody&&!(item.assembly&&item.assembly->hasSoft())&&!(item.softBody&&item.softBody->IsImported())&&canReorder&&!prepared.animated&&!mesh.skinned()&&!mesh.procedural()&&!(!shadow&&!rayInputs&&prepared.scatter);
            if(canReorder&&(depthOnly||pass=="Lit"||giInputs||reflectionInputs)&&!prepared.scatter&&terrainBatches_.accepts(draw)){terrainDraws_.push_back(draw);continue;}
            // All rigid standard surface variants (including future layers) share
            // the same vertex contract. Skinning and soft geometry own their attributes.
            if(draw.canInstance&&!item.softBody&&!mesh.gpuDeformed()&&
               draw.style.specularStrength&&draw.style.shininess)
                draw.layout=InstanceLayout::Surface;
            bodyDraws_.push_back(draw);
        }
        }
        if(rayInputs){auto& motion=aaInputs?taaMotion_:rayMotion_;motion.prepare(bodyDraws_);if(!aaInputs)reflections_->setMotionTransforms(motion.texture(),motion.count(),motion.records());material_.set("rayMotionLookup",9);gl::ActiveTexture(gl::Texture0+9);glBindTexture(0x8C2A,motion.texture());gl::BindSampler(9,0);}
        const MaterialSettings* lastLit=nullptr;
        glm::vec3 lastColor{0};
        Material::BindingCache bindings;
        bool fastDepthBound=false;
        const MaterialSettings* terrainMaterial=nullptr;glm::vec3 terrainColor{0};
        instanceBatches_.draw(graphics_,bodyDraws_,shadow,[&](const SceneMeshDraw& draw,GpuDrawBatch* batch,std::string_view sources) {
            const auto& settings=*draw.settings;
            const bool terrain=(pass=="Lit"||rayInputs||aoDepth||giInputs||reflectionInputs)&&!batch&&draw.mesh->procedural()&&draw.object->meshRenderer->groundSlab&&draw.object->meshRenderer->terrainEnabled&&settings.volumeScatter<=0;
            // Skinning, terrain, soft meshes, instancing and alpha tests need the full path.
            const bool ordinary=(aoDepth||pass=="Lit")&&!batch&&!draw.mesh->procedural()&&
                !draw.mesh->skinned()&&!draw.mesh->gpuDeformed()&&settings.alphaMode==0&&
                settings.volumeScatter<=0&&settings.transmission<=0&&draw.object->meshRenderer->importedModel;
            const bool fastDepth=aoDepth&&ordinary;
            const bool cacheLit=!aoDepth&&ordinary;
            const bool reuseLit=cacheLit&&lastLit&&lastColor==draw.color&&
                (lastLit==&settings||lastLit->renderEquivalent(settings));
            if(!cacheLit&&lastLit)bindings={};
            lastLit=cacheLit?&settings:nullptr;lastColor=draw.color;
            const bool reuse=reuseLit||(terrain&&terrainMaterial==draw.settings&&terrainColor==draw.color);
            terrainMaterial=terrain?draw.settings:nullptr;terrainColor=draw.color;
            if(aaInputs)material_.set("aaReactive",bool(draw.object->softBody)||(draw.object->assembly&&draw.object->assembly->hasSoft()));
            if(rayInputs){material_.set("raySurfaceId",float(draw.raySurfaceId));
                if(reuse)material_.shader().setFloat("raySurfaceId",float(draw.raySurfaceId));}
            DrawCalls::Scope scope(std::nullopt,{},batch?sources:std::string_view(draw.object->name),draw.meshName,draw.object->id());
            // Shadows need coverage and transforms, not the full lighting material.
            auto& drawMaterial=shadow?shadowMaterial_:material_;
            if(shadow)materialTextures_.applyShadow(drawMaterial,settings);
            else if(fastDepth){
                if(!fastDepthBound){
                    shader_.usePass("AOOpaque");
                    shader_.setMatrix4("aoViewMatrix",scene_.camera()->view());
                }
            }else if(!reuse)materialTextures_.apply(drawMaterial,settings,draw.color,usesPbr());
            fastDepthBound=fastDepth;
            if(pass=="Lit"&&usesPbr()&&settings.volumeScatter>0&&settings.thickness>0&&!settings.unlit&&settings.metallic<1) {
                material_.set("thicknessScale",std::max({glm::length(glm::vec3(draw.matrix[0])),glm::length(glm::vec3(draw.matrix[1])),glm::length(glm::vec3(draw.matrix[2]))}));
                captureScatterThickness(*draw.mesh,draw.matrix,viewProjection,draw.style);
                scatterDraws_.push_back({draw.object,draw.mesh,draw.matrix,draw.settings,draw.color,draw.style,draw.meshName,0});
            }
            const auto cull=glIsEnabled(GL_CULL_FACE);if(settings.doubleSided)glDisable(GL_CULL_FACE);
            glFrontFace(glm::determinant(glm::mat3(draw.matrix))<0?GL_CW:GL_CCW);
            if(batch)graphics_.DrawMeshInstanced(*draw.mesh,drawMaterial,*batch,viewProjection,pass,draw.style);
            else if(fastDepth||reuse||cacheLit){
                if(cacheLit&&!reuseLit)drawMaterial.use(pass,&bindings);
                graphics_.DrawMesh(*draw.mesh,drawMaterial.shader(),draw.matrix,viewProjection,draw.style);
            }
            else graphics_.DrawMesh(*draw.mesh,drawMaterial,draw.matrix,viewProjection,pass,draw.style);
            glFrontFace(GL_CCW);if(cull)glEnable(GL_CULL_FACE);
        },rayInputs,depthOnly);
        terrainBatches_.draw(terrainDraws_,shadow?shadowMaterial_:material_,viewProjection,pass,[&](const SceneMeshDraw& draw){
            if(shadow)materialTextures_.applyShadow(shadowMaterial_,*draw.settings);
            else materialTextures_.apply(material_,*draw.settings,draw.color,usesPbr());
        });
    }
    struct PreparedDraw {SceneMeshDraw draw;bool moving=false,transparent=false,scatter=false,animated=false,live=false,selected=false;};
    std::vector<PreparedDraw> preparedMainDraws_,preparedShadowDraws_;
    // Resolve scene/part transforms and material slots once per frame. Imported
    // models retain their distinct shadow geometry; primitives share one record.
    void prepareBodyDraws(const DrawStyle& style,const Object* preview){
        terrainBatches_.beginFrame();
        preparedMainDraws_.clear();preparedShadowDraws_.clear();
        const auto collect=[&](const Object& item){
            if(!item.meshRenderer)return;
            const auto& renderer=*item.meshRenderer;const auto& data=renderer.importedModel;
            const auto append=[&](auto& target,const Mesh& mesh,const glm::mat4& matrix,const ImportedPart* part,bool batched){
                const auto index=part?static_cast<std::size_t>(part-data->parts.data()):0;
                const auto* slot=part&&index<renderer.materialSlots.size()?&renderer.materialSlots[index]:nullptr;
                const auto& settings=slot?slot->material:part?part->material:renderer.material;
                const auto color=part?(slot?slot->color:part->color)*renderer.color:renderer.color;
                auto drawStyle=style;drawStyle.textureTiling=renderer.terrainEnabled?settings.terrainTiling():settings.tiling;
                drawStyle.specularStrength=slot?slot->surface.x:renderer.surface.x;drawStyle.shininess=slot?slot->surface.y:renderer.surface.y;
                const std::string_view name=batched?std::string_view("StaticBatch"):part&&data&&part->node<data->nodes.size()?std::string_view(data->nodes[part->node].name):std::string_view(renderer.modelLabel);
                const bool moving=dynamicShadow(item,mesh,part)||&item==preview||(settings.alphaMode==1&&settings.mappings[0].animation);
                const bool scatter=usesPbr()&&settings.volumeScatter>0&&settings.thickness>0&&!settings.unlit&&settings.metallic<1;
                const bool animated=part&&data&&data->animation&&renderer.pose()->animatedParts[index];
                target.push_back({{&item,&mesh,matrix,&settings,color,drawStyle,name,false,0,index},moving,settings.transparent(usesPbr()),scatter,animated});
            };
            const auto firstDraw=preparedMainDraws_.size();
            visitDrawMeshes(item,[&](const Mesh& mesh,const glm::mat4& matrix,const ImportedPart* part,bool batched){append(preparedMainDraws_,mesh,matrix,part,batched);});
            if(!data)preparedShadowDraws_.insert(preparedShadowDraws_.end(),preparedMainDraws_.begin()+firstDraw,preparedMainDraws_.end());
            else visitDrawMeshes(item,[&](const Mesh& mesh,const glm::mat4& matrix,const ImportedPart* part,bool batched){append(preparedShadowDraws_,mesh,matrix,part,batched);},true);
        };
        for(const auto& item:scene_.objects())collect(*item);if(preview)collect(*preview);
    }
    RayMotionHistory rayMotion_,taaMotion_;
    std::vector<SceneMeshDraw> bodyDraws_;
    std::vector<SceneMeshDraw> terrainDraws_;
    TerrainBatchRenderer terrainBatches_;
    RasterDiagnostics rasterDiagnostics_;glm::mat4 diagnosticView_{0};
    SceneInstanceBatches instanceBatches_;
    template<class Visitor> void visitDrawMeshes(const Object& object,Visitor&& visitor,bool geometryOnly=false,bool preserveCull=true,float rayRadius=0) {
        if(const auto* groups=staticBatches_.get(object)) {
            const auto& source=*object.meshRenderer->importedModel;
            auto* pose=source.animation?object.meshRenderer->pose():nullptr;
            for(const auto& group:*groups){const auto& part=source.parts[group.first];
                const bool animated=pose&&pose->animatedParts[group.first];
                const auto matrix=object.matrix()*(animated?pose->transforms[group.first]:group.count>1?glm::mat4(1):part.transform);
                DrawCalls::Scope groupScope(std::nullopt,{}, {},group.count>1?"StaticBatch":"");
                visitor(models_.Get(animated?pose->meshes[group.first]:group.mesh),matrix,&part,group.count>1);
            }
        } else visitMeshes(object,[&](const Mesh& mesh,const glm::mat4& matrix,const ImportedPart* part){visitor(mesh,matrix,part,false);},geometryOnly,preserveCull,rayRadius);
    }
    // The near tile is sampled by footprint at ANY depth. Tiles 1..3
    // follow DirectionalShadowAt and visibility, including the blend band.
    struct ReceiverBounds {
        glm::vec3 lo{1e30f},hi{-1e30f};
        void add(glm::vec3 p){lo=glm::min(lo,p);hi=glm::max(hi,p);}
        bool empty()const{return lo.x>hi.x||lo.y>hi.y||lo.z>hi.z;}
    };
    struct CasterHistory {
        const Mesh* mesh=nullptr;
        glm::mat4 matrix{1};
        std::uint64_t geometry=0,pose=0;
        unsigned unchanged=0;
    };
    std::vector<CasterHistory> casterHistory_;
    std::array<ReceiverBounds,4> receivers_;
    bool directionalPass_=false;
    void prepareReceivers(const glm::mat4& view,const glm::mat4& projection,glm::vec3 sun,int width,int height){
        const auto& opts=scene_.renderSettings();
        const auto inverseView=glm::inverse(view),inverseProjection=glm::inverse(projection);
        const auto eye=glm::vec3(inverseView[3]);
        const auto forward=-glm::vec3(inverseView[2]);
        const auto guard=glm::vec2(1)+glm::vec2(4.f)/glm::vec2(width,height);
        auto padded=projection;padded[0][0]/=guard.x;padded[1][1]/=guard.y;
        const auto vp=padded*view;
        const auto splits=cascades_.splits;
        float last=opts.volumetricFog.enabled?std::clamp(opts.volumetricFog.distance,1.f,100.f):0.f;
        for(const auto& p:preparedMainDraws_){
            const auto& d=p.draw;
            if(!d.mesh->visible(vp,d.matrix))continue;
            if(!d.mesh->hasShadowBounds()||opts.terrainPomShadows||d.mesh->procedural()){last=splits.w;break;}
            auto [a,b]=d.mesh->selectionBounds(d.matrix);
            last=std::max(last,glm::dot(forward,(a+b)*.5f-eye)+glm::dot(glm::abs(forward),(b-a)*.5f)+1.f);
        }
        for(int c=0;c<cascades_.count;++c){
            auto& box=receivers_[c];box={};
            const float start=c<2?0.f:splits[c-1]-.12f*(splits[c-1]-(c==2?0.f:splits[c-2]));
            const float end=std::min(last,c==0?splits.w:splits[c]);
            if(end<=0||end<start)continue;
            for(float x:{-guard.x,guard.x})for(float y:{-guard.y,guard.y}){
                const auto v=inverseProjection*glm::vec4(x,y,0,1);
                for(float z:{start,end})box.add(eye+glm::vec3(inverseView*glm::vec4(glm::vec3(v)*(-z/v.z),0)));
            }
            // Extrude towards the sun so offscreen occluders are retained.
            const auto inv=glm::inverse(cascades_.matrices[c]);
            const float margin=.1f+16.f*std::max(glm::length(glm::vec3(inv[0])),glm::length(glm::vec3(inv[1])))/(c?2048.f:4096.f);
            box.lo-=glm::vec3(margin);box.hi+=glm::vec3(margin);
            for(int axis=0;axis<3;++axis){
                if(sun[axis]>=0)box.hi[axis]=1e30f;
                if(sun[axis]<=0)box.lo[axis]=-1e30f;
            }
        }
        casterHistory_.resize(preparedShadowDraws_.size());
        for(size_t i=0;i<preparedShadowDraws_.size();++i){
            auto& p=preparedShadowDraws_[i];const auto& d=p.draw;
            auto& h=casterHistory_[i];
            const auto geom=d.mesh->geometryRevision(),pose=d.mesh->poseRevision();
            if(h.mesh==d.mesh&&h.matrix==d.matrix&&h.geometry==geom&&h.pose==pose)
                h.unchanged=std::min(12u,h.unchanged+1);
            else h={d.mesh,d.matrix,geom,pose,0};
            // Any change immediately removes a settled caster from the static tile.
            p.live=p.moving&&(h.unchanged<12||p.animated||d.mesh->skinned()||d.mesh->procedural()||
                d.object->surfaceBody||d.object->softBody||(d.settings->alphaMode==1&&d.settings->mappings[0].animation));
        }
    }
    void selectCasters(int c){
        const auto& r=receivers_[c];
        for(auto& p:preparedShadowDraws_){
            const auto& d=p.draw;
            p.selected=!p.transparent&&d.mesh->visible(lightSpace_,d.matrix);
            if(!p.selected||!d.mesh->hasShadowBounds()||d.mesh->procedural()||scene_.renderSettings().terrainPomShadows)continue;
            const auto [a,b]=d.mesh->selectionBounds(d.matrix);
            p.selected=!glm::any(glm::lessThan(b,r.lo))&&!glm::any(glm::greaterThan(a,r.hi));
        }
    }
    struct ShadowItem {
        const Mesh* mesh=nullptr;std::uint64_t geometry=0,pose=0,terrainWeights=0,terrainPomRevision=0;const TerrainPomField* terrainPomField=nullptr;glm::mat4 matrix{1};bool doubleSided=false;int alpha=0,terrainFadeMode=-1;
        float opacity=1,cutoff=.5f;glm::vec2 tiling{1};MaterialMapping mapping;
        std::filesystem::path texture;const void* image=nullptr;
        bool operator==(const ShadowItem&)const=default;
    };
    struct ShadowState {
        glm::mat4 lightSpace{1};GLuint program=0;bool cull=false,animated=false,terrainPomShadows=false;std::vector<ShadowItem> draws;std::vector<glm::vec4> terrainParameters;std::uint64_t terrainUploads=0;glm::vec3 terrainFadeOrigin{0};
        bool operator==(const ShadowState&)const=default;
    };
    std::pair<ShadowState,ShadowState> shadowStates(const Object* preview,bool allCasters=false) {
        ShadowState fixed;fixed.lightSpace=lightSpace_;fixed.program=shader_.passes().at("PASS_SHADOW");fixed.cull=glIsEnabled(GL_CULL_FACE)!=0;
        fixed.terrainPomShadows=scene_.renderSettings().terrainPomShadows;
        if(fixed.terrainPomShadows)for(const auto& surface:TerrainSurfaceLibrary::instance().surfaces)fixed.terrainParameters.emplace_back(surface.tileMeters,surface.heightMeters,surface.pom?1.f:0.f,surface.pixels?1.f:0.f);
        fixed.terrainUploads=fixed.terrainPomShadows&&resources_&&resources_->terrainSurfaces?resources_->terrainSurfaces->uploads():0;
        ShadowState dynamic=fixed;
        for(const auto& prepared:preparedShadowDraws_){
            const auto& draw=prepared.draw;const auto& mesh=*draw.mesh;const auto& matrix=draw.matrix;const auto& settings=*draw.settings;
            if(prepared.transparent||(!allCasters&&!prepared.selected))continue;
            auto& state=(allCasters?prepared.moving:prepared.live)?dynamic:fixed;
            ShadowItem item;item.mesh=&mesh;item.geometry=mesh.geometryRevision();item.pose=mesh.poseRevision();item.matrix=matrix;item.doubleSided=settings.doubleSided;item.alpha=settings.alphaMode;if(const auto* terrain=mesh.terrainDraw();terrain&&fixed.terrainPomShadows){item.terrainWeights=terrain->data->surfaces.revision();item.terrainPomField=terrain->pomField.get();item.terrainPomRevision=terrain->pomField?terrain->pomField->data.revision:0;}
            if(settings.alphaMode==1){item.opacity=settings.opacity;item.cutoff=settings.alphaCutoff;item.tiling=settings.tiling;item.mapping=settings.mappings[0];item.texture=settings.texture;item.image=settings.images[0].get();state.animated|=bool(item.mapping.animation);}
            const auto* terrain=mesh.terrainDraw();
            const auto* data=terrain?terrain->data.get():(draw.object->meshRenderer->terrainEnabled?draw.object->meshRenderer->terrain.get():nullptr);
            if(data&&fixed.terrainPomShadows){
                bool parallax=false;const auto& surfaces=TerrainSurfaceLibrary::instance().surfaces;
                for(int id=0;id<int(surfaces.size());++id)if((data->surfaceMask&(1u<<id))&&surfaces[id].pom&&surfaces[id].heightMeters>0){parallax=true;break;}
                if(parallax){
                    const auto [low,high]=mesh.selectionBounds(matrix);
                    const float nearest=glm::length(terrainPomFadeOrigin_-glm::clamp(terrainPomFadeOrigin_,low,high));
                    const float furthest=glm::length(glm::max(glm::abs(low-terrainPomFadeOrigin_),glm::abs(high-terrainPomFadeOrigin_)));
                    item.terrainFadeMode=nearest>=terrainPomFadeEnd_?0:furthest<=terrainPomFadeStart_?1:2;
                    if(item.terrainFadeMode==2)state.terrainFadeOrigin=terrainPomFadeOrigin_;
                }
            }
            state.draws.push_back(std::move(item));
        }
        return {std::move(fixed),std::move(dynamic)};
    }
    // Use the same conservative visibility test as the actual shadow draw.
    // Entering/leaving casters change this list, even outside the main camera.
    static ShadowState shadowFaceState(const ShadowState& source,const glm::mat4& view) {
        ShadowState result;result.lightSpace=view;result.program=source.program;result.cull=source.cull;result.terrainParameters=source.terrainParameters;result.terrainUploads=source.terrainUploads;
        for(const auto& draw:source.draws)if(draw.mesh->visible(view,draw.matrix)) {
            result.draws.push_back(draw);
            if(draw.terrainFadeMode==2)result.terrainFadeOrigin=source.terrainFadeOrigin;
            result.animated|=draw.alpha==1&&bool(draw.mapping.animation);
        }
        return result;
    }
    std::array<glm::vec4,16> punctualShadowInfo_{};
    std::array<glm::mat4,16> punctualShadowMatrices_{};
    std::vector<std::pair<ShadowState,ShadowState>> punctualShadowStates_;
    void renderPunctualShadows(const std::vector<PunctualLightData>& lights,const DrawStyle& style,const Object* preview){
        int layers=0;for(const auto& light:lights)layers+=light.type==2?1:6;
        if(punctualShadows_.resize(layers))punctualShadowStates_.clear();
        // One complete caster snapshot detects off-camera changes and animation.
        auto casters=shadowStates(preview,true);casters.first.lightSpace=casters.second.lightSpace=glm::mat4(1);
        const auto directionalSpace=lightSpace_;
        punctualShadowStates_.resize(layers);int base=0;
        for(std::size_t index=0;index<lights.size();++index){
            const auto& light=lights[index];float farPlane=light.range;
            if(farPlane<=0){farPlane=.1f;for(const auto* state:{&casters.first,&casters.second})for(const auto& draw:state->draws){
                const auto center=glm::vec3(draw.matrix*glm::vec4(draw.mesh->center(),1));
                const float scale=std::max({glm::length(glm::vec3(draw.matrix[0])),glm::length(glm::vec3(draw.matrix[1])),glm::length(glm::vec3(draw.matrix[2]))});
                farPlane=std::max(farPlane,glm::distance(center,light.position)+glm::length(draw.mesh->extent())*scale);
            }}
            farPlane=std::max(farPlane,.02f);const float nearPlane=std::min(.01f,farPlane*.001f);const int faces=light.type==2?1:6;
            const auto key="["+std::to_string(index)+"]";
            punctualShadowInfo_[index]=glm::vec4(float(base),float(faces),nearPlane,farPlane);
            material_.set("punctualShadowInfo"+key,punctualShadowInfo_[index]);
            const auto spot=faces==1?PunctualShadowMap::spotMatrix(light.position,light.direction,light.outerCos,nearPlane,farPlane):glm::mat4(1);
            punctualShadowMatrices_[index]=spot;material_.set("punctualShadowMatrix"+key,spot);
            shadowMaterial_.set("radialShadow",faces==6);shadowMaterial_.set("shadowLightPosition",light.position);shadowMaterial_.set("shadowFarPlane",farPlane);
            for(int face=0;face<faces;++face){
                lightSpace_=faces==1?spot:PunctualShadowMap::pointMatrix(light.position,face,nearPlane,farPlane);
                auto next=std::pair{shadowFaceState(casters.first,lightSpace_),shadowFaceState(casters.second,lightSpace_)};
                // Radial depth depends on farPlane as well as the view matrix.
                if(next!=punctualShadowStates_[base+face]||next.first.animated||next.second.animated){
                    shadowMaterial_.set("lightSpaceMatrix",lightSpace_);++fogShadowRevision_;auto target=punctualShadows_.bind(base+face);
                    drawBodies(glm::mat4(1),"Shadow",style,preview);
                    punctualShadowStates_[base+face]=std::move(next);
                }
            }
            base+=faces;
        }
        lightSpace_=directionalSpace;material_.set("lightSpaceMatrix",lightSpace_);material_.set("radialShadow",false);
        punctualShadows_.bindTexture();material_.set("hasPunctualShadowMap",true);
    }
    StaticModelBatches staticBatches_;
    glm::mat4 lightSpace_{1};DirectionalCascades cascades_;int cascadeCount_=0;
    static constexpr float terrainPomFadeStart_=30.f,terrainPomFadeEnd_=80.f;glm::vec3 terrainPomFadeOrigin_{0};
    struct DirectionalShadowCache {ShadowState fixed,moving;bool valid=false,staticValid=false,hadDynamic=false;};
    std::array<DirectionalShadowCache,4> directionalShadowCache_;std::unique_ptr<ShadowMap> staticShadow_;
    void captureScatterThickness(const Mesh& mesh,const glm::mat4& matrix,const glm::mat4& vp,const DrawStyle& style) {
        glFrontFace(glm::determinant(glm::mat3(matrix))<0?GL_CW:GL_CCW);
        const float scale=std::max({glm::length(glm::vec3(matrix[0])),glm::length(glm::vec3(matrix[1])),glm::length(glm::vec3(matrix[2]))});
        scatterThickness_.capture(material_,renderWidth_,renderHeight_,vp,mesh.extent()*scale,[&]{graphics_.DrawMesh(mesh,material_,matrix,vp,"ScatterDepth",style);});
    }
    static Mesh ground() {
        const std::array<Vertex,4> vertices{{
            {{-100,0,100},{0,1,0},{0,0}}, {{100,0,100},{0,1,0},{1,0}},
            {{100,0,-100},{0,1,0},{1,1}}, {{-100,0,-100},{0,1,0},{0,1}} }};
        const std::array<std::uint32_t,6> indices{0,1,2,0,2,3};
        return Mesh(vertices,indices);
    }
};
} // namespace engine
