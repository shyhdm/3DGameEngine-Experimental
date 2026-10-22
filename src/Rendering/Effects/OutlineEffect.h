#pragma once
#include "Rendering/Shader.h"
#include "Rendering/Mesh.h"
#include "Rendering/Effects/OutlineMaskBatch.h"
#include "Rendering/TerrainBatchRenderer.h"
#include "Tools/Camera.h"

namespace engine {

// 完整模型掩码用于找轮廓；独立的模型深度与场景深度只用于判断可见性。
class OutlineEffect
{
public:
    explicit OutlineEffect(const std::filesystem::path& shaderPath) : shader(shaderPath, { "selection","outline" })
    {
        gl::GenFramebuffers(1, &framebuffer);
        gl::GenVertexArrays(1, &vao);
        glGenTextures(3, textures);
    }
    ~OutlineEffect()
    {
        gl::DeleteFramebuffers(1, &framebuffer);
        gl::DeleteVertexArrays(1, &vao);
        glDeleteTextures(3, textures);
    }
    OutlineEffect(const OutlineEffect&) = delete;
    OutlineEffect& operator=(const OutlineEffect&) = delete;

    void Draw(const Mesh& mesh, const Camera& camera, int width, int height, const glm::mat4& model)
    {
        const std::array<std::pair<const Mesh*,glm::mat4>,1> meshes{{{&mesh,model}}};
        DrawGroup(meshes,camera,width,height);
    }
    void DrawGroup(std::span<const std::pair<const Mesh*,glm::mat4>> meshes,const Camera& camera,int width,int height,TerrainBatchRenderer* terrain=nullptr,const std::function<void(const glm::mat4&)>& stableSceneDepth={}) {
        if (width <= 0 || height <= 0) return;
        State saved; // 即使发生异常，也恢复当前场景的渲染状态。
        glPolygonMode(GL_FRONT_AND_BACK,GL_FILL);
        glDisable(GL_BLEND);
        glDisable(GL_SCISSOR_TEST);
        glDisable(GL_STENCIL_TEST);
        glDisable(GL_CULL_FACE);
        glDisable(GL_POLYGON_OFFSET_FILL);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        gl::ActiveTexture(0x84C2);
        if (width != storedWidth || height != storedHeight)
        {
            Allocate(textures[0], 0x8229, 0x1903 /* GL_RED */, GL_UNSIGNED_BYTE, width, height);
            Allocate(textures[1], 0x8CAC, GL_DEPTH_COMPONENT, GL_FLOAT, width, height);
            Allocate(textures[2], 0x8CAC, GL_DEPTH_COMPONENT, GL_FLOAT, width, height);
            storedWidth = width; storedHeight = height;
        }
        const auto vp=camera.projection(float(width)/height)*camera.view();
        if(!stableSceneDepth) {
            gl::BindFramebuffer(0x8CA8, static_cast<GLuint>(saved.draw));
            glBindTexture(GL_TEXTURE_2D, textures[2]);
            glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, width, height);
        }

        gl::BindFramebuffer(0x8D40, framebuffer);
        gl::FramebufferTexture2D(0x8D40, 0x8CE0, GL_TEXTURE_2D, textures[0], 0);
        gl::FramebufferTexture2D(0x8D40, 0x8D00, GL_TEXTURE_2D, textures[1], 0);
        glDrawBuffer(0x8CE0);
        glReadBuffer(0x8CE0);
        if (gl::CheckFramebufferStatus(0x8D40) != 0x8CD5)
            throw std::runtime_error("Outline framebuffer is incomplete.");

        glViewport(0, 0, width, height);
        if(stableSceneDepth) {
            // TAA's copied depth uses a different subpixel projection each frame.
            // Match the unjittered selection mask with its own scene-depth pass;
            // neither this depth nor the outline ever enters temporal history.
            gl::FramebufferTexture2D(0x8D40, 0x8D00, GL_TEXTURE_2D, textures[2], 0);
            glDepthMask(GL_TRUE);glClearDepth(1.0);glClear(GL_DEPTH_BUFFER_BIT);
            glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LESS);
            glColorMask(GL_FALSE,GL_FALSE,GL_FALSE,GL_FALSE);
            stableSceneDepth(vp);
            glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
            glDisable(GL_CULL_FACE);
            gl::FramebufferTexture2D(0x8D40, 0x8D00, GL_TEXTURE_2D, textures[1], 0);
        }
        glDepthMask(GL_TRUE);
        glClearDepth(1.0);
        glClearColor(0, 0, 0, 0);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LESS);
        DrawCalls::Scope maskScope(std::nullopt,"Mask");
        shader.usePass("selection");
        const bool batched=maskBatch.prepare(meshes,vp);
        terrainDraws.clear();
        shader.setBool("indexedTransforms",false);
        for(std::size_t i=0;i<meshes.size();++i) {
            const auto& [mesh,model]=meshes[i];
            SceneMeshDraw draw{nullptr,mesh,model,&terrainSettings,glm::vec3(1),{},"Terrain"};
            if(terrain&&terrain->accepts(draw)){terrainDraws.push_back(draw);continue;}
            if(batched&&!mesh->skinned()&&!mesh->gpuDeformed()&&!mesh->procedural()){if(i==maskBatch.first())maskBatch.draw(shader);continue;}
            shader.setMatrix4("mvp",vp*model);mesh->bindSkin(shader);mesh->draw();
        }
        if(terrain&&!terrainDraws.empty()){Material material(shader);terrain->draw(terrainDraws,material,vp,"selection",[](const SceneMeshDraw&){});}

        gl::BindFramebuffer(0x8CA9, static_cast<GLuint>(saved.draw));
        gl::BindFramebuffer(0x8CA8, static_cast<GLuint>(saved.read));
        glDisable(GL_DEPTH_TEST);
        glDepthMask(GL_FALSE);
        shader.usePass("outline");
        shader.setInt("selectionMask", 2);
        shader.setInt("selectionDepth", 3);
        shader.setInt("sceneDepth", 4);
        shader.setVector3("outlineColor", glm::vec3(0.15f, 0.85f, 1.0f));
        for (int i = 0; i < 3; ++i)
        {
            gl::ActiveTexture(0x84C2 + i);
            glBindTexture(GL_TEXTURE_2D, textures[i]);
            gl::BindSampler(2+i,0);
        }
        gl::BindVertexArray(vao);
        {DrawCalls::Scope compositeScope(std::nullopt,"Composite",{},"Fullscreen");glDrawArrays(GL_TRIANGLES, 0, 3);}
    }
