#pragma once
#include "Rendering/Mesh.h"
#include "Rendering/GpuCompute.h"
#include <map>
#include <functional>
namespace engine {
// GPU refit for the software traversal backend; topology is built only once.
class RaySoftGeometry final {
    struct Entry{GLuint topology=0;uint64_t revision=0,pose=0,epoch=0;const Mesh* mesh=nullptr;std::vector<glm::uvec2> jobs;};
    std::map<int,Entry> entries_;GpuCompute geometry_,emitter_;GLuint emitterScratch_=0;std::size_t scratchBytes_=0;
public:
    ~RaySoftGeometry(){clear();if(emitterScratch_)gl::DeleteBuffers(1,&emitterScratch_);}
    void clear(){for(auto& [root,e]:entries_)if(e.topology)gl::DeleteBuffers(1,&e.topology);entries_.clear();}
    void retain(const std::vector<int>& roots){for(auto it=entries_.begin();it!=entries_.end();)if(std::find(roots.begin(),roots.end(),it->first)==roots.end()){gl::DeleteBuffers(1,&it->second.topology);it=entries_.erase(it);}else ++it;}
    void update(const std::filesystem::path& path,int root,const Mesh& mesh,std::span<const uint32_t> order,std::span<const glm::vec4> nodes,uint32_t first,GLuint triangles,GLuint tree,uint64_t epoch){
        auto& e=entries_[root];if(e.mesh==&mesh&&e.revision==mesh.gpuTopologyRevision()&&e.pose==mesh.geometryRevision()&&e.epoch==epoch)return;
        GpuCompute::State state;
        if(!geometry_.program()){
            auto source=GpuCompute::read(path/"RayTracing/Tracing/RaySkinning.glsl");
            const auto replace=[&](const std::string& a,const std::string& b){auto pos=source.find(a);if(pos==std::string::npos)throw std::runtime_error("Soft ray shader interface changed");source.replace(pos,a.size(),b);};
            replace("#version 460","#version 430");replace("writeonly buffer PosedVertices {vec4 vertices[];};","buffer Nodes {vec4 nodes[];};");
            replace("layout(push_constant) uniform SkinConfig {uint firstTriangle;uint vertexCount;uint jointCount;uint unused;} config;","struct SkinConfig {uint firstTriangle;uint vertexCount;uint jointCount;uint unused;};\nuniform uvec4 gpuConfig;\n#define config SkinConfig(gpuConfig.x,gpuConfig.y,gpuConfig.z,gpuConfig.w)");
            replace("    vertices[v]=vec4(position,1);","");
            replace("vec3 softFaceNormal(uvec3 face){","layout(std430,binding=4) readonly buffer SoftFrames {vec4 frameData[];};\nvec3 softFaceNormal(uvec3 face){");
            replace("normal=boneData[uint(bindData[base].w)+source.x*2].xyz;","normal=frameData[source.x*2].xyz;");
            replace("void main(){",R"(void refit(){uint j=gl_GlobalInvocationID.x;if(j>=config.vertexCount)return;uint n=(config.firstTriangle+uint(bindData[config.jointCount+j].x))*2;vec4 low=nodes[n],high=nodes[n+1];vec3 lo=vec3(3.402823e38),hi=-lo;
 if(high.w<0){uint a=uint(low.w)*2,b=uint(-high.w-1)*2;lo=min(nodes[a].xyz,nodes[b].xyz);hi=max(nodes[a+1].xyz,nodes[b+1].xyz);}else for(uint t=uint(low.w);t<uint(low.w+high.w);++t)for(uint c=0;c<3;++c){vec3 p=triangles[t*16+c].xyz;lo=min(lo,p);hi=max(hi,p);}nodes[n]=vec4(lo,low.w);nodes[n+1]=vec4(hi,high.w);}
void main(){if(config.unused!=0){refit();return;})");geometry_.source(source);
        }
        if(e.mesh!=&mesh||e.revision!=mesh.gpuTopologyRevision()){
            std::vector<std::vector<glm::uvec3>> adjacency(mesh.vertexCount());const auto indices=mesh.indices();
            for(std::size_t i=0;i<indices.size();i+=3){glm::uvec3 face(indices[i],indices[i+1],indices[i+2]);for(int c=0;c<3;++c)adjacency[face[c]].push_back(face);}
            std::vector<glm::vec4> data(order.size()*12);std::vector<glm::uvec2> ranges(mesh.vertexCount());
            for(std::size_t v=0;v<adjacency.size();++v){ranges[v]={uint32_t(data.size()),uint32_t(adjacency[v].size())};for(const auto& f:adjacency[v])data.emplace_back(glm::vec3(f),0);}
            for(std::size_t t=0;t<order.size();++t)for(int c=0;c<3;++c){const auto v=indices[order[t]*3+c];data[(t*3+c)*4]=glm::vec4(float(v),glm::vec2(ranges[v]),mesh.gpuFrame()?1.f:0.f);}
            std::vector<std::vector<uint32_t>> levels;e.jobs.clear();
            std::function<void(uint32_t,std::size_t)> visit=[&](uint32_t n,std::size_t depth){if(levels.size()<=depth)levels.resize(depth+1);levels[depth].push_back(n);if(nodes[n*2+1].w<0){visit(uint32_t(nodes[n*2].w),depth+1);visit(uint32_t(-nodes[n*2+1].w-1),depth+1);}};visit(0,0);
            for(auto it=levels.rbegin();it!=levels.rend();++it){e.jobs.emplace_back(uint32_t(data.size()),uint32_t(it->size()));for(auto n:*it)data.emplace_back(float(n),0,0,0);}
            if(e.topology)gl::DeleteBuffers(1,&e.topology);gl::GenBuffers(1,&e.topology);gl::BindBuffer(0x90D2,e.topology);gl::BufferData(0x90D2,std::ptrdiff_t(data.size()*sizeof(glm::vec4)),data.data(),gl::StaticDraw);e.mesh=&mesh;e.revision=mesh.gpuTopologyRevision();
        }
        geometry_.use();GpuCompute::bind(0,e.topology);GpuCompute::bind(1,mesh.gpuPositions());GpuCompute::bind(2,tree);GpuCompute::bind(3,triangles);GpuCompute::bind(4,mesh.gpuFrame()?mesh.gpuFrame():mesh.gpuPositions());
        geometry_.config({first,uint32_t(order.size()*3),0,0});GpuCompute::dispatch(uint32_t((order.size()*3+63)/64));GpuCompute::barrier();
        for(const auto job:e.jobs){geometry_.config({uint32_t(root),job.y,job.x,1});GpuCompute::dispatch((job.y+63)/64);GpuCompute::barrier();}e.pose=mesh.geometryRevision();e.epoch=epoch;
    }
    void emitters(const std::filesystem::path& path,uint32_t offset,uint32_t count,GLuint triangles,GLuint instances,GLuint texels){
        if(!count)return;GpuCompute::State state;if(!emitter_.program())emitter_.source(GpuCompute::read(path/"RayTracing/Tracing/RayEmitterSampling.glsl"));
        auto bytes=std::size_t((count+255)/256+1)*sizeof(glm::vec4);if(!emitterScratch_)gl::GenBuffers(1,&emitterScratch_);if(bytes>scratchBytes_){gl::BindBuffer(0x90D2,emitterScratch_);gl::BufferData(0x90D2,std::ptrdiff_t(bytes),nullptr,0x88E8);scratchBytes_=bytes;}
        emitter_.use();GpuCompute::bind(0,triangles);GpuCompute::bind(1,instances);GpuCompute::bind(2,texels);GpuCompute::bind(3,emitterScratch_);
        for(uint32_t phase=0;phase<3;++phase){emitter_.config({offset,count,phase,0});GpuCompute::dispatch(phase==1?1:(count+255)/256);GpuCompute::barrier();}
    }
};
}
