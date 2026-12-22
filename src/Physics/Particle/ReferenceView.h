#pragma once
#include "ModelRenderer.h"
#include "SkyEnvironment.h"

namespace engine::particles {
// Original test-room backdrop. Only used in the explicitly selected reference view.
class ReferenceView {
struct ModelData
{
    std::vector<Vertex> vertices;
    std::vector<unsigned int> indices;
};

    static void VertexAt(ModelData& data, glm::vec3 p, glm::vec3 n, float u, float v)
    {
        // 法线同时用于给模型生成基础顶点颜色，之后可自行修改 r/g/b。
        glm::vec3 color = glm::vec3(0.55f) + n * 0.25f;
        data.vertices.push_back({ p.x,p.y,p.z,color.r,color.g,color.b,n.x,n.y,n.z,u,v });
    }

    static void Triangle(ModelData& data, unsigned int a, unsigned int b, unsigned int c)
    {
        data.indices.insert(data.indices.end(), { a,b,c });
    }

    static void Face(ModelData& data, glm::vec3 center, glm::vec3 u, glm::vec3 v, glm::vec3 normal)
    {
        unsigned int first = static_cast<unsigned int>(data.vertices.size());
        VertexAt(data, center - u - v, normal, 0, 0);
        VertexAt(data, center + u - v, normal, 1, 0);
        VertexAt(data, center + u + v, normal, 1, 1);
        VertexAt(data, center - u + v, normal, 0, 1);
        Triangle(data, first, first + 1, first + 2);
        Triangle(data, first, first + 2, first + 3);
    }

    static ModelData Box()
    {
        ModelData data;
        for (glm::vec3 normal : {glm::vec3(1, 0, 0), glm::vec3(-1, 0, 0), glm::vec3(0, 1, 0), glm::vec3(0, -1, 0), glm::vec3(0, 0, 1), glm::vec3(0, 0, -1)})
        {
            glm::vec3 u = std::abs(normal.y) > 0.5f ? glm::vec3(1, 0, 0) : glm::cross(glm::vec3(0, 1, 0), normal);
            Face(data, normal * 0.5f, u * 0.5f, glm::cross(normal, u) * 0.5f, normal);
        }
        return data;
    }

    static ModelData Plane()
    {
        ModelData data;
        Face(data, glm::vec3(0), glm::vec3(0.5f, 0, 0), glm::vec3(0, 0, -0.5f), glm::vec3(0, 1, 0));
        return data;
    }


    static Mesh upload(const ModelData& d){return Mesh(d.vertices,d.indices);}
    Mesh plane=upload(Plane()),box=upload(Box());
    ModelRenderer renderer;
    Material groundMaterial;
    std::shared_ptr<SkyEnvironment> sky=SkyEnvironment::Shared();
    glm::vec3 cachedSun{};
    bool cached=false;
    static glm::mat4 matrix(glm::vec3 p,glm::vec3 scale){
        return glm::scale(glm::translate(glm::mat4(1),p),scale);
    }
    void walls(bool shadowPass){
        const glm::vec3 center(0,4,0),size(10,8,10);
        // Visual walls only; the original water collision box is unchanged.
        constexpr float thickness = .25f;
        const glm::vec3 wallSizes[] = {
            {thickness, size.y + 2 * thickness, size.z + 2 * thickness},
            {thickness, size.y + 2 * thickness, size.z + 2 * thickness},
            {size.x, size.y + 2 * thickness, thickness},
            {size.x + 2 * thickness, thickness, size.z + 2 * thickness}
        };
        const glm::vec3 offsets[] = {
            {-(size.x + thickness) * .5f, 0, 0},
            { (size.x + thickness) * .5f, 0, 0},
            {0, 0, -(size.z + thickness) * .5f},
            {0, (size.y + thickness) * .5f, 0}
        };
        for (int i = 0; i < 4; ++i) {
            auto wall=matrix(center+offsets[i],wallSizes[i]);
            if (shadowPass) renderer.DrawShadow(box, wall);
            else { Material material; material.baseColor = glm::vec3(1.f); material.baseTexture = groundMaterial.baseTexture; material.textureTiling = glm::vec2(4.f); renderer.DrawMesh(box, wall, material); }
        }
        // A small diffuse ceiling fixture, also visible in the cached reflection.
        if(!shadowPass){
            auto lamp=matrix(center+glm::vec3(0,size.y*.5f-.06f,0),{1.2f,.12f,1.2f});
            Material material;material.baseColor=glm::vec3(.25f);material.emission=glm::vec3(.65f);material.specularStrength=0;
            renderer.DrawMesh(box,lamp,material);
        }
    }

    void background(const Camera& view,int w,int h,bool enclosed){
        renderer.BeginDraw(view,w,h);
        renderer.DrawMesh(plane,matrix({0,0,0},{30,1,30}),groundMaterial);
        if(enclosed)walls(false);
    }
public:
    ReferenceView(){
        groundMaterial.baseColor=glm::vec3(1);
        groundMaterial.baseTexture=std::make_shared<Texture>("Assets/Textures/Particle/checker.png");
        groundMaterial.textureTiling=glm::vec2(15);
    }
    void draw(Camera& camera,int width,int height,bool enclosed){
        SceneLight::interiorPower=enclosed?1.4f:0.f;
        SceneLight::interiorPosition={0,8.f-.35f,0};
        renderer.BeginShadowPass();
        renderer.DrawShadow(plane,matrix({0,0,0},{30,1,30}));
        if(enclosed)walls(true);
        renderer.EndShadowPass();
        sky->EnableLocal(enclosed);
        if(enclosed&&(!cached||cachedSun!=SceneLight::sun)){
            renderer.shadowsEnabled=false;
            try{
                sky->CaptureLocal({0,4,0},[&](const Camera& v,int size){background(v,size,size,true);});
            }catch(...){renderer.shadowsEnabled=true;throw;}
            renderer.shadowsEnabled=true;
            cached=true;cachedSun=SceneLight::sun;
        }
        glDepthMask(GL_TRUE);
        glClearColor(.1f,.16f,.24f,1);
        glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
        sky->Draw(camera,width,height);
        background(camera,width,height,enclosed);
        camera.environment=sky->ReflectionTexture();
    }
};
}
