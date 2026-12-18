#pragma once
#include "Rendering/OpenGL.h"
#include "Rendering/SurfaceCompileJob.h"
#include "Rendering/RayTracing/RayPipelineCache.h"
#include <condition_variable>
#include <deque>
#include <functional>
#include <fstream>
#include <memory>
#include <mutex>
#include <thread>
#include <cstdio>
#include <utility>

namespace engine {
// Driver binaries are local accelerators. A miss, corrupt file or driver rejection
// always falls back to compiling the expanded GLSL in the shared worker context.
class SurfaceBinaryCache {
    friend class SurfaceOfflineCompiler;
    friend class ProgramResources;
    using Parameter=void(APIENTRY*)(GLuint,GLenum,GLint);
    using Read=void(APIENTRY*)(GLuint,GLsizei,GLsizei*,GLenum*,void*);
    using Load=void(APIENTRY*)(GLuint,GLenum,const void*,GLsizei);
    Parameter parameter_=nullptr;
    Read read_=nullptr;
    Load load_=nullptr;
    std::filesystem::path directory_;
    std::vector<GLint> formats_;
    std::string device_;
    static constexpr GLenum binaryHint=0x8257,binaryLength=0x8741;
    inline static std::atomic_uint64_t serial_{};
    std::string fingerprint(const std::string& vs,const std::string& fs)const{
        RayCacheFingerprint hash;hash.text("GL-surface-core33-tool-v4");hash.text(device_);
        hash.text(vs);hash.text(fs);return hash.key();
    }
    static std::string checksum(GLenum format,const std::vector<unsigned char>& data){
        RayCacheFingerprint hash;hash.number(format);hash.bytes(data);return hash.key();
    }
    HWND window_=nullptr;
    GLuint importBinary(GLenum format,const std::vector<unsigned char>& bytes)const{
        GLuint program=gl::CreateProgram();if(!program)return 0;
        load_(program,format,bytes.data(),static_cast<GLsizei>(bytes.size()));
        GLint linked=0;gl::GetProgramiv(program,gl::LinkStatus,&linked);
        if(linked)return program;
        gl::DeleteProgram(program);return 0;
    }
    GLuint restore(const std::filesystem::path& path,const std::string& key)const{
        std::ifstream input(path,std::ios::binary|std::ios::ate);
        const auto size=static_cast<std::streamoff>(input.tellg());
        if(size<=132||size>64*1024*1024)return 0;
        input.seekg(0);
        std::string savedKey(64,0),digest(64,0);GLenum format=0;
        if(!input.read(savedKey.data(),64)||savedKey!=key||!input.read(digest.data(),64)||
           !input.read(reinterpret_cast<char*>(&format),sizeof(format))||
           std::find(formats_.begin(),formats_.end(),static_cast<GLint>(format))==formats_.end())return 0;
        std::vector<unsigned char> bytes(static_cast<size_t>(size-132));
        if(!input.read(reinterpret_cast<char*>(bytes.data()),size-132)||digest!=checksum(format,bytes))return 0;
        return importBinary(format,bytes);
    }
    std::vector<unsigned char> extract(GLuint program,GLenum& format)const{
        GLint n=0;gl::GetProgramiv(program,binaryLength,&n);
        if(n<=0||n>64*1024*1024-132)return {};
        std::vector<unsigned char> bytes(n);GLsizei count=0;
        read_(program,n,&count,&format,bytes.data());
        if(count<=0||count>n)return {};
        bytes.resize(count);return bytes;
    }
    bool persist(const std::vector<unsigned char>& bytes,GLenum format,const std::filesystem::path& path,const std::string& key)const{
        const auto count=static_cast<std::streamsize>(bytes.size());
        const auto digest=checksum(format,bytes);
        std::filesystem::create_directories(directory_);
        auto temp=path;temp+=L"."+std::to_wstring(GetCurrentProcessId())+L"."+std::to_wstring(++serial_)+L".tmp";
        std::ofstream out(temp,std::ios::binary|std::ios::trunc);
        out.write(key.data(),64).write(digest.data(),64).write(reinterpret_cast<const char*>(&format),sizeof(format));
        out.write(reinterpret_cast<const char*>(bytes.data()),count);out.close();
        if(out&&MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING))return true;
        DeleteFileW(temp.c_str());return false;
    }
public:
    void deviceWindow(HWND window){window_=window;}
    void init(){
        const auto window=glfwGetCurrentContext();if(!window)return;
        const auto major=glfwGetWindowAttrib(window,GLFW_CONTEXT_VERSION_MAJOR);
        const auto minor=glfwGetWindowAttrib(window,GLFW_CONTEXT_VERSION_MINOR);
        if(major*10+minor<41&&!glfwExtensionSupported("GL_ARB_get_program_binary"))return;
        parameter_=reinterpret_cast<Parameter>(glfwGetProcAddress("glProgramParameteri"));
        read_=reinterpret_cast<Read>(glfwGetProcAddress("glGetProgramBinary"));
        load_=reinterpret_cast<Load>(glfwGetProcAddress("glProgramBinary"));
        GLint n=0;glGetIntegerv(0x87FE,&n);
        if(!parameter_||!read_||!load_||n<=0||n>1024)return;
        formats_.resize(n);glGetIntegerv(0x87FF,formats_.data());
        wchar_t base[32768];const auto length=GetEnvironmentVariableW(L"LOCALAPPDATA",base,32768);
        if(!length||length>=32768)return;
        RayCacheFingerprint hash;
        for(GLenum field:{GL_VENDOR,GL_RENDERER,GL_VERSION,0x8B8C}){
            auto text=glGetString(field);if(!text)return;
            hash.text(reinterpret_cast<const char*>(text));
        }
        for(auto f:formats_)hash.number(f);
        device_=hash.key();
        directory_=std::filesystem::path(base)/"3DGameEngine"/"GLSurfaceCache"/device_;
    }
    std::atomic_uint hits{},compiled{},saved{},external{},toolError{};
    template<class Build>
    GLuint program(unsigned mask,const std::string& vs,const std::string& fs,Build build){
        std::filesystem::path path;std::string key;
        if(!directory_.empty())try{
            key=fingerprint(vs,fs);path=directory_/(std::to_string(mask)+".glbin");
            if(auto id=restore(path,key)){++hits;return id;}
        }catch(...){path.clear();}
        // Some drivers serialize linking across every context in one process.
        // Build misses outside that lock, then import on our shared worker.
        if(!path.empty()&&window_&&!toolError.load()){
            try{
                GLenum format=0;std::vector<unsigned char> bytes;
                const DWORD status=SurfaceCompileJob{}.execute(window_,vs,fs,format,bytes);
                if(!status){
                    if(auto program=importBinary(format,bytes)){
                        ++compiled;++external;
                        try{if(persist(bytes,format,path,key))++saved;}catch(...){}
                        return program;
                    }
                    toolError=109;
                }else toolError=status;
            }catch(...){toolError=110;}
        }
        auto id=build(path.empty()?nullptr:parameter_,binaryHint);++compiled;
        if(!path.empty())try{
            GLenum format=0;auto bytes=extract(id,format);
            if(!bytes.empty()&&persist(bytes,format,path,key))++saved;
        }catch(...){}
        return id;
    }
};

