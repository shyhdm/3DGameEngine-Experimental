#pragma once
#include <cudamanager/PxCudaContext.h>
#include <mutex>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#ifdef _WIN32
#include <windows.h>
#endif

namespace engine {
// Called with the PhysX CUDA context locked on the simulation thread.
// A failing asynchronous API is an observation point, not proof of origin.
struct CudaDiagnostics {
    enum Kernel { Advance, Settle, Recover, Pair, Count };
    static constexpr const char* names[]={"advanceSurface","settleCloth","recoverCloth","separateSheets"};
    struct Trace {
        bool sync=false,skipPairs=false;
        unsigned launches[Count]{},completed[Count]{},skipped=0,maps=0;
        const char* last="none";
        unsigned a=0,b=0;
    };
    static Trace& trace(){static thread_local Trace t;return t;}
    static void reset(bool sync=false,bool skip=false){
        auto& t=trace();t=Trace{};t.sync=sync;t.skipPairs=skip;
    }
    inline static std::filesystem::path logPath;
    static std::string describe(unsigned code){
        std::string result=std::to_string(code);
#ifdef _WIN32
        using Lookup=int(WINAPI*)(int,const char**);
        if(auto driver=GetModuleHandleW(L"nvcuda.dll")){
            for(auto key:{"cuGetErrorName","cuGetErrorString"}){
                auto lookup=reinterpret_cast<Lookup>(GetProcAddress(driver,key));
                const char* s=nullptr;
                if(lookup&&lookup(int(code),&s)==0&&s){result+=' ';result+=s;}
            }
        }
#endif
        return result;
    }
    // Only query the driver when the SDK could not create a usable context.
    // Never create/reset a context here or overwrite the original error.
    static std::string initializationFailure(bool managerCreated){
        std::string msg=managerCreated?"PhysX GPU context invalid":"PhysX GPU context creation failed";
#ifdef _WIN32
        if(auto driver=GetModuleHandleW(L"nvcuda.dll")){
            using DeviceCount=int(WINAPI*)(int*);
            using Current=int(WINAPI*)(CUcontext*);
            auto count=reinterpret_cast<DeviceCount>(GetProcAddress(driver,"cuDeviceGetCount"));
            auto current=reinterpret_cast<Current>(GetProcAddress(driver,"cuCtxGetCurrent"));
            int devices=0;
            CUcontext handle=nullptr;
            if(count){
                const int status=count(&devices);
                msg+=" | cuDeviceGetCount="+describe(status);
                if(!status)msg+=" devices="+std::to_string(devices);
            }
            if(current){
                const int status=current(&handle);
                msg+=" | cuCtxGetCurrent="+describe(status);
                if(!status)msg+=handle?" current":" none";
            }
        }else msg+=" | nvcuda.dll not loaded";
        if(!GetModuleHandleW(L"PhysXGpu_64.dll"))msg+=" | PhysXGpu_64.dll not loaded";
#endif
        report(msg);
        return msg;
    }
    static void check(unsigned code,const char* api,unsigned count=0,const char* phase="API"){
        if(!code)return;
        auto& t=trace();
        std::string msg="CUDA "+describe(code)+" | "+api+" ("+phase+")";
        if(count)msg+=" count="+std::to_string(count);
        msg+=" | last submitted="+std::string(t.last);
        if(t.a)msg+=" vertices="+std::to_string(t.a);
        if(t.b)msg+="/"+std::to_string(t.b);
        msg+=" | pair launches="+std::to_string(t.launches[Pair]);
        msg+=t.sync?" | diagnostic sync":" | async origin unconfirmed";
        report(msg);
        throw std::runtime_error(msg);
    }
    inline static std::mutex logMutex;
    static void setLog(const std::filesystem::path& path){
        std::lock_guard guard(logMutex);
        logPath=path;
    }
    static void report(const std::string& msg){
        // Keep the first evidence even if the next frame fails again.
        std::lock_guard guard(logMutex);
        static thread_local std::string previous;
        static thread_local std::chrono::steady_clock::time_point next{};
        const auto now=std::chrono::steady_clock::now();
        if(!logPath.empty()&&(msg!=previous||now>=next)){
            std::ofstream out(logPath,std::ios::app);
            if(out){
                out<<std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::system_clock::now().time_since_epoch()).count()<<" "<<msg<<"\n";
                previous=msg;next=now+std::chrono::seconds(5);
            }
        }
    }
    template<class Context,class Function>
    static void launch(Context* ctx,Kernel k,Function kernel,void** args,unsigned a,unsigned b=0){
        auto& t=trace();
        if(t.sync)check(ctx->streamSynchronize(nullptr).value,names[k],0,"before launch, prior work");
        check(ctx->launchKernel(kernel,1,1,1,512,1,1,0,nullptr,args,nullptr,__FILE__,__LINE__).value,
              names[k],0,"cuLaunchKernel");
        t.last=names[k];t.a=a;t.b=b;++t.launches[k];
        if(t.sync){
            check(ctx->streamSynchronize(nullptr).value,names[k],0,"after launch");
            ++t.completed[k];
        }
    }
};
}
