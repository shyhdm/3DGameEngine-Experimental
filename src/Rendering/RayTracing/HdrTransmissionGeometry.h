#pragma once
#include <glm/glm.hpp>
#include <span>
#include <vector>
#include <cmath>
#include <map>
#include <array>
#include <cstdint>
namespace engine {
// Closed, consistently oriented convex triangle surfaces only. Weld exact
// positions across normal/UV seams; do not close gaps or approximate a hull.
// Bound first-use work; complex meshes stay on general self traversal.
inline std::vector<glm::vec4> hdrConvexPlanes(std::span<const glm::vec4> packed){
    if(packed.empty()||packed.size()%16||packed.size()/16>2048)return {};
    std::map<std::array<float,3>,std::uint32_t> welded;
    std::vector<glm::vec3> vertices;
    struct Edge {int count=0,balance=0;};
    std::map<std::pair<std::uint32_t,std::uint32_t>,Edge> edges;
    for(std::size_t i=0;i<packed.size();i+=16){
        std::array<std::uint32_t,3> face;
        for(int j=0;j<3;++j){
            const auto p=glm::vec3(packed[i+j]);
            for(int k=0;k<3;++k)if(!std::isfinite(p[k]))return {};
            const auto [it,inserted]=welded.emplace(std::array{p.x,p.y,p.z},std::uint32_t(vertices.size()));
            if(inserted)vertices.push_back(p);face[j]=it->second;
        }
        if(face[0]==face[1]||face[1]==face[2]||face[2]==face[0])return {};
        for(int j=0;j<3;++j){
            auto a=face[j],b=face[(j+1)%3];const int direction=a<b?1:-1;if(a>b)std::swap(a,b);
            auto& edge=edges[{a,b}];if(++edge.count>2)return {};edge.balance+=direction;
        }
    }
    for(const auto& [key,edge]:edges)if(edge.count!=2||edge.balance!=0)return {};
    if(std::int64_t(vertices.size())-std::int64_t(edges.size())+std::int64_t(packed.size()/16)!=2)return {};
    if(vertices.size()*(packed.size()/16)>2000000)return {};
    glm::vec3 center(0);float magnitude=0;
    for(std::size_t i=0;i<packed.size();i+=16)for(int j=0;j<3;++j){const auto p=glm::vec3(packed[i+j]);for(int k=0;k<3;++k)if(!std::isfinite(p[k]))return {};center+=p;magnitude=std::max(magnitude,glm::length(p));}
    center/=float(packed.size()/16*3);const float tolerance=std::max(magnitude*1e-5f,1e-7f);
    std::vector<glm::vec4> planes;
    for(std::size_t i=0;i<packed.size();i+=16){
        const auto a=glm::vec3(packed[i]),b=glm::vec3(packed[i+1]),c=glm::vec3(packed[i+2]);
        auto n=glm::cross(b-a,c-a);const float length=glm::length(n);if(length<1e-12f)return {};n/=length;if(glm::dot(n,center-a)>=-tolerance)return {};
        // Facet acceleration must not replace a smooth shading normal by a
        // triangle normal (e.g. turn smooth glass spheres into faceted glass).
        for(int vertex=0;vertex<3;++vertex){
            const auto normal=glm::vec3(packed[i+3+vertex]);const float size=glm::length(normal);
            if(!std::isfinite(size)||size<1e-12f||glm::dot(n,normal/size)<.99999f)return {};
        }
        const float d=glm::dot(n,a);
        for(auto vertex:vertices)if(glm::dot(n,vertex)>d+tolerance)return {};
        bool duplicate=false;for(const auto& plane:planes)if(glm::dot(n,glm::vec3(plane))>.999999f&&std::abs(plane.w-d)<tolerance){duplicate=true;break;}
        if(!duplicate)planes.emplace_back(n,d);
        if(planes.size()>128)return {};
    }
    return planes.size()>=4&&planes.size()<=128?planes:std::vector<glm::vec4>{};
}
// Per-facet triangle ranges retain exact barycentrics, vertex colors and normal
// bounds. Records begin with one (first,count) per plane, followed by local IDs.
inline std::vector<glm::vec4> convexFacetTriangles(std::span<const glm::vec4> packed,std::span<const glm::vec4> planes){
    if(packed.empty()||planes.empty())return {};
    std::vector<std::vector<int>> groups(planes.size());
    for(std::size_t i=0;i<packed.size();i+=16){
        if(packed[i+9].w!=packed[9].w)return {};
        const auto a=glm::vec3(packed[i]),b=glm::vec3(packed[i+1]),c=glm::vec3(packed[i+2]);
        const auto normal=glm::normalize(glm::cross(b-a,c-a));bool found=false;
        for(std::size_t facet=0;facet<planes.size();++facet){const auto plane=planes[facet];
            if(glm::dot(normal,glm::vec3(plane))>.999999f&&std::abs(glm::dot(glm::vec3(plane),a)-plane.w)<=std::max(std::abs(plane.w)*1e-5f,1e-7f)){groups[facet].push_back(int(i/16));found=true;break;}
        }
        if(!found)return {};
    }
    std::vector<glm::vec4> result(planes.size());
    for(std::size_t facet=0;facet<groups.size();++facet){
        if(groups[facet].empty())return {};
        result[facet]=glm::vec4(float(result.size()),float(groups[facet].size()),0,0);
        for(auto triangle:groups[facet])result.emplace_back(float(triangle),0,0,0);
    }
    return result;
}
// CPU recognition survives material-table rebuilds. GPU offsets have a separate
// cache because those offsets become invalid when the texture table is rebuilt.
// Cache rejection as well as success; revision changes retire the old result.
class HdrConvexGeometryCache {
    std::map<std::pair<std::uintptr_t,std::uint64_t>,std::vector<glm::vec4>> entries_;
public:
    template<class Factory>
    const std::vector<glm::vec4>& get(const void* mesh,std::uint64_t revision,Factory&& build){
        const auto identity=reinterpret_cast<std::uintptr_t>(mesh);const auto key=std::pair{identity,revision};
        if(auto found=entries_.find(key);found!=entries_.end())return found->second;
        auto it=entries_.lower_bound({identity,0});
        while(it!=entries_.end()&&it->first.first==identity)it=entries_.erase(it);
        return entries_.emplace(key,build()).first->second;
    }
};
}