// One shared WGL context per lighting generation. No extra window, scene or swap chain.
// Only the render thread installs programs and inspects uniforms. No render-thread
// wait on a compilation, except when draining the context on shutdown/replacement.
class SurfaceCompiler {
    using CreateContext=HGLRC(WINAPI*)(HDC,HGLRC,const int*);
    HDC dc_=nullptr;
    HGLRC context_=nullptr;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<unsigned> pending_;
    std::deque<std::pair<unsigned,GLuint>> ready_;
    std::set<unsigned> requested_;
    bool stop_=false;
    std::atomic_bool available_{false};
    std::thread worker_;
    using Build=std::function<GLuint(unsigned,SurfaceBinaryCache&)>;
    void run(Build build){
        if(!wglMakeCurrent(dc_,context_)){available_=false;++failures;return;}
        SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);
        for(;;){
            unsigned mask;
            {
                std::unique_lock lock(mutex_);wake_.wait(lock,[&]{return stop_||!pending_.empty();});
                if(stop_)break;
                mask=pending_.front();pending_.pop_front();
            }
            try{
                if(wglGetCurrentContext()!=context_&&!wglMakeCurrent(dc_,context_))
                    throw std::runtime_error("Shader worker lost its context");
                const auto program=build(mask,cache);
                glFinish();
                std::lock_guard lock(mutex_);ready_.emplace_back(mask,program);++completed_;
            }catch(const std::exception& e){
                ++failures;std::fprintf(stderr,"Surface %u: %s\n",mask,e.what());
            }
        }
        wglMakeCurrent(nullptr,nullptr);
    }
    std::atomic_uint completed_{};
public:
    SurfaceBinaryCache cache;
    std::atomic_uint failures{};
    explicit SurfaceCompiler(Build build){
        try{cache.init();}catch(...){}
        dc_=wglGetCurrentDC();
        const auto create=reinterpret_cast<CreateContext>(glfwGetProcAddress("wglCreateContextAttribsARB"));
        if(!dc_||!create)return;
        // WGL_CONTEXT_MAJOR/MINOR_VERSION_ARB, PROFILE_MASK_ARB, CORE_PROFILE_BIT_ARB
        const int attributes[]={0x2091,3,0x2092,3,0x9126,1,0};
        context_=create(dc_,wglGetCurrentContext(),attributes);if(!context_)return;
        cache.deviceWindow(WindowFromDC(dc_));
        available_=true;
        try{worker_=std::thread([this,b=std::move(build)]()mutable{run(std::move(b));});}
        catch(...){available_=false;wglDeleteContext(context_);context_=nullptr;}
    }
    ~SurfaceCompiler(){
        {std::lock_guard lock(mutex_);stop_=true;}
        wake_.notify_one();
        if(worker_.joinable())worker_.join();
        for(auto [mask,p]:ready_)gl::DeleteProgram(p);
        if(context_)wglDeleteContext(context_);
    }
    bool available()const{return available_;}
    size_t requested()const{return requested_.size();}
    void request(unsigned mask,bool priority){
        if(!available_)return;
        const bool fresh=requested_.insert(mask).second;
        if(!fresh&&!priority)return;
        std::lock_guard lock(mutex_);
        if(!fresh){
            const auto i=std::find(pending_.begin(),pending_.end(),mask);
            if(i==pending_.end()||i==pending_.begin())return;
            pending_.erase(i);
        }
        if(priority)pending_.push_front(mask);else pending_.push_back(mask);
        wake_.notify_one();
    }
    std::pair<unsigned,GLuint> take(){
        if(!completed_)return {};
        std::lock_guard lock(mutex_);
        const auto next=ready_.front();ready_.pop_front();--completed_;return next;
    }
};
} // namespace engine
