#pragma once
#include "Rendering/TerrainMesh.h"
#include <glm/gtc/matrix_inverse.hpp>

namespace engine {
inline bool raycastTerrain(const TerrainData& data,const glm::mat4& model,glm::vec3 origin,glm::vec3 ray,float& distance,glm::vec3& normal) {
    if(std::abs(glm::determinant(model))<1e-20f)return false;
    const auto inverse=glm::inverse(model);const auto p=glm::vec3(inverse*glm::vec4(origin,1)),d=glm::vec3(inverse*glm::vec4(ray,0));
    float enter=0,leave=distance;
    for(int axis:{0,2}) {
        const float low=data.visibleBounds[axis/2],high=data.visibleBounds[axis/2+2];
        if(std::abs(d[axis])<1e-20f){if(p[axis]<low||p[axis]>high)return false;continue;}
        float a=(low-p[axis])/d[axis],b=(high-p[axis])/d[axis];if(a>b)std::swap(a,b);enter=std::max(enter,a);leave=std::min(leave,b);if(leave<enter)return false;
    }
    const int cells=data.resolution-1;
    const auto start=p+d*enter;int x=std::clamp(int((double(start.x)+.5)*cells),0,cells-1),z=std::clamp(int((double(start.z)+.5)*cells),0,cells-1);
    const int sx=d.x>0?1:d.x<0?-1:0,sz=d.z>0?1:d.z<0?-1:0;
    const float infinity=std::numeric_limits<float>::infinity();
    const float dx=sx?1.f/(std::abs(d.x)*cells):infinity,dz=sz?1.f/(std::abs(d.z)*cells):infinity;
    float tx=sx?((float(x+(sx>0))/cells-.5f)-p.x)/d.x:infinity,tz=sz?((float(z+(sz>0))/cells-.5f)-p.z)/d.z:infinity;
    const std::array<std::uint32_t,6> indices{0,2,1,1,2,3};
    for(int step=0;step<=cells*2&&x>=0&&z>=0&&x<cells&&z<cells;++step) {
        std::array<Vertex,4> vertices;vertices[0].position=data.position(x,z);vertices[1].position=data.position(x+1,z);vertices[2].position=data.position(x,z+1);vertices[3].position=data.position(x+1,z+1);
        if(Mesh::raycastTriangles(vertices,indices,glm::mat4(1),p,d,distance,normal)){normal=glm::normalize(glm::transpose(glm::mat3(inverse))*normal);return true;}
        const float next=std::min(tx,tz);if(next>leave||(!sx&&!sz))break;
        if(tx<=tz){x+=sx;tx+=dx;}else{z+=sz;tz+=dz;}
    }
    return false;
}
}
