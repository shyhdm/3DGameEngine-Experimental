#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "BlastAsset.h"
#include <string>
#include "BlastSurface.h"

#include <glm/glm.hpp>
#include <bit>
#include <array>

// Open skins have no well-defined inside. Clip the authored surfaces, never
// boolean-fill their windows or infer volume from a signed tetrahedron sum.
namespace skin {
using V=glm::vec3;
V pos(const BlastPoint& p){return {p.x,p.y,p.z};}
BlastPoint mixPoint(BlastPoint a,BlastPoint b,float t){
    using Fields=std::array<float,20>;
    auto x=std::bit_cast<Fields>(a),y=std::bit_cast<Fields>(b);
    for(unsigned i=0;i<x.size();++i)x[i]+=t*(y[i]-x[i]);
    auto v=std::bit_cast<BlastPoint>(x);
    v.tw=t<.5f?a.tw:b.tw;
    return v;
}
struct Triangle {BlastPoint a,b,c;unsigned slot;};
struct Cell {
    std::vector<Triangle> faces;
    V sum{0};float area=0;
    void append(BlastPoint a,BlastPoint b,BlastPoint c,unsigned slot){
        float w=.5f*glm::length(glm::cross(pos(b)-pos(a),pos(c)-pos(a)));
        if(!(w>1.e-12f))return;
        sum+=(pos(a)+pos(b)+pos(c))*(w/3.f);area+=w;
        faces.push_back({a,b,c,slot});
    }
};
int cut(BlastPacket& p){
    V lo(1e9f),hi(-1e9f);
    for(unsigned i=0;i<p.count;i++){
        auto v=pos(p.points[i]);
        if(!std::isfinite(v.x)||!std::isfinite(v.y)||!std::isfinite(v.z)||glm::any(glm::greaterThan(glm::abs(v),V(1e6f))))return 2;
        lo=glm::min(lo,v);hi=glm::max(hi,v);
    }
    V span=hi-lo;glm::ivec3 count(1);
    for(int n=0;n<4;n++){
        V d=span/V(count);
        int axis=d.x>=d.y&&d.x>=d.z?0:d.y>=d.z?1:2;
        count[axis]*=2;
    }
    V step=glm::max(span/V(count),V(1.e-8f));
    p.shellDepth=.012f*glm::length(span);
    Cell cells[16];
    auto bin=[&](V x){return glm::clamp(glm::ivec3((x-lo)/step),glm::ivec3(0),count-1);};
    auto key=[&](glm::ivec3 i){return i.x+count.x*(i.y+count.y*i.z);};
    for(unsigned j=0;j<p.count;j+=3){
        auto* t=p.points+j;
        auto first=bin(glm::min(pos(t[0]),glm::min(pos(t[1]),pos(t[2]))));
        auto last=bin(glm::max(pos(t[0]),glm::max(pos(t[1]),pos(t[2]))));
        for(int z=first.z;z<=last.z;z++)for(int y=first.y;y<=last.y;y++)for(int x=first.x;x<=last.x;x++){
            glm::ivec3 i(x,y,z);
            std::vector<BlastPoint> a(t,t+3),b;
            for(int k=0;k<3;k++)for(int side=0;side<2&&!a.empty();side++){
                if(side?i[k]==last[k]:i[k]==first[k])continue;
                float plane=lo[k]+step[k]*(i[k]+side);
                auto distance=[&](BlastPoint v){return (pos(v)[k]-plane)*(side?-1.f:1.f);};
                b.clear();auto prev=a.back();
                for(auto v:a){
                    float u=distance(prev),w=distance(v);
                    if((u<0)!=(w<0))b.push_back(mixPoint(prev,v,u/(u-w)));
                    if(w>=0)b.push_back(v);
                    prev=v;
                }
                a.swap(b);
            }
            for(size_t k=2;k<a.size();k++)cells[key(i)].append(a[0],a[k-1],a[k],p.slots[j/3]);
        }
    }
    unsigned n=0;p.parts=p.edges=p.ends[0]=0;
    V centers[16];glm::ivec3 coords[16];
    for(int i=0;i<16;i++){
        auto& c=cells[i];if(c.faces.empty())continue;
        centers[p.parts]=c.sum/c.area;
        coords[p.parts]={i%count.x,(i/count.x)%count.y,i/(count.x*count.y)};
        for(auto& f:c.faces){
            if(n+3>p.outputLimit)return 6;
            p.slots[n/3]=f.slot;p.cuts[n/3]=0;
            p.points[n++]=f.a;p.points[n++]=f.b;p.points[n++]=f.c;
        }
        p.ends[++p.parts]=n;
    }
    if(p.parts<2)return 4;
    // Link face neighbors, bridging disconnected islands only at their closest pair.
    unsigned component[16];for(unsigned i=0;i<p.parts;i++)component[i]=i;
    auto link=[&](unsigned i,unsigned j){
        auto d=centers[j]-centers[i],mid=(centers[j]+centers[i])*.5f;
        V normal=glm::length(d)>1.e-8f?glm::normalize(d):V(0,1,0);
        auto& e=p.links[p.edges++];e={i,j,p.shellDepth*glm::length(step)};
        for(int k=0;k<3;k++){e.center[k]=mid[k];e.normal[k]=normal[k];}
        unsigned old=component[j];
        for(unsigned k=0;k<p.parts;k++)if(component[k]==old)component[k]=component[i];
    };
    for(unsigned i=0;i<p.parts;i++)for(unsigned j=0;j<i;j++){
        auto d=glm::abs(coords[i]-coords[j]);if(d.x+d.y+d.z==1)link(i,j);
    }
    for(;;){
        float best=1e10f;unsigned a=0,b=0;
        for(unsigned i=0;i<p.parts;i++)for(unsigned j=0;j<i;j++)if(component[i]!=component[j]){
            float d=glm::length(centers[i]-centers[j]);if(d<best){best=d;a=i;b=j;}
        }
        if(a==b)break;
        link(a,b);
    }
    return 0;
}
}
// Malformed/non-manifold meshes never enter the native boolean cutter.
static int cook(BlastPacket& packet){
    ModelData data;
    std::vector<uint32_t> slots;
    if(!packet.count||packet.count%3||packet.count>BlastPacket::inputLimit)return 1;
    using Key=std::tuple<long long,long long,long long>;
    std::map<Key,unsigned> ids;
    std::map<std::pair<unsigned,unsigned>,int> edges;
    for(unsigned i=0;i<packet.count;i+=3){
        unsigned t[3];
        for(int j=0;j<3;j++){
            auto v=packet.points[i+j];
            for(float x:{v.x,v.y,v.z})if(!std::isfinite(x)||std::abs(x)>1e6f)return 2;
            Key k{std::llround(v.x*1e5),std::llround(v.y*1e5),std::llround(v.z*1e5)};
            t[j]=ids.emplace(k,unsigned(ids.size())).first->second;
        }
        if(t[0]==t[1]||t[1]==t[2]||t[2]==t[0])continue;
        slots.push_back(packet.slots[i/3]);
        for(int j=0;j<3;j++){
            if(++edges[{t[j],t[(j+1)%3]}]!=1)return 3;
            data.indices.push_back(unsigned(data.vertices.size()));data.vertices.push_back(packet.points[i+j]);
        }
    }
    for(auto& [e,n]:edges)if(!edges.count({e.second,e.first}))return 3;
    BlastMesh mesh(data);
    // The welded mesh is topology only. Carry the source triangle across boolean splits.
    if(mesh.Get().getFacetCount()!=data.vertices.size()/3)return 8;
    auto* facets=mesh.Get().getFacetsBufferWritable();
    for(unsigned i=0;i<mesh.Get().getFacetCount();++i)facets[i].materialId=surface::firstFace+i;
    BlastVoronoi sites(mesh,16,12345);BlastAsset asset(sites);
    auto& a=asset.GetAuthoringResult();
    if(a.chunkCount<3||a.chunkCount>33||!a.bondCount||a.bondCount>512)return 4;
    packet.parts=a.chunkCount-1;packet.edges=a.bondCount;
    for(unsigned i=0;i<a.bondCount;i++){
        auto& bond=a.bondDescs[i];
        auto x=bond.chunkIndices[0],y=bond.chunkIndices[1];
        if(!x||!y||x>packet.parts||y>packet.parts||x==y)return 5;
        auto& e=packet.links[i];
        e={x-1,y-1,bond.bond.area};
        for(int k=0;k<3;k++){
            e.center[k]=bond.bond.centroid[k];
            e.normal[k]=bond.bond.normal[k];
        }
    }
    unsigned n=0;packet.ends[0]=0;
    for(unsigned i=1;i<a.chunkCount;i++){
        for(unsigned j=a.geometryOffset[i];j<a.geometryOffset[i+1];j++){
            auto& t=a.geometry[j];
            if(n+3>BlastPacket::outputLimit)return 6;
            if(!surface::restore(packet.points+n,t,data))return 9;
            const bool cut=t.materialId==1000;
            packet.slots[n/3]=cut?UINT32_MAX:slots.at(t.materialId-surface::firstFace);
            packet.cuts[n/3]=cut?t.userData:0;
            n+=3;
        }
        packet.ends[i]=n;
    }
    return 0;
}
int wmain(int argc,wchar_t** argv){
    if(argc!=2)return 1;
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX);
    HANDLE mapping=OpenFileMappingW(FILE_MAP_ALL_ACCESS,FALSE,argv[1]);
    if(!mapping)return 1;
    auto* packet=static_cast<BlastPacket*>(MapViewOfFile(mapping,FILE_MAP_ALL_ACCESS,0,0,sizeof(BlastPacket)));
    int status=7;
    try{if(packet){packet->shellDepth=0;status=cook(*packet);if(status==3)status=skin::cut(*packet);}}catch(...){}
    if(packet)UnmapViewOfFile(packet);
    CloseHandle(mapping);return status;
}
