#pragma once
#include "Rendering/MaterialShading.h"
#include "Rendering/FractureOptics.h"
#include "Rendering/Effects/JellyGpuFrame.h"
#include "Rendering/SceneInstanceBatches.h"
#include "Rendering/MaterialLibrary.h"
#include "Rendering/TransmissionBuffer.h"
#include "Rendering/RayTracing/HdrTransmissionGeometry.h"
#include "Rendering/RayTracing/RayTransform.h"

namespace engine {
// Scene and prefab preview use the same material routing and optical inputs.
// Each viewport owns its background buffer and cached convex hulls.
class SpecialSurfaceRenderer final {
    static glm::mat4 jellyFrame(const auto& draw){
        const auto [low,high]=draw.mesh->selectionBounds(draw.matrix);
        glm::mat4 cage(1);
        cage[3]=glm::vec4((low+high)*.5f,1);
        for(int axis=0;axis<3;++axis)cage[axis][axis]=std::max(.001f,high[axis]-low[axis]);
        // The generated sample has six ordered face grids. Averaging the
        // central patches yields a moving coordinate frame even for FEM meshes.
        const auto vertices=draw.mesh->vertices();
        constexpr int side=23,face=side*side;
        if(vertices.size()==6*face){
            auto patch=[&](int f){
                glm::vec3 p(0);
                for(int y=8;y<=14;++y)for(int x=8;x<=14;++x)
                    p+=vertices[f*face+y*side+x].position;
                return glm::vec3(draw.matrix*glm::vec4(p/49.f,1));
            };
            glm::mat4 fit(1);
            glm::vec3 center(0);
            for(int a=0;a<3;++a){
                const auto lo=patch(2*a),hi=patch(2*a+1);
                fit[a]=glm::vec4(hi-lo,0);center+=lo+hi;
            }
            fit[3]=glm::vec4(center/6.f,1);
            if(std::abs(glm::determinant(glm::mat3(fit)))>.08f*cage[0][0]*cage[1][1]*cage[2][2])cage=fit;
        }
        return cage;
    }
    HdrConvexGeometryCache diamondCache_;
    FractureOptics fractureOptics_;
    TransmissionBuffer transmissionBuffer_;
    bool gemBackground_=false;
public:
    void reset(){fractureOptics_.clear();diamondCache_={};gemBackground_=false;}
    void beginTransparent(){gemBackground_=false;}
    const std::vector<glm::vec4>* diamondPlanes(const SceneMeshDraw& draw,bool pbr,bool rayTracing){
        const auto& mesh=*draw.mesh;
        const auto& m=*draw.settings;
        const auto& matrix=draw.matrix;
        // Ray mode owns primary transmission, internal paths and caustics.
        if(rayTracing)return nullptr;
        if(!pbr||!MaterialShading::diamond(m,draw.object&&draw.object->softBody)||
           mesh.skinned()||!rayTransformInvertible(matrix))return nullptr;
        const auto& planes=diamondCache_.get(&mesh,mesh.geometryRevision(),[&]{
            const auto vertices=mesh.vertices();
            const auto indices=mesh.indices();
            const auto count=indices.empty()?vertices.size():indices.size();
            if(!count||count%3||count>2048*3)return std::vector<glm::vec4>{};
            std::vector<glm::vec4> packed(count/3*16);
            for(std::size_t i=0;i<count;++i){
                const auto index=indices.empty()?i:indices[i];
                if(index>=vertices.size())return std::vector<glm::vec4>{};
                const auto base=i/3*16+i%3;
                packed[base]=glm::vec4(vertices[index].position,1);
                packed[base+3]=glm::vec4(vertices[index].normal,0);
            }
            return hdrConvexPlanes(packed);
        });
        // The brilliant has 57 crown/pavilion facets plus 16 girdle planes.
        // Match diamondPlanes[80] in StandardLighting.glsl. Never truncate a hull.
        return planes.empty()||planes.size()>80?nullptr:&planes;
    }

    template<class Capture>
    void prepare(const SceneMeshDraw& draw,Material& material,MaterialTextures& textures,
                 TransparentState& restore,const glm::mat4& viewProjection,int width,int height,
                 bool pbr,bool rayTracing,Capture&& captureThickness,bool analyticBox=false){
        const auto& settings=*draw.settings;
        auto& shader=material.shader();
        const auto* planes=diamondPlanes(draw,pbr,rayTracing);
        material.clearTexture("diamondTree");
        int tree=0;
        if(!planes&&pbr&&!rayTracing&&draw.object&&draw.object->fractureOrigin&&
           MaterialShading::diamond(settings,bool(draw.object->softBody))&&!draw.mesh->skinned()&&rayTransformInvertible(draw.matrix))
            tree=fractureOptics_.bind(material,*draw.mesh);
        const bool gem=planes||tree;
        // Adjacent gems read the same opaque background, without mip generation.
        if(pbr&&!settings.unlit&&settings.transmission>0&&!(gem&&gemBackground_))
            transmissionBuffer_.capture(material,viewProjection,width,height,!gem);
        gemBackground_=gem;
        material.set("diamondCount",planes?static_cast<int>(planes->size()):-tree);
        if(gem){
            material.set("diamondInverse",glm::inverse(draw.matrix));
            if(shader.supportsSurfaces())shader.useSurface(SurfaceProgram::Diamond);
            else shader.usePass("Lit");
            const auto loc=gl::GetUniformLocation(shader.id(),"diamondPlanes[0]");
            if(planes&&loc>=0)gl::Uniform4fv(loc,static_cast<GLsizei>(planes->size()),glm::value_ptr(planes->front()));
        }
        restore.apply(settings);
        textures.apply(material,settings,draw.color,pbr,gem);
        if(pbr&&!settings.unlit&&settings.transmission>0)material.set("thicknessScale",std::max({glm::length(glm::vec3(draw.matrix[0])),glm::length(glm::vec3(draw.matrix[1])),glm::length(glm::vec3(draw.matrix[2]))}));
        if(pbr&&settings.useJelly()){
            if(!JellyGpuFrame::available(*draw.mesh))material.set("jellyFromWorld",glm::inverse(jellyFrame(draw)));
        }
        // Non-box glass needs its own rear depth, including clear non-scattering shells.
        const bool measureGlass=!analyticBox&&!gem&&!settings.useBubble();
        if(pbr&&!settings.unlit&&settings.transmission>0&&(measureGlass||settings.volumeScatter>0||settings.useJelly())&&
           settings.thickness>0&&settings.metallic<1) {
            captureThickness();
        }
    }
};
}
