#pragma once
#include "Rendering/Graphics/RenderCommon.h"

namespace engine::detail {
class MeshRenderer final : private DrawSupport {
public:
    void DrawMesh(const Mesh& mesh,Shader& shader,const glm::mat4& model,
                  const glm::mat4& viewProjection,const DrawStyle& style={}) {
        checkContext(); checkMesh(mesh);
        shader.use(); setDrawUniforms(shader,false,model,viewProjection,style);
        mesh.bindSkin(shader);mesh.draw();
    }
    void DrawMesh(const Mesh& mesh,Material& material,const glm::mat4& model,
                  const glm::mat4& viewProjection,const std::string& pass="Default",const DrawStyle& style={}) {
        checkContext(); checkMesh(mesh);
        DrawCalls::Scope passScope(std::nullopt,pass);
        material.use(pass);
        DrawMesh(mesh,material.shader(),model,viewProjection,style);
    }
};
} // namespace engine::detail
