#pragma once
#include "Scene/Scene.h"
#include "Rendering/ShadowMap.h"
#include "Rendering/Graphics/Graphics.h"
#include "Rendering/Models/ModelLibrary.h"
#include "Rendering/MaterialLibrary.h"
#include "Rendering/Effects/OutlineEffect.h"
#include "Physics/PhysicsDebugRenderer.h"

namespace engine {
class SceneRenderer final {
public:
    SceneRenderer(Scene& scene,const std::filesystem::path& shaderPath)
        :scene_(scene),shader_(shaderPath,{"Lit","Shadow","Wireframe"}),cube_(Mesh::cube()),plane_(ground()),material_(shader_),outline_(shaderPath) {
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
        if(!scene_.camera()) {
            const auto& background=scene_.renderSettings().background;
            glClearColor(background.x,background.y,background.z,1);
            glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);return;
        }
        struct RenderStateGuard {
            GLint mode[2]{},depthFunc=GL_LESS,cullMode=GL_BACK,frontFace=GL_CCW;
            GLboolean depth=glIsEnabled(GL_DEPTH_TEST),cull=glIsEnabled(GL_CULL_FACE),write=GL_TRUE;
            GLfloat width=1;
            RenderStateGuard() {
                glGetIntegerv(GL_POLYGON_MODE,mode); glGetIntegerv(GL_DEPTH_FUNC,&depthFunc);
                glGetIntegerv(GL_CULL_FACE_MODE,&cullMode); glGetIntegerv(GL_FRONT_FACE,&frontFace);
                glGetBooleanv(GL_DEPTH_WRITEMASK,&write); glGetFloatv(GL_LINE_WIDTH,&width);
            }
            ~RenderStateGuard() {
                glPolygonMode(GL_FRONT_AND_BACK,static_cast<GLenum>(mode[0]));
                if(depth) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
                if(cull) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
                glDepthFunc(depthFunc); glDepthMask(write); glCullFace(cullMode); glFrontFace(frontFace); glLineWidth(width);
            }
        } renderStateGuard;
        const auto& settings=scene_.renderSettings();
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
                const auto& mesh=objectMesh(item);
                graphics_.DrawMesh(mesh,shader_,objectMatrix(item),viewProjection);
            }
            return;
        }
        shadow_.bindTexture(1);
        drawBodies(viewProjection,"Lit",cubeStyle,preview);
        if(scene_.wireframe()) physicsDebug_.Draw(physics,viewProjection);
        for(const auto& owned:scene_.objects()) if(scene_.selectedObject()==owned.get()&&owned->meshRenderer) {
            const auto& item=*owned;
            const auto& mesh=objectMesh(item);
            outline_.Draw(mesh,(*scene_.camera()),width,height,objectMatrix(item));
            break;
        }
    }
private:
    Scene& scene_;
    Shader shader_;
    Mesh cube_,plane_;
    MaterialTextures materialTextures_;
    ShadowMap shadow_;
    Material material_;
    Graphics graphics_;
    OutlineEffect outline_;
    ModelLibrary models_;
    PhysicsDebugRenderer physicsDebug_;
    void drawBodies(const glm::mat4& viewProjection,const std::string& pass,const DrawStyle& style,const Object* preview) {
        const auto drawObject=[&](const Object& item) {
            if(!item.meshRenderer)return;
            auto objectStyle=style;
            objectStyle.textureTiling=item.meshRenderer->material.tiling;
            objectStyle.specularStrength=item.meshRenderer->surface.x;objectStyle.shininess=item.meshRenderer->surface.y;
            auto& material=material_;
            material.set("hasBaseTexture",!item.meshRenderer->material.texture.empty());
            if(!item.meshRenderer->material.texture.empty()) material.setTexture("baseTexture",materialTextures_.get(item.meshRenderer->material.texture),0);
            material.set("materialColor",item.meshRenderer->color);
            material.set("metallic",item.meshRenderer->material.metallic);material.set("roughness",item.meshRenderer->material.roughness);
            material.set("ambientStrength",item.meshRenderer->material.ambient);material.set("diffuseStrength",item.meshRenderer->material.diffuse);
            graphics_.DrawMesh(objectMesh(item),material,objectMatrix(item),viewProjection,pass,objectStyle);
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
