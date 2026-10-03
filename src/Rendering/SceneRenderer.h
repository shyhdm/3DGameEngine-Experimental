#pragma once
#include "Scene/Scene.h"
#include "Rendering/ShadowMap.h"
#include "Rendering/EnvironmentLighting.h"
#include "Rendering/Graphics/Graphics.h"
#include "Rendering/Models/ModelLibrary.h"
#include "Rendering/MaterialLibrary.h"
#include "Rendering/Effects/OutlineEffect.h"
#include "Physics/PhysicsDebugRenderer.h"

namespace engine {
class SceneRenderer final {
public:
    SceneRenderer(Scene& scene,const std::filesystem::path& shaderPath)
        :scene_(scene),shader_(shaderPath,{"Lit","Shadow","Wireframe"}),cube_(Mesh::cube()),plane_(ground()),environment_(shaderPath.parent_path().parent_path()/"Environments"/"kiara_1_dawn.ibl"),material_(shader_),outline_(shaderPath) {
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
            if(geometryOnly&&!data->nodes.empty()) {
                for(std::size_t node=0;node<data->nodes.size();++node) {
                    const ImportedPart* first=nullptr;bool compatible=true;
                    const auto sided=[&](const ImportedPart& p){const auto i=static_cast<std::size_t>(&p-data->parts.data());return i<object.meshRenderer->materialSlots.size()?object.meshRenderer->materialSlots[i].material.doubleSided:p.material.doubleSided;};
                    for(const auto& part:data->parts)if(part.node==node){if(!first)first=&part;else if(preserveCull&&sided(part)!=sided(*first))compatible=false;}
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
        DrawCalls::Scope sceneScope(DrawCalls::Stage::Scene,"Lit");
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
        if(!settings.wireframe) {
            auto target=shadow_.bind();
            drawBodies(glm::mat4{1},"Shadow",cubeStyle,preview);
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
                    const auto& data=item.meshRenderer->importedModel;
                    const std::string_view name=part&&data&&part->node<data->nodes.size()?std::string_view(data->nodes[part->node].name):std::string_view(item.meshRenderer->modelLabel);
                    DrawCalls::Scope meshScope(std::nullopt,{},{},name);graphics_.DrawMesh(mesh,shader_,matrix,viewProjection);
                });
            }
            return;
        }
        shadow_.bindTexture(1);
        environment_.bind();
        drawBodies(viewProjection,"Lit",cubeStyle,preview);
        if(scene_.wireframe()) {DrawCalls::Scope debugScope(DrawCalls::Stage::Physics,"Collision","World","CollisionLines");physicsDebug_.Draw(physics,viewProjection);}
        for(const auto& owned:scene_.objects()) if(scene_.selectedObject()==owned.get()&&owned->meshRenderer) {
            const auto& item=*owned;
            std::vector<std::pair<const Mesh*,glm::mat4>> meshes;
            visitMeshes(item,[&](const Mesh& mesh,const glm::mat4& matrix,const ImportedPart* part){
                if(scene_.selectedModelNode()==Scene::noNode||!part||part->node==scene_.selectedModelNode())meshes.emplace_back(&mesh,matrix);
            },true,false);
            DrawCalls::Scope outlineScope(DrawCalls::Stage::Outline,"Selection",item.name,item.meshRenderer->modelLabel,item.id());
            outline_.DrawGroup(meshes,(*scene_.camera()),width,height);
            break;
        }
    }
private:
    Scene& scene_;
    Shader shader_;
    Mesh cube_,plane_;
    EnvironmentLighting environment_;
    MaterialTextures materialTextures_;
    ShadowMap shadow_;
    Material material_;
    Graphics graphics_;
    OutlineEffect outline_;
    ModelLibrary models_;
    PhysicsDebugRenderer physicsDebug_;
    void drawBodies(const glm::mat4& viewProjection,const std::string& pass,const DrawStyle& style,const Object* preview) {
        DrawCalls::Scope passScope(DrawCalls::Stage::Scene,pass);
        const auto drawObject=[&](const Object& item) {
            if(!item.meshRenderer)return;
            DrawCalls::Scope objectScope(std::nullopt,{},item.name,item.meshRenderer->modelLabel,item.id());
            auto objectStyle=style;
            objectStyle.textureTiling=item.meshRenderer->material.tiling;
            objectStyle.specularStrength=item.meshRenderer->surface.x;objectStyle.shininess=item.meshRenderer->surface.y;
            auto& material=material_;
            visitMeshes(item,[&](const Mesh& mesh,const glm::mat4& matrix,const ImportedPart* part) {
                const auto& data=item.meshRenderer->importedModel;
                const std::string_view meshName=part&&data&&part->node<data->nodes.size()?std::string_view(data->nodes[part->node].name):std::string_view(item.meshRenderer->modelLabel);
                DrawCalls::Scope meshScope(std::nullopt,{},{},meshName);
                const auto slotIndex=part?static_cast<std::size_t>(part-item.meshRenderer->importedModel->parts.data()):0;
                const auto* slot=part&&slotIndex<item.meshRenderer->materialSlots.size()?&item.meshRenderer->materialSlots[slotIndex]:nullptr;
                const auto& settings=slot?slot->material:(part?part->material:item.meshRenderer->material);
                const auto color=part?(slot?slot->color:part->color)*item.meshRenderer->color:item.meshRenderer->color;
                auto drawStyle=objectStyle;drawStyle.textureTiling=settings.tiling;
                if(slot){drawStyle.specularStrength=slot->surface.x;drawStyle.shininess=slot->surface.y;}
                if(pass!="Shadow")materialTextures_.apply(material,settings,color);
                const auto cull=glIsEnabled(GL_CULL_FACE);if(settings.doubleSided)glDisable(GL_CULL_FACE);
                graphics_.DrawMesh(mesh,material,matrix,viewProjection,pass,drawStyle);
                if(cull)glEnable(GL_CULL_FACE);
            },pass=="Shadow");
        };
        for(const auto& item:scene_.objects()) drawObject(*item);
        if(preview) drawObject(*preview);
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