private:
    Shader shader;
    OutlineMaskBatch maskBatch;
    MaterialSettings terrainSettings;
    std::vector<SceneMeshDraw> terrainDraws;
    GLuint framebuffer = 0, vao = 0, textures[3] = {};
    int storedWidth = 0, storedHeight = 0;

    struct State
    {
        GLint draw = 0, read = 0, viewport[4] = {}, depthFunc = 0, program = 0, vao = 0, activeTexture = 0, bindings[3] = {}, samplers[3] = {};
        GLint polygonMode[2]{},transformTexture=0,transformSampler=0;
        GLboolean depthWrite = GL_TRUE, colorWrite[4] = {};
        GLfloat clearColor[4] = {};
        GLdouble clearDepth = 1;
        static constexpr GLenum capabilities[6] = { GL_DEPTH_TEST,GL_BLEND,GL_SCISSOR_TEST,GL_STENCIL_TEST,GL_CULL_FACE,GL_POLYGON_OFFSET_FILL };
        bool enabled[6] = {};
        State()
        {
            glGetIntegerv(0x8CA6, &draw); glGetIntegerv(0x8CAA, &read);
            glGetIntegerv(GL_POLYGON_MODE,polygonMode);
            glGetIntegerv(GL_VIEWPORT, viewport); glGetIntegerv(GL_DEPTH_FUNC, &depthFunc);
            glGetIntegerv(0x8B8D, &program); glGetIntegerv(0x85B5, &vao);
            glGetIntegerv(0x84E0, &activeTexture);
            glGetBooleanv(GL_DEPTH_WRITEMASK, &depthWrite);
            glGetBooleanv(GL_COLOR_WRITEMASK, colorWrite);
            glGetFloatv(GL_COLOR_CLEAR_VALUE, clearColor);
            glGetDoublev(GL_DEPTH_CLEAR_VALUE, &clearDepth);
            for (int i = 0; i < 6; ++i) enabled[i] = glIsEnabled(capabilities[i]) != 0;
            gl::ActiveTexture(gl::Texture0+31);glGetIntegerv(0x8C2C,&transformTexture);glGetIntegerv(0x8919,&transformSampler);
            for (int i = 0; i < 3; ++i)
            {
                gl::ActiveTexture(0x84C2 + i);
                glGetIntegerv(GL_TEXTURE_BINDING_2D, &bindings[i]);
                glGetIntegerv(0x8919 /* GL_SAMPLER_BINDING */, &samplers[i]);
            }
        }
        ~State()
        {
            gl::BindFramebuffer(0x8CA9, static_cast<GLuint>(draw));
            gl::BindFramebuffer(0x8CA8, static_cast<GLuint>(read));
            glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
            glPolygonMode(GL_FRONT_AND_BACK,static_cast<GLenum>(polygonMode[0]));
            glDepthFunc(static_cast<GLenum>(depthFunc)); glDepthMask(depthWrite);
            glColorMask(colorWrite[0], colorWrite[1], colorWrite[2], colorWrite[3]);
            glClearColor(clearColor[0], clearColor[1], clearColor[2], clearColor[3]);
            glClearDepth(clearDepth);
            for (int i = 0; i < 6; ++i) { if (enabled[i]) glEnable(capabilities[i]); else glDisable(capabilities[i]); }
            for (int i = 0; i < 3; ++i) { gl::ActiveTexture(0x84C2 + i); glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(bindings[i])); gl::BindSampler(2+i,static_cast<GLuint>(samplers[i])); }
            gl::ActiveTexture(gl::Texture0+31);glBindTexture(0x8C2A,static_cast<GLuint>(transformTexture));gl::BindSampler(31,static_cast<GLuint>(transformSampler));
            gl::ActiveTexture(static_cast<GLenum>(activeTexture));
            gl::UseProgram(static_cast<GLuint>(program));
            gl::BindVertexArray(static_cast<GLuint>(vao));
        }
    };

    static void Allocate(GLuint texture, GLint format, GLenum external, GLenum type, int width, int height)
    {
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexImage2D(GL_TEXTURE_2D, 0, format, width, height, 0, external, type, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, 0x812F);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, 0x812F);
    }
};

} // namespace engine
