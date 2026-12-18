#pragma once
#include "Rendering/OpenGL.h"
#include <bcrypt.h>
#include <array>
#include <filesystem>
#include <string>
#include <vector>
#include <cstring>

namespace engine {
// A single job contains source OR output, never executable commands or paths.
// A random local mapping avoids sharing arbitrary handles with the build tool.
class SurfaceCompileJob {
    static constexpr DWORD capacity=8*1024*1024;
    struct Data {
        DWORD version,pid;
        HWND window;
        DWORD vertex,fragment,length,format;
        unsigned char payload[capacity];
    };
    HANDLE mapping_=nullptr;
    Data* data_=nullptr;
    static std::wstring name(const std::wstring& token){return L"Local\\3DGameEngineGL-"+token;}
    bool map(){
        if(mapping_)data_=static_cast<Data*>(MapViewOfFile(mapping_,FILE_MAP_ALL_ACCESS,0,0,sizeof(Data)));
        return data_!=nullptr;
    }
public:
    SurfaceCompileJob()=default;
    SurfaceCompileJob(const SurfaceCompileJob&)=delete;
    ~SurfaceCompileJob(){if(data_)UnmapViewOfFile(data_);if(mapping_)CloseHandle(mapping_);}
    bool read(const std::wstring& token,HWND& window,std::string& vs,std::string& fs){
        if(token.size()!=32||token.find_first_not_of(L"0123456789abcdef")!=std::wstring::npos)return false;
        mapping_=OpenFileMappingW(FILE_MAP_ALL_ACCESS,FALSE,name(token).c_str());
        if(!map()||data_->version!=1)return false;
        window=data_->window;
        DWORD pid=0;
        if(!window||!GetWindowThreadProcessId(window,&pid)||pid!=data_->pid)return false;
        const auto v=data_->vertex,f=data_->fragment;
        if(!v||v>capacity||!f||f>capacity-v)return false;
        const auto source=reinterpret_cast<const char*>(data_->payload);
        vs.assign(source,v);fs.assign(source+v,f);return true;
    }
    bool result(GLenum format,const std::vector<unsigned char>& bytes){
        if(bytes.empty()||bytes.size()>capacity)return false;
        std::memcpy(data_->payload,bytes.data(),bytes.size());
        data_->format=format;data_->length=static_cast<DWORD>(bytes.size());return true;
    }
    DWORD execute(HWND window,const std::string& vs,const std::string& fs,GLenum& format,std::vector<unsigned char>& bytes){
        if(!window||vs.size()>capacity||fs.size()>capacity-vs.size())return 101;
        wchar_t exe[32768];
        const auto size=GetModuleFileNameW(nullptr,exe,32768);
        if(!size||size>=32768)return 102;
        const auto tool=std::filesystem::path(exe).parent_path()/L"EngineSurfaceCompiler.exe";
        if(!std::filesystem::is_regular_file(tool))return 103;
        std::array<unsigned char,16> random{};
        if(BCryptGenRandom(nullptr,random.data(),16,BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0)return 104;
        std::wstring token;
        for(auto b:random){token+=L"0123456789abcdef"[b>>4];token+=L"0123456789abcdef"[b&15];}
        mapping_=CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,sizeof(Data),name(token).c_str());
        if(GetLastError()==ERROR_ALREADY_EXISTS||!map())return 105;
        data_->version=1;data_->pid=GetCurrentProcessId();data_->window=window;
        data_->vertex=static_cast<DWORD>(vs.size());data_->fragment=static_cast<DWORD>(fs.size());
        std::memcpy(data_->payload,vs.data(),vs.size());std::memcpy(data_->payload+vs.size(),fs.data(),fs.size());
        auto args=L"\""+tool.wstring()+L"\" "+token;
        STARTUPINFOW startup{};startup.cb=sizeof(startup);
        PROCESS_INFORMATION process{};
        if(!CreateProcessW(tool.c_str(),args.data(),nullptr,nullptr,FALSE,BELOW_NORMAL_PRIORITY_CLASS,
                           nullptr,nullptr,&startup,&process))return 106;
        CloseHandle(process.hThread);
        const auto wait=WaitForSingleObject(process.hProcess,120000);
        DWORD status=107;
        if(wait==WAIT_OBJECT_0)GetExitCodeProcess(process.hProcess,&status);
        CloseHandle(process.hProcess);
        if(status)return status;
        const auto n=data_->length;
        if(!n||n>capacity)return 108;
        format=data_->format;bytes.assign(data_->payload,data_->payload+n);
        return 0;
    }
};
} // namespace engine
