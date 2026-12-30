#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "BlastAsset.h"
#include <string>
#include "BlastSurface.h"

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
    try{if(packet)status=cook(*packet);}catch(...){}
    if(packet)UnmapViewOfFile(packet);
    CloseHandle(mapping);return status;
}
