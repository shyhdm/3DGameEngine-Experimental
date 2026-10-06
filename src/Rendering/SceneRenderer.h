#pragma once
#include "Scene/Scene.h"
#include "Rendering/ShadowMap.h"
#include "Rendering/EnvironmentLighting.h"
#include "Rendering/Graphics/Graphics.h"
#include "Rendering/Models/ModelLibrary.h"
#include "Rendering/Models/StaticModelBatches.h"
#include "Rendering/SceneInstanceBatches.h"
#include "Rendering/MaterialLibrary.h"
#include "Rendering/TransmissionBuffer.h"
#include "Rendering/PbrLighting.h"
#include "Rendering/Effects/OutlineEffect.h"
#include "Rendering/Effects/SubsurfaceEffect.h"
#include "Rendering/Effects/ScatterThickness.h"
#include "Physics/PhysicsDebugRenderer.h"

namespace engine {
class SceneRenderer final {
public:
    SceneRenderer(Scene& scene,const std::filesystem::path& shaderPath)
        :scene_(scene),shader_(shaderPath,{"Lit","LitBasic","LitBasicPunctual","LitClassic","LitClassicPunctual","Shadow","Wireframe","Scatter","ScatterDepth"}),cube_(Mesh::cube()),plane_(ground()),environment_(shaderPath.parent_path().parent_path()/"Environments"/"kiara_1_dawn.ibl"),material_(shader_),outline_(shaderPath),subsurface_(shaderPath.parent_path()/"Subsurface.glsl") {
        environment_.configure(material_);
        material_.set("hasShadowMap",true);material_.set("shadowMap",1);
        material_.set("shadowBias",.0002f);material_.set("shadowStrength",.85f);
        material_.set("shadowFilterRadius",2);
    }
    Shader& shader() noexcept { return shader_; }
    const Mesh& objectMesh(const Object& object) {
        if(object.meshRenderer->groundSlab) return plane_;
        if(object.meshRenderer->importedModel) return models_.Get(object.meshRenderer->importedModel);
        return object.meshRenderer->model==ModelType::Box?cube_:models_.Get(object.meshRenderer->model);
    }
    template<class Visitor> void visitMeshes(const Object& object,Visitor&& visitor,bool geometryOnly=false,bool preserveCull=true) {
        if(object.assembly)object.assembly->sync();
        const auto data=object.meshRenderer->importedModel;
        if(data&&!data->parts.empty()) {
            if(auto* pose=object.meshRenderer->pose()) {
                for(std::size_t i=0;i<data->parts.size();++i)visitor(models_.Get(pose->meshes[i]),objectMatrix(object)*pose->transforms[i],&data->parts[i]);return;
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
    bool raycastObject(const Object& object,glm::vec3 origin,glm::vec3 ray,float& distance,glm::vec3& normal) {
        bool hit=false;visitMeshes(object,[&](const Mesh& mesh,const glm::mat4& matrix,const ImportedPart*){hit=mesh.raycast(matrix,origin,ray,distance,normal)||hit;});return hit;
    }
    static glm::mat4 objectMatrix(const Object& object) {
        auto matrix=object.matrix();
        if(object.meshRenderer->groundSlab) {
            // The reusable plane is 200 units wide; the collider is a one-unit-thick box.
            matrix=glm::translate(matrix,glm::vec3{0,0.5f,0});
            matrix=glm::scale(matrix,glm::vec3{0.005f,1,0.005f});
        }
        return matrix;
    }
    void render(PhysicsWorld& physics,int width,int height,const Object* preview=nullptr) {
        if (width<=0 || height<=0) return;
        renderWidth_=width;renderHeight_=height;staticBatches_.beginFrame();
        DrawCalls::Scope sceneScope(DrawCalls::Stage::Scene,"Lit");
        transparentDraws_.clear();scatterDraws_.clear();TransparentState restoreTransparency;glDisable(GL_BLEND);material_.set("hasSceneColor",false);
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
        const auto* source=scene_.light();
        const auto direction=source?-source->direction():glm::vec3{0,1,0};
        const auto radiance=source?source->radiance():glm::vec3{0};
        material_.set("lightDirection",-direction);
        material_.set("lightColor",radiance);
        const glm::vec3 eye=direction*40.0f;
        const glm::vec3 up=std::abs(direction[1])>0.99f?glm::vec3{0,0,1}:glm::vec3{0,1,0};
        const auto lightSpace=glm::orthoRH_NO(-18.0f,18.0f,-18.0f,18.0f,1.0f,100.0f)*glm::lookAtRH(eye,glm::vec3{0},up);
        const DrawStyle cubeStyle{{1,1},0.4f,48.0f};
        material_.set("lightSpaceMatrix",lightSpace);
        material_.set("cameraPosition",cameraPosition);
        setPunctualLights(material_,scenePunctualLights(scene_));
        lightSpace_=lightSpace;
        if(!settings.wireframe) {
            auto state=shadowState(preview);
            if(!shadowValid_||state.animated||state!=shadowState_) {
                auto target=shadow_.bind();drawBodies(glm::mat4{1},"Shadow",cubeStyle,preview);
                shadowState_=std::move(state);shadowValid_=true;
            }
        }
        glViewport(0,0,width,height);
        glClearColor(settings.background.x,settings.background.y,settings.background.z,1);
        glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
        const auto viewProjection=(*scene_.camera()).projection(static_cast<float>(width)/static_cast<float>(height))*(*scene_.camera()).view();
        if(settings.depthTest) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
        glDepthMask(settings.depthWrite?GL_TRUE:GL_FALSE);
        if(settings.cullBackFaces) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
        glCullFace(GL_BACK); glFrontFace(GL_CCW);
        if(settings.wireframe) {
            GLfloat range[2]={1,1}; glGetFloatv(0x846E /* GL_ALIASED_LINE_WIDTH_RANGE */,range);
            glLineWidth(std::clamp(settings.lineWidth,range[0],range[1]));
            glPolygonMode(GL_FRONT_AND_BACK,GL_LINE);
            shader_.usePass("Wireframe");
            for(const auto& owned:scene_.objects()) {
                const auto& item=*owned;
                if(!item.meshRenderer)continue;
                DrawCalls::Scope objectScope(DrawCalls::Stage::Scene,"Wireframe",item.name,item.meshRenderer->modelLabel,item.id());
                visitMeshes(item,[&](const Mesh& mesh,const glm::mat4& matrix,const ImportedPart* part){
                    if(!mesh.visible(viewProjection,matrix))return;
                    const auto& data=item.meshRenderer->importedModel;
                    const std::string_view name=part&&data&&part->node<data->nodes.size()?std::string_view(data->nodes[part->node].name):std::string_view(item.meshRenderer->modelLabel);
                    DrawCalls::Scope meshScope(std::nullopt,{},{},name);graphics_.DrawMesh(mesh,shader_,matrix,viewProjection);
                });
            }
            if(preview&&preview->meshRenderer) {
                DrawCalls::Scope objectScope(DrawCalls::Stage::Scene,"Wireframe",preview->name,preview->meshRenderer->modelLabel,preview->id());
                visitMeshes(*preview,[&](const Mesh& mesh,const glm::mat4& matrix,const ImportedPart*){graphics_.DrawMesh(mesh,shader_,matrix,viewProjection);});
            }
            drawSelectionOutline(width,height,preview);staticBatches_.endFrame();
            return;
        }
        shadow_.bindTexture(1);
        if(usesPbr())environment_.bind();
        drawBodies(viewProjection,"Lit",cubeStyle,preview);
        if(!scatterDraws_.empty()&&settings.depthTest&&settings.depthWrite) {
            subsurface_.apply(width,height,scene_.camera()->projection(float(width)/height),settings.lighting().exposureEV,[&]{
                for(const auto& draw:scatterDraws_){materialTextures_.apply(material_,*draw.settings,draw.color,true);material_.set("thicknessScale",std::max({glm::length(glm::vec3(draw.matrix[0])),glm::length(glm::vec3(draw.matrix[1])),glm::length(glm::vec3(draw.matrix[2]))}));if(draw.settings->doubleSided)glDisable(GL_CULL_FACE);else if(settings.cullBackFaces)glEnable(GL_CULL_FACE);glFrontFace(glm::determinant(glm::mat3(draw.matrix))<0?GL_CW:GL_CCW);DrawCalls::Scope scope(DrawCalls::Stage::Scene,"Scatter",draw.object->name,draw.meshName,draw.object->id());captureScatterThickness(*draw.mesh,draw.matrix,viewProjection,draw.style);graphics_.DrawMesh(*draw.mesh,material_,draw.matrix,viewProjection,"Scatter",draw.style);}
            });
        }
        drawTransparent(viewProjection,width,height);
        if(scene_.wireframe()) {DrawCalls::Scope debugScope(DrawCalls::Stage::Physics,"Collision","World","CollisionLines");physicsDebug_.Draw(physics,viewProjection);}
        drawSelectionOutline(width,height,preview);staticBatches_.endFrame();
    }
private:
    void drawSelectionOutline(int width,int height,const Object* preview) {
        const auto* object=preview?preview:scene_.selectedObject();
        if(!object||!object->meshRenderer)return;
        const auto node=preview?Scene::noNode:scene_.selectedModelNode();
        std::vector<std::pair<const Mesh*,glm::mat4>> meshes;
        visitMeshes(*object,[&](const Mesh& mesh,const glm::mat4& matrix,const ImportedPart* part){
            if(node==Scene::noNode||!part||part->node==node)meshes.emplace_back(&mesh,matrix);
        },true,false);
        DrawCalls::Scope scope(DrawCalls::Stage::Outline,preview?"Placement":"Selection",object->name,object->meshRenderer->modelLabel,object->id());
        outline_.DrawGroup(meshes,*scene_.camera(),width,height);
    }
    Scene& scene_;
    Shader shader_;
    Mesh cube_,plane_;
    EnvironmentLighting environment_;
    bool usesPbr()const{return scene_.renderSettings().lightingModel==LightingModel::CookTorranceGGX;}
    MaterialTextures materialTextures_;
    TransmissionBuffer transmissionBuffer_;
    struct TransparentDraw {const Object* object;const Mesh* mesh;glm::mat4 matrix;const MaterialSettings* settings;glm::vec3 color;DrawStyle style;std::string_view meshName;float depth;};
    std::vector<TransparentDraw> transparentDraws_,scatterDraws_;
    void drawTransparent(const glm::mat4& viewProjection,int width,int height) {
        if(transparentDraws_.empty())return;std::stable_sort(transparentDraws_.begin(),transparentDraws_.end(),[](const auto& a,const auto& b){return a.depth>b.depth;});TransparentState restore;
        for(const auto& draw:transparentDraws_){const auto& settings=*draw.settings;if(usesPbr()&&!settings.unlit&&settings.transmission>0)transmissionBuffer_.capture(material_,viewProjection,width,height);restore.apply(settings);materialTextures_.apply(material_,settings,draw.color,usesPbr());if(usesPbr()&&!settings.unlit&&settings.transmission>0)material_.set("thicknessScale",std::max({glm::length(glm::vec3(draw.matrix[0])),glm::length(glm::vec3(draw.matrix[1])),glm::length(glm::vec3(draw.matrix[2]))}));
            DrawCalls::Scope scope(DrawCalls::Stage::Scene,settings.alphaMode==2?"Transparent":"Transmission",draw.object->name,draw.meshName,draw.object->id());const auto cull=glIsEnabled(GL_CULL_FACE);if(settings.doubleSided)glDisable(GL_CULL_FACE);glFrontFace(glm::determinant(glm::mat3(draw.matrix))<0?GL_CW:GL_CCW);graphics_.DrawMesh(*draw.mesh,material_,draw.matrix,viewProjection,"Lit",draw.style);if(cull)glEnable(GL_CULL_FACE);
        }glFrontFace(GL_CCW);
    }
    ShadowMap shadow_;
    Material material_;
    Graphics graphics_;
    OutlineEffect outline_;
    ModelLibrary models_;
    SubsurfaceEffect subsurface_;
    ScatterThickness scatterThickness_;
    int renderWidth_=0,renderHeight_=0;
    PhysicsDebugRenderer physicsDebug_;
    void drawBodies(const glm::mat4& viewProjection,const std::string& pass,const DrawStyle& style,const Object* preview) {
        DrawCalls::Scope passScope(DrawCalls::Stage::Scene,pass);
        bodyDraws_.clear();
        const bool shadow=pass=="Shadow";
        const bool canReorder=shadow||(scene_.renderSettings().depthTest&&scene_.renderSettings().depthWrite);
        const auto collect=[&](const Object& item) {
            if(!item.meshRenderer)return;
            auto objectStyle=style;
            objectStyle.textureTiling=item.meshRenderer->material.tiling;
            objectStyle.specularStrength=item.meshRenderer->surface.x;objectStyle.shininess=item.meshRenderer->surface.y;
            visitDrawMeshes(item,[&](const Mesh& mesh,const glm::mat4& matrix,const ImportedPart* part,bool batched) {
                if(!mesh.visible(shadow?lightSpace_:viewProjection,matrix))return;
                const auto& renderer=*item.meshRenderer;
                const auto& data=renderer.importedModel;
                const std::string_view meshName=batched?std::string_view("StaticBatch"):part&&data&&part->node<data->nodes.size()?std::string_view(data->nodes[part->node].name):std::string_view(renderer.modelLabel);
                const auto slotIndex=part?static_cast<std::size_t>(part-data->parts.data()):0;
                const auto* slot=part&&slotIndex<renderer.materialSlots.size()?&renderer.materialSlots[slotIndex]:nullptr;
                const auto& settings=slot?slot->material:(part?part->material:renderer.material);
                const auto color=part?(slot?slot->color:part->color)*renderer.color:renderer.color;
                auto drawStyle=objectStyle;drawStyle.textureTiling=settings.tiling;
                if(slot){drawStyle.specularStrength=slot->surface.x;drawStyle.shininess=slot->surface.y;}
                if(shadow&&settings.transparent(usesPbr()))return;
                if(!shadow&&settings.transparent(usesPbr())) {
                    const auto center=matrix*glm::vec4(mesh.center(),1);const auto camera=scene_.camera()->view()*center;
                    transparentDraws_.push_back({&item,&mesh,matrix,&settings,color,drawStyle,meshName,-camera.z});return;
                }
                const bool scatter=!shadow&&usesPbr()&&settings.volumeScatter>0&&settings.thickness>0&&!settings.unlit&&settings.metallic<1;
                const bool animated=data&&data->animation;
                bodyDraws_.push_back({&item,&mesh,matrix,&settings,color,drawStyle,meshName,canReorder&&!scatter&&!animated&&!mesh.skinned()});
            },shadow);
        };
        for(const auto& item:scene_.objects())collect(*item);
        if(preview)collect(*preview);
        instanceBatches_.draw(graphics_,bodyDraws_,shadow,[&](const SceneMeshDraw& draw,GpuDrawBatch* batch,std::string_view sources) {
            const auto& settings=*draw.settings;
            DrawCalls::Scope scope(std::nullopt,{},batch?sources:std::string_view(draw.object->name),draw.meshName,draw.object->id());
            if(!shadow||settings.alphaMode==1)materialTextures_.apply(material_,settings,draw.color,usesPbr());else material_.set("alphaMode",0);
            if(!shadow&&usesPbr()&&settings.volumeScatter>0&&settings.thickness>0&&!settings.unlit&&settings.metallic<1) {
                material_.set("thicknessScale",std::max({glm::length(glm::vec3(draw.matrix[0])),glm::length(glm::vec3(draw.matrix[1])),glm::length(glm::vec3(draw.matrix[2]))}));
                captureScatterThickness(*draw.mesh,draw.matrix,viewProjection,draw.style);
                scatterDraws_.push_back({draw.object,draw.mesh,draw.matrix,draw.settings,draw.color,draw.style,draw.meshName,0});
            }
            const auto cull=glIsEnabled(GL_CULL_FACE);if(settings.doubleSided)glDisable(GL_CULL_FACE);
            glFrontFace(glm::determinant(glm::mat3(draw.matrix))<0?GL_CW:GL_CCW);
            if(batch)graphics_.DrawMeshInstanced(*draw.mesh,material_,*batch,viewProjection,pass,draw.style);
            else graphics_.DrawMesh(*draw.mesh,material_,draw.matrix,viewProjection,pass,draw.style);
            glFrontFace(GL_CCW);if(cull)glEnable(GL_CULL_FACE);
        });
    }
    std::vector<SceneMeshDraw> bodyDraws_;
    SceneInstanceBatches instanceBatches_;
    template<class Visitor> void visitDrawMeshes(const Object& object,Visitor&& visitor,bool geometryOnly=false) {
        if(const auto* groups=staticBatches_.get(object)) {
            const auto& source=*object.meshRenderer->importedModel;
            for(const auto& group:*groups){const auto& part=source.parts[group.first];const auto matrix=object.matrix()*(group.count>1?glm::mat4(1):part.transform);
                DrawCalls::Scope groupScope(std::nullopt,{}, {},group.count>1?"StaticBatch":"");
                visitor(models_.Get(group.mesh),matrix,&part,group.count>1);
            }
        } else visitMeshes(object,[&](const Mesh& mesh,const glm::mat4& matrix,const ImportedPart* part){visitor(mesh,matrix,part,false);},geometryOnly);
    }
    struct ShadowItem {
        const Mesh* mesh=nullptr;std::uint64_t geometry=0,pose=0;glm::mat4 matrix{1};bool doubleSided=false;int alpha=0;
        float opacity=1,cutoff=.5f;glm::vec2 tiling{1};MaterialMapping mapping;
        std::filesystem::path texture;const void* image=nullptr;
        bool operator==(const ShadowItem&)const=default;
    };
    struct ShadowState {
        glm::mat4 lightSpace{1};GLuint program=0;bool cull=false,animated=false;std::vector<ShadowItem> draws;
        bool operator==(const ShadowState&)const=default;
    };
    ShadowState shadowState(const Object* preview) {
        ShadowState state;state.lightSpace=lightSpace_;state.program=shader_.passes().at("PASS_SHADOW");state.cull=glIsEnabled(GL_CULL_FACE)!=0;
        const auto append=[&](const Object& object){if(!object.meshRenderer)return;
            visitDrawMeshes(object,[&](const Mesh& mesh,const glm::mat4& matrix,const ImportedPart* part,bool){
                if(!mesh.visible(lightSpace_,matrix))return;
                const auto& renderer=*object.meshRenderer;const auto index=part?static_cast<std::size_t>(part-renderer.importedModel->parts.data()):0;
                const auto& settings=part?(index<renderer.materialSlots.size()?renderer.materialSlots[index].material:part->material):renderer.material;
                if(settings.transparent(usesPbr()))return;
                ShadowItem item;item.mesh=&mesh;item.geometry=mesh.geometryRevision();item.pose=mesh.poseRevision();item.matrix=matrix;item.doubleSided=settings.doubleSided;item.alpha=settings.alphaMode;
                if(settings.alphaMode==1){item.opacity=settings.opacity;item.cutoff=settings.alphaCutoff;item.tiling=settings.tiling;item.mapping=settings.mappings[0];item.texture=settings.texture;item.image=settings.images[0].get();state.animated|=bool(item.mapping.animation);}
                state.draws.push_back(std::move(item));
            },true);
        };
        for(const auto& object:scene_.objects())append(*object);if(preview)append(*preview);return state;
    }
    StaticModelBatches staticBatches_;
    glm::mat4 lightSpace_{1};bool shadowValid_=false;ShadowState shadowState_;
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
