#pragma once
#include "Rendering/Mesh.h"
#include "Rendering/Texture.h"
#include <glm/glm.hpp>
#include <map>

namespace engine {
// Stackless local-space BVH for concave gem remnants. Rigid motion never
// invalidates it. Each node stores the texel after its subtree for miss jumps.
class FractureOptics {
    struct Triangle {glm::vec3 a,b,c,center;};
    struct Entry {Texture table;int texels=0;uint64_t last=0;};
    std::map<uint64_t,Entry> entries;
    uint64_t serial=0;
    static void build(Entry& entry,const Mesh& mesh){
        const auto v=mesh.vertices();const auto ids=mesh.indices();
        std::vector<Triangle> faces;
        for(size_t i=0;i+2<(ids.empty()?v.size():ids.size());i+=3){
            auto point=[&](int j){return v[ids.empty()?i+j:ids[i+j]].position;};
            auto a=point(0),b=point(1),c=point(2);
            faces.push_back({a,b,c,(a+b+c)/3.f});
        }
        if(faces.empty())return;
        std::vector<glm::vec4> table;
        auto emit=[&](auto&& self,size_t first,size_t end)->void{
            glm::vec3 lo(1e30f),hi(-1e30f);
            for(auto j=first;j<end;++j){
                auto& f=faces[j];
                lo=glm::min(lo,glm::min(f.a,glm::min(f.b,f.c)));
                hi=glm::max(hi,glm::max(f.a,glm::max(f.b,f.c)));
            }
            auto index=table.size();table.emplace_back(lo,0.f);table.emplace_back(hi,0.f);
            if(end-first<=4){
                table[index+1].w=float(end-first);
                for(auto j=first;j<end;++j){
                    auto& f=faces[j];table.emplace_back(f.a,0);table.emplace_back(f.b-f.a,0);table.emplace_back(f.c-f.a,0);
                }
            }else{
                auto d=hi-lo;int axis=d.y>d.x?1:0;if(d.z>d[axis])axis=2;
                auto mid=(first+end)/2;
                std::nth_element(faces.begin()+first,faces.begin()+mid,faces.begin()+end,
                    [axis](const auto& a,const auto& b){return a.center[axis]<b.center[axis];});
                self(self,first,mid);self(self,mid,end);
            }
            table[index].w=float(table.size());
        };
        emit(emit,0,faces.size());
        entry.texels=int(table.size());
        const int height=(entry.texels+511)/512;
        table.resize(height*512);
        entry.table.uploadFloatTable(512,height,&table.front().x);
    }
public:
    void clear(){entries.clear();}
    int bind(Material& material,const Mesh& mesh){
        auto id=mesh.geometryRevision();
        if(entries.size()>=64&&!entries.contains(id))
            entries.erase(std::min_element(entries.begin(),entries.end(),[](auto& a,auto& b){return a.second.last<b.second.last;}));
        auto& e=entries[id];e.last=++serial;
        if(!e.texels)build(e,mesh);
        // Unit 20 is the transmission map slot, excluded by MaterialShading::diamond.
        if(e.texels)material.setTexture("diamondTree",e.table,20);
        return e.texels;
    }
};
}
