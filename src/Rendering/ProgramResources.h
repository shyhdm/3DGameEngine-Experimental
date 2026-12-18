#pragma once
#include <atomic>
#include <set>
#include <algorithm>
#include "Rendering/SurfaceCompiler.h"
#include <future>
#include <map>
#include <set>

namespace engine {
// One owner per render context. Program objects carry mutable uniform state, so
// only binaries are shared. A warmed program is consumed by exactly one Shader.
class ProgramResources final {
    using Job=std::packaged_task<GLuint()>;
    using Key=std::string;
    SurfaceBinaryCache cache_;
    GLFWwindow* owner_=glfwGetCurrentContext();
    HDC dc_=wglGetCurrentDC();
    HGLRC workerContext_=nullptr;
    std::thread worker_;
    std::mutex lock_;
    std::condition_variable cv_;
    std::deque<Job> work_;
    std::map<Key,std::future<GLuint>> warm_;
    std::vector<Key> used_;
    std::filesystem::path history_;
    bool stopping_=false,async_=false;
    inline static thread_local ProgramResources* active_=nullptr;
    void run(std::promise<bool> connected){
        const bool ready=wglMakeCurrent(dc_,workerContext_)!=0;
        connected.set_value(ready);
        if(!ready)return;
        for(;;){
            Job next;
            {
                std::unique_lock guard(lock_);
                cv_.wait(guard,[&]{return stopping_||!work_.empty();});
                if(stopping_)break;
                next=std::move(work_.front());work_.pop_front();
            }
            next();
        }
        wglMakeCurrent(nullptr,nullptr);
    }
    std::future<GLuint> submit(Job job,bool immediate){
        auto result=job.get_future();
        if(!async_){job();return result;}
        {
            std::lock_guard guard(lock_);
            if(immediate)work_.push_front(std::move(job));
            else work_.push_back(std::move(job));
        }
        cv_.notify_one();
        return result;
    }
    void prewarm(){
        if(cache_.directory_.empty()||!async_)return;
        history_=cache_.directory_/"programs.txt";
        std::ifstream in(history_);
        for(Key key;warm_.size()<64&&in>>key;){
            if(key.size()!=64||key.find_first_not_of("0123456789abcdefABCDEF")!=Key::npos||warm_.contains(key))continue;
            warm_.emplace(key,submit(Job([this,key]{
                auto id=cache_.restore(cache_.directory_/(key+".glbin"),key);
                if(id)glFinish();
                return id;
            }),false));
        }
    }
public:
    unsigned warmed=0,drawVariants=0;
    double drawWarmupMs=0;
    ProgramResources(){
        try{
            cache_.init();
            using Create=HGLRC(WINAPI*)(HDC,HGLRC,const int*);
            auto create=reinterpret_cast<Create>(glfwGetProcAddress("wglCreateContextAttribsARB"));
            if(dc_&&create){
                const int attrs[]={0x2091,glfwGetWindowAttrib(owner_,GLFW_CONTEXT_VERSION_MAJOR),
                    0x2092,glfwGetWindowAttrib(owner_,GLFW_CONTEXT_VERSION_MINOR),0x9126,1,0};
                workerContext_=create(dc_,wglGetCurrentContext(),attrs);
                if(workerContext_){
                    std::promise<bool> ready;auto connected=ready.get_future();
                    worker_=std::thread(&ProgramResources::run,this,std::move(ready));
                    async_=connected.get();
                }
            }
            prewarm();
        }catch(...){/* Direct compilation remains available. */}
        active_=this;
    }
    ~ProgramResources(){
        active_=nullptr;
        {std::lock_guard guard(lock_);stopping_=true;work_.clear();}
        cv_.notify_one();
        if(worker_.joinable())worker_.join();
        for(auto& [key,ticket]:warm_)try{if(auto p=ticket.get())gl::DeleteProgram(p);}catch(...){}
        if(workerContext_)wglDeleteContext(workerContext_);
        if(!history_.empty()&&!used_.empty())try{
            std::ofstream file(history_);
            for(const auto& key:used_)file<<key<<'\n';
        }catch(...){}
    }
    static ProgramResources* current(){
        return active_&&active_->owner_==glfwGetCurrentContext()?active_:nullptr;
    }
    unsigned hits()const{return cache_.hits.load()+warmed;}
    unsigned compiled()const{return cache_.compiled.load();}
    unsigned saved()const{return cache_.saved.load();}
    bool asynchronous()const{return async_;}
    // Only block for a program when a consumer requires its final, linked
    // uniforms. Never expose an in-progress link or share mutable bindings.
    template<class Build>
    static std::future<GLuint> enqueue(const std::string& vs,const std::string& fs,Build build){
        auto* self=current();
        if(!self){
            std::promise<GLuint> ready;ready.set_value(build(SurfaceBinaryCache::Parameter{},0));return ready.get_future();
        }
        Key key;
        try{if(!self->cache_.directory_.empty())key=self->cache_.fingerprint(vs,fs);}catch(...){}
        if(!key.empty()){
            if(self->used_.size()<64&&std::find(self->used_.begin(),self->used_.end(),key)==self->used_.end())self->used_.push_back(key);
            if(auto item=self->warm_.extract(key);item){
                // Avoid waiting on an earlier low-priority job from the worker itself.
                auto ticket=std::move(item.mapped());
                try{
                    if(auto id=ticket.get()){
                        ++self->warmed;
                        std::promise<GLuint> ready;ready.set_value(id);return ready.get_future();
                    }
                }catch(...){}
            }
        }
        return self->submit(Job([self,build=std::move(build),key]{
            auto& cache=self->cache_;
            std::filesystem::path file;
            if(!key.empty())try{
                file=cache.directory_/(key+".glbin");
                if(auto id=cache.restore(file,key)){
                    ++cache.hits;if(self->async_)glFinish();return id;
                }
            }catch(...){file.clear();}
            auto id=build(file.empty()?nullptr:cache.parameter_,SurfaceBinaryCache::binaryHint);
            ++cache.compiled;
            if(!file.empty())try{
                GLenum format=0;auto bytes=cache.extract(id,format);
                if(!bytes.empty()&&cache.persist(bytes,format,file,key))++cache.saved;
            }catch(...){}
            if(self->async_)glFinish();
            return id;
        }),true);
    }
    static GLuint compute(const std::string& source){
        return enqueue("compute",source,[source](auto parameter,GLenum hint){
            GLuint shader=gl::CreateShader(0x91B9),program=0;
            try{
                const char* code=source.c_str();
                gl::ShaderSource(shader,1,&code,nullptr);gl::CompileShader(shader);
                GLint ok=0;gl::GetShaderiv(shader,gl::CompileStatus,&ok);
                if(!ok){char log[4096]{};gl::GetShaderInfoLog(shader,4096,nullptr,log);throw std::runtime_error(log);}
                program=gl::CreateProgram();
                if(parameter)parameter(program,hint,GL_TRUE);
                gl::AttachShader(program,shader);gl::LinkProgram(program);gl::GetProgramiv(program,gl::LinkStatus,&ok);
                if(!ok){char log[4096]{};gl::GetProgramInfoLog(program,4096,nullptr,log);throw std::runtime_error(log);}
                gl::DeleteShader(shader);return program;
            }catch(...){gl::DeleteShader(shader);if(program)gl::DeleteProgram(program);throw;}
        }).get();
    }
};
}
