#pragma once
#include "Rendering/Mesh.h"
#include "Rendering/GpuCompute.h"
#include "Rendering/Effects/JellyGpuFrame.h"
#include "Physics/SoftBody/ImportedSoftMesh.h"
#include <cudamanager/PxCudaContext.h>
#include <cudamanager/PxCudaContextManager.h>
#include <array>
#include <span>
#include <chrono>

namespace engine {
// Port of Opengl_Physx's CUDA/OpenGL position and adjacency buffers. No host
// staging occurs during simulation/render synchronization, including merged draws.
class SoftGpuBuffer final {
public:
    struct Region {physx::PxVec4* source;std::size_t offset,bytes;};
    struct Update {SoftGpuBuffer* buffer;std::vector<Region> regions;};
    struct Counters {std::uint64_t maps=0,copies=0,deviceBytes=0;};
    static std::uint64_t liveBuffers(){return live_;}
    static Counters counters(){return counters_;}
    static void resetCounters(){counters_={};}
    struct FrameTiming {double uploadMs=0,syncMs=0;};
    static void resetFrameTiming() noexcept {frameTiming_={};}
    static FrameTiming frameTiming() noexcept {return frameTiming_;}
    // CPU wall time only. Nested batch/individual paths must not count twice.
    class SyncScope final {
    public:
        explicit SyncScope(bool active=true) noexcept :active_(active) {
            if(active_){outer_=syncDepth_++==0;if(outer_)start_=std::chrono::steady_clock::now();}
        }
        ~SyncScope(){if(active_){--syncDepth_;if(outer_)frameTiming_.syncMs+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start_).count();}}
        SyncScope(const SyncScope&)=delete;SyncScope& operator=(const SyncScope&)=delete;
    private:
        bool active_=false,outer_=false;std::chrono::steady_clock::time_point start_{};
    };
    SoftGpuBuffer(physx::PxCudaContextManager& cuda,Mesh& mesh,std::span<const Vertex> vertices,std::span<const std::uint32_t> indices,std::span<const SoftVertexBinding> bindings={},std::size_t collisionCount=0,unsigned clothSide=0)
        :cuda_(cuda),bytes_(vertices.size()*sizeof(physx::PxVec4)) {
        try {
            driver_=LoadLibraryW(L"nvcuda.dll");if(!driver_)throw std::runtime_error("Cannot load NVIDIA CUDA driver.");
            reg_=load<Register>("cuGraphicsGLRegisterBuffer");unregister_=load<Unregister>("cuGraphicsUnregisterResource");
            map_=load<Map>("cuGraphicsMapResources");unmap_=load<Map>("cuGraphicsUnmapResources");pointer_=load<Pointer>("cuGraphicsResourceGetMappedPointer_v2");
            std::vector<physx::PxVec4> positions;positions.reserve(vertices.size());
            for(const auto& v:vertices)positions.emplace_back(v.position.x,v.position.y,v.position.z,0.f);
            if(!bindings.empty()&&vertices.size()==JellyGpuFrame::count){
                gel_=std::make_unique<JellyGpuFrame>();
                positions.resize(positions.size()+JellyGpuFrame::extra,physx::PxVec4(0.f));
            }
            create(0,positions.data(),positions.size()*sizeof(physx::PxVec4),0x8814);
            std::vector<std::vector<std::array<std::uint32_t,3>>> faces(vertices.size());
            for(std::size_t i=0;i<indices.size();i+=3)for(int j=0;j<3;++j)faces[indices[i+j]].push_back({indices[i],indices[i+1],indices[i+2]});
            std::vector<std::uint32_t> ranges,adjacency;ranges.reserve(vertices.size()*2);
            for(const auto& list:faces){ranges.push_back(static_cast<std::uint32_t>(adjacency.size()));ranges.push_back(static_cast<std::uint32_t>(list.size()));for(const auto& face:list)adjacency.insert(adjacency.end(),face.begin(),face.end());}
            create(1,ranges.data(),ranges.size()*sizeof(std::uint32_t),0x823C);create(2,adjacency.data(),adjacency.size()*sizeof(std::uint32_t),0x8236);
            if(clothSide){
                if(clothSide<2||collisionCount!=clothSide*clothSide||!GpuCompute::supported())
                    throw std::runtime_error("Invalid cloth grid");
                GLint old=0;glGetIntegerv(gl::ArrayBufferBinding,&old);
                gl::GenBuffers(1,&collisionBuffer_);
                gl::BindBuffer(gl::ArrayBuffer,collisionBuffer_);
                gl::BufferData(gl::ArrayBuffer,collisionCount*sizeof(physx::PxVec4),nullptr,gl::StaticDraw);
                gl::BindBuffer(gl::ArrayBuffer,old);
                vertexCount_=vertices.size();
                gridWidth_=static_cast<unsigned>(std::sqrt(double(vertexCount_)));
                clothWidth_=clothSide;
                // Separable quadratic B-spline. Keep the outer UV boundary interpolating.
                embedding_=std::make_unique<GpuCompute>();embedding_->source(R"GLSL(#version 430
layout(local_size_x=128) in;
layout(std430,binding=0) readonly buffer Collision { vec4 p[]; };
layout(std430,binding=2) writeonly buffer Render { vec4 result[]; };
uniform uvec4 gpuConfig;
vec3 basis(float t,int center,int last){
    if(center==0)return vec3(0.,1.-t,t);
    if(center==last)return vec3(-t,1.+t,0.);
    return vec3(.5*(.5-t)*(.5-t),.75-t*t,.5*(.5+t)*(.5+t));
}
void main(){
    uint i=gl_GlobalInvocationID.x;
    if(i>=gpuConfig.x)return;
    uint side=gpuConfig.y;
    int last=int(gpuConfig.z)-1;
    vec2 uv=vec2(i%side,i/side)*float(last)/float(side-1u);
    ivec2 c=ivec2(floor(uv+.5));
    vec2 t=uv-vec2(c);
    vec3 u=basis(t.x,c.x,last),v=basis(t.y,c.y,last);
    vec3 sum=vec3(0.);
    for(int y=0;y<3;++y)for(int x=0;x<3;++x){
        ivec2 q=clamp(c+ivec2(x,y)-ivec2(1),ivec2(0),ivec2(last));
        sum+=p[q.y*(last+1)+q.x].xyz*u[x]*v[y];
    }
    result[i]=vec4(sum,0.);
}
)GLSL");
            }else if(!bindings.empty()) {
                if(bindings.size()!=vertices.size()||!collisionCount||!GpuCompute::supported())throw std::runtime_error("Imported soft bodies require GPU compute.");
                const auto make=[&](GLuint& id,const void* data,std::size_t size){GLint old=0;glGetIntegerv(gl::ArrayBufferBinding,&old);gl::GenBuffers(1,&id);gl::BindBuffer(gl::ArrayBuffer,id);gl::BufferData(gl::ArrayBuffer,static_cast<std::ptrdiff_t>(size),data,gl::StaticDraw);gl::BindBuffer(gl::ArrayBuffer,old);};
                make(collisionBuffer_,nullptr,collisionCount*sizeof(physx::PxVec4));make(bindingBuffer_,bindings.data(),bindings.size_bytes());vertexCount_=vertices.size();
                std::vector<glm::vec4> frames;for(const auto& v:vertices){frames.emplace_back(v.normal,0);frames.push_back(v.tangent);}
                make(frameBuffer_,frames.data(),frames.size()*sizeof(glm::vec4));mesh.setGpuFrame(frameBuffer_);
                embedding_=std::make_unique<GpuCompute>();embedding_->source(R"GLSL(#version 430
layout(local_size_x=128) in;
layout(std430,binding=0) readonly buffer Collision { vec4 p[]; };
struct Binding {uvec4 ids;vec4 weights;vec4 normal;vec4 tangent;};
layout(std430,binding=1) readonly buffer Bindings { Binding b[]; };
layout(std430,binding=2) writeonly buffer Render { vec4 result[]; };
layout(std430,binding=3) writeonly buffer Frames { vec4 frames[]; };
uniform uvec4 gpuConfig;
void main(){uint i=gl_GlobalInvocationID.x;if(i>=gpuConfig.x)return;Binding v=b[i];result[i]=vec4((p[v.ids.x]*v.weights.x+p[v.ids.y]*v.weights.y+p[v.ids.z]*v.weights.z+p[v.ids.w]*v.weights.w).xyz,0);
vec3 o=p[v.ids.w].xyz;mat3 basis=mat3(p[v.ids.x].xyz-o,p[v.ids.y].xyz-o,p[v.ids.z].xyz-o);
float d=determinant(basis);vec3 n=mat3(cross(basis[1],basis[2]),cross(basis[2],basis[0]),cross(basis[0],basis[1]))*v.normal.xyz;
n*=d<0.0?-1.0:1.0;frames[i*2u]=vec4(dot(n,n)>1e-30?normalize(n):vec3(0,1,0),0);
vec3 t=basis*v.tangent.xyz;frames[i*2u+1u]=vec4(dot(t,t)>1e-30?normalize(t):vec3(0),v.tangent.w*(d<0.0?-1.0:1.0));}
)GLSL");
            }
            {physx::PxScopedCudaLock lock(cuda_);check(reg_(&resource_,collisionBuffer_?collisionBuffer_:buffers_[0],2),"Cannot share soft-body OpenGL buffer with PhysX CUDA device.");}
            if(gel_)gel_->update(buffers_[0]);
            ++live_;mesh.setGpuPositions(buffers_[0],textures_);
        }catch(...){release();throw;}
    }
    ~SoftGpuBuffer(){release();}
    SoftGpuBuffer(const SoftGpuBuffer&)=delete;SoftGpuBuffer& operator=(const SoftGpuBuffer&)=delete;
    static void UpdateBatch(std::span<const Update> updates){
        if(updates.empty())return;SyncScope sync;UploadScope upload;auto& first=*updates.front().buffer;
        physx::PxScopedCudaLock lock(first.cuda_);
        std::array<void*,32> inlineResources;std::vector<void*> overflow;
        if(updates.size()>inlineResources.size())overflow.resize(updates.size());
        std::span<void*> resources=updates.size()<=inlineResources.size()?std::span(inlineResources).first(updates.size()):std::span(overflow);
        std::size_t resourceIndex=0;
        for(const auto& update:updates){if(&update.buffer->cuda_!=&first.cuda_)throw std::invalid_argument("Soft buffers must share a CUDA context.");resources[resourceIndex++]=update.buffer->resource_;}
        const auto count=static_cast<unsigned>(resources.size());check(first.map_(count,resources.data(),nullptr),"Cannot map soft-body graphics buffers.");++counters_.maps;
        try {
            for(const auto& update:updates){CUdeviceptr destination=0;std::size_t size=0;
                check(first.pointer_(&destination,&size,update.buffer->resource_),"Cannot access soft-body graphics buffer.");
                for(const auto& region:update.regions){if(!region.source||region.offset>size||region.bytes>size-region.offset)throw std::runtime_error("Invalid soft-body GPU copy region.");
                    check(first.cuda_.getCudaContext()->memcpyDtoDAsync(destination+region.offset,reinterpret_cast<CUdeviceptr>(region.source),region.bytes,nullptr),"Cannot copy soft-body vertices on GPU.");
                    ++counters_.copies;counters_.deviceBytes+=region.bytes;}
            }
        }catch(...){first.unmap_(count,resources.data(),nullptr);throw;}
        check(first.unmap_(count,resources.data(),nullptr),"Cannot release soft-body graphics buffers.");
        for(const auto& update:updates)if(update.buffer->embedding_)update.buffer->embed();
    }
private:
    unsigned gridWidth_=0,clothWidth_=0;
    GLuint collisionBuffer_=0,bindingBuffer_=0,frameBuffer_=0;std::size_t vertexCount_=0;std::unique_ptr<GpuCompute> embedding_;
    std::unique_ptr<JellyGpuFrame> gel_;
    void embed(){GpuCompute::State state;embedding_->use();embedding_->config({static_cast<unsigned>(vertexCount_),gridWidth_,clothWidth_,0});GpuCompute::bind(0,collisionBuffer_);GpuCompute::bind(1,bindingBuffer_);GpuCompute::bind(2,buffers_[0]);GpuCompute::bind(3,frameBuffer_);GpuCompute::dispatch(static_cast<unsigned>((vertexCount_+127)/128));GpuCompute::load<void(APIENTRY*)(GLbitfield)>("glMemoryBarrier")(0x2000|0x8|0x1|0x200);if(gel_)gel_->update(buffers_[0]);}
    inline static FrameTiming frameTiming_{0,0};
    inline static unsigned syncDepth_=0;
    struct UploadScope {
        std::chrono::steady_clock::time_point start=std::chrono::steady_clock::now();
        ~UploadScope(){frameTiming_.uploadMs+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();}
    };
    using Register=int(WINAPI*)(void**,unsigned,unsigned);using Unregister=int(WINAPI*)(void*);
    using Map=int(WINAPI*)(unsigned,void**,CUstream);using Pointer=int(WINAPI*)(CUdeviceptr*,std::size_t*,void*);
    physx::PxCudaContextManager& cuda_;std::size_t bytes_;
    HMODULE driver_=nullptr;void* resource_=nullptr;Register reg_=nullptr;Unregister unregister_=nullptr;Map map_=nullptr,unmap_=nullptr;Pointer pointer_=nullptr;
    GLuint buffers_[3]{};std::array<GLuint,3> textures_{};
    inline static Counters counters_{0,0,0};inline static std::uint64_t live_=0;
    template<class T>T load(const char* name){auto fn=reinterpret_cast<T>(GetProcAddress(driver_,name));if(!fn)throw std::runtime_error("CUDA graphics interop function unavailable.");return fn;}
    static void check(int code,const char* why){if(code)throw std::runtime_error(why);}
    void create(int index,const void* data,std::size_t bytes,GLenum format){
        GLint buffer=0,texture=0;glGetIntegerv(gl::ArrayBufferBinding,&buffer);glGetIntegerv(0x8C2C,&texture);
        gl::GenBuffers(1,&buffers_[index]);gl::BindBuffer(gl::ArrayBuffer,buffers_[index]);gl::BufferData(gl::ArrayBuffer,static_cast<std::ptrdiff_t>(bytes),data,gl::StaticDraw);
        glGenTextures(1,&textures_[index]);glBindTexture(0x8C2A,textures_[index]);gl::TexBuffer(0x8C2A,format,buffers_[index]);
        glBindTexture(0x8C2A,texture);gl::BindBuffer(gl::ArrayBuffer,buffer);
    }
    void release()noexcept{
        if(resource_){physx::PxScopedCudaLock lock(cuda_);unregister_(resource_);resource_=nullptr;--live_;}
        embedding_.reset();gl::DeleteBuffers(1,&collisionBuffer_);gl::DeleteBuffers(1,&bindingBuffer_);gl::DeleteBuffers(1,&frameBuffer_);glDeleteTextures(3,textures_.data());gl::DeleteBuffers(3,buffers_);if(driver_)FreeLibrary(driver_);
    }
};
}
