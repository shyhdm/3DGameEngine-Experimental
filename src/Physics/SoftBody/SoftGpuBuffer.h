#pragma once
#include "Rendering/Mesh.h"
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
    SoftGpuBuffer(physx::PxCudaContextManager& cuda,Mesh& mesh,std::span<const Vertex> vertices,std::span<const std::uint32_t> indices)
        :cuda_(cuda),bytes_(vertices.size()*sizeof(physx::PxVec4)) {
        try {
            driver_=LoadLibraryW(L"nvcuda.dll");if(!driver_)throw std::runtime_error("Cannot load NVIDIA CUDA driver.");
            reg_=load<Register>("cuGraphicsGLRegisterBuffer");unregister_=load<Unregister>("cuGraphicsUnregisterResource");
            map_=load<Map>("cuGraphicsMapResources");unmap_=load<Map>("cuGraphicsUnmapResources");pointer_=load<Pointer>("cuGraphicsResourceGetMappedPointer_v2");
            std::vector<physx::PxVec4> positions;positions.reserve(vertices.size());
            for(const auto& v:vertices)positions.emplace_back(v.position.x,v.position.y,v.position.z,0.f);
            create(0,positions.data(),bytes_,0x8814);
            std::vector<std::vector<std::array<std::uint32_t,3>>> faces(vertices.size());
            for(std::size_t i=0;i<indices.size();i+=3)for(int j=0;j<3;++j)faces[indices[i+j]].push_back({indices[i],indices[i+1],indices[i+2]});
            std::vector<std::uint32_t> ranges,adjacency;ranges.reserve(vertices.size()*2);
            for(const auto& list:faces){ranges.push_back(static_cast<std::uint32_t>(adjacency.size()));ranges.push_back(static_cast<std::uint32_t>(list.size()));for(const auto& face:list)adjacency.insert(adjacency.end(),face.begin(),face.end());}
            create(1,ranges.data(),ranges.size()*sizeof(std::uint32_t),0x823C);create(2,adjacency.data(),adjacency.size()*sizeof(std::uint32_t),0x8236);
            {physx::PxScopedCudaLock lock(cuda_);check(reg_(&resource_,buffers_[0],2),"Cannot share soft-body OpenGL buffer with PhysX CUDA device.");}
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
    }
private:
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
        glDeleteTextures(3,textures_.data());gl::DeleteBuffers(3,buffers_);if(driver_)FreeLibrary(driver_);
    }
};
}
