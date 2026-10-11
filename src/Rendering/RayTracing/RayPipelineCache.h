#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#ifdef _MSC_VER
#pragma comment(lib,"bcrypt.lib")
#endif
#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>
#include <set>
#include <stdexcept>
#include <algorithm>

namespace engine {
// Content fingerprints must be stable across runs and compiler versions.
class RayCacheFingerprint {
    BCRYPT_ALG_HANDLE algorithm_=nullptr;
    BCRYPT_HASH_HANDLE hash_=nullptr;
    std::vector<unsigned char> object_;
    void release(){if(hash_)BCryptDestroyHash(hash_);if(algorithm_)BCryptCloseAlgorithmProvider(algorithm_,0);hash_=nullptr;algorithm_=nullptr;}
    static void check(NTSTATUS status){if(status<0)throw std::runtime_error("SHA-256 pipeline cache fingerprint failed");}
public:
    RayCacheFingerprint(){try{
        check(BCryptOpenAlgorithmProvider(&algorithm_,BCRYPT_SHA256_ALGORITHM,nullptr,0));
        ULONG size=0,written=0;check(BCryptGetProperty(algorithm_,BCRYPT_OBJECT_LENGTH,reinterpret_cast<PUCHAR>(&size),sizeof(size),&written,0));
        object_.resize(size);check(BCryptCreateHash(algorithm_,&hash_,object_.data(),size,nullptr,0,0));
    }catch(...){release();throw;}}
    ~RayCacheFingerprint(){release();}
    RayCacheFingerprint(const RayCacheFingerprint&)=delete;
    void bytes(std::span<const unsigned char> data){
        while(!data.empty()){ULONG count=static_cast<ULONG>(std::min<size_t>(data.size(),0xffffffffu));check(BCryptHashData(hash_,const_cast<PUCHAR>(data.data()),count,0));data=data.subspan(count);}
    }
    void number(uint64_t value){std::array<unsigned char,8> data{};for(auto& byte:data){byte=static_cast<unsigned char>(value);value>>=8;}bytes(data);}
    void text(const std::string& value){number(value.size());bytes({reinterpret_cast<const unsigned char*>(value.data()),value.size()});}
    std::array<unsigned char,32> finish(){std::array<unsigned char,32> digest{};check(BCryptFinishHash(hash_,digest.data(),static_cast<ULONG>(digest.size()),0));return digest;}
    static std::string hex(const std::array<unsigned char,32>& data){std::string result;result.reserve(64);for(auto byte:data){result+="0123456789abcdef"[byte>>4];result+="0123456789abcdef"[byte&15];}return result;}
    std::string key(){return hex(finish());}
    static std::array<unsigned char,32> digest(std::span<const unsigned char> bytes){RayCacheFingerprint hash;hash.bytes(bytes);return hash.finish();}
};

// One driver cache per shader + layout + device version. Save by replacement,
// then prune obsolete entries; never modify the file currently being read.
class RayPipelineCacheStore {
    std::filesystem::path directory_,legacyDirectory_;
    std::filesystem::file_time_type cleanupCutoff_=std::filesystem::file_time_type::clock::now();
    static constexpr std::array<unsigned char,8> Magic{'3','D','R','T','C','A','C','1'};
    static constexpr size_t HeaderSize=48;
    inline static std::atomic<uint64_t> temporarySerial_{0};
    static bool hexKey(const std::string& value){return value.size()==64&&std::all_of(value.begin(),value.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');});}
    static bool ownedName(const std::string& name){
        const std::string suffix=".pipelinecache";if(!name.ends_with(suffix))return false;
        auto dash=name.rfind('-',name.size()-suffix.size());if(dash==std::string::npos)return false;
        const auto stem=name.substr(0,dash);if(!stem.starts_with("Ray")||!std::all_of(stem.begin(),stem.end(),[](char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9');}))return false;
        return hexKey(name.substr(dash+1,name.size()-dash-1-suffix.size()));
    }
public:
    static constexpr size_t Limit=256u*1024u*1024u;
    RayPipelineCacheStore(const std::filesystem::path& root,const std::filesystem::path& shaders){
        std::error_code error;auto canonical=std::filesystem::weakly_canonical(shaders,error);if(error)canonical=std::filesystem::absolute(shaders);
        const auto scope=[&](const std::filesystem::path& location){auto utf8=location.lexically_normal().generic_u8string();std::string name(reinterpret_cast<const char*>(utf8.data()),utf8.size());std::transform(name.begin(),name.end(),name.begin(),[](unsigned char c){return c>='A'&&c<='Z'?char(c+'a'-'A'):char(c);});RayCacheFingerprint hash;hash.text(name);return root/hash.key().substr(0,32);};
        legacyDirectory_=scope(canonical);
        auto shared=canonical;
        for(auto ancestor=canonical.parent_path();!ancestor.empty();ancestor=ancestor.parent_path()){
            const auto source=ancestor/"Assets"/"Shaders";
            const auto relative=canonical.lexically_relative(ancestor);
            const bool outputCopy=!relative.empty()&&*relative.begin()=="out"&&canonical.filename()=="Shaders"&&canonical.parent_path().filename()=="Assets"&&canonical.parent_path().parent_path().filename()=="bin";
            if((canonical==source||outputCopy)&&std::filesystem::is_regular_file(ancestor/"CMakeLists.txt",error)&&std::filesystem::is_directory(source,error)){shared=source;break;}
            if(ancestor==ancestor.root_path())break;
        }
        directory_=scope(shared);
    }
    std::filesystem::path path(const std::string& stem,const std::string& version)const{
        const auto name=stem+"-"+version+".pipelinecache";if(!ownedName(name))throw std::runtime_error("Invalid ray pipeline cache name");return directory_/name;
    }
    std::vector<unsigned char> load(const std::filesystem::path& path)const{
        if(path.parent_path()!=directory_||!ownedName(path.filename().string()))return {};
        HANDLE file=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(file==INVALID_HANDLE_VALUE&&legacyDirectory_!=directory_){const auto legacy=legacyDirectory_/path.filename();file=CreateFileW(legacy.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);}
        if(file==INVALID_HANDLE_VALUE)return {};
        LARGE_INTEGER length{};if(!GetFileSizeEx(file,&length)||length.QuadPart<static_cast<LONGLONG>(HeaderSize)||length.QuadPart>static_cast<LONGLONG>(Limit+HeaderSize)){CloseHandle(file);return {};}
        std::vector<unsigned char> bytes(static_cast<size_t>(length.QuadPart));DWORD read=0;
        bool complete=ReadFile(file,bytes.data(),static_cast<DWORD>(bytes.size()),&read,nullptr)&&read==bytes.size();CloseHandle(file);
        if(!complete||!std::equal(Magic.begin(),Magic.end(),bytes.begin()))return {};
        uint64_t size=0;for(int i=7;i>=0;--i)size=(size<<8)|bytes[8+i];if(size==0||size!=bytes.size()-HeaderSize)return {};
        auto payload=std::span<const unsigned char>(bytes).subspan(HeaderSize);auto checksum=RayCacheFingerprint::digest(payload);
        if(!std::equal(checksum.begin(),checksum.end(),bytes.begin()+16))return {};
        return {payload.begin(),payload.end()};
    }
    bool save(const std::filesystem::path& path,std::span<const unsigned char> payload)const{
        if(path.parent_path()!=directory_||!ownedName(path.filename().string())||payload.empty()||payload.size()>Limit)return false;
        std::error_code error;std::filesystem::create_directories(directory_,error);if(error)return false;
        std::array<unsigned char,HeaderSize> header{};std::copy(Magic.begin(),Magic.end(),header.begin());uint64_t size=payload.size();for(int i=0;i<8;++i){header[8+i]=static_cast<unsigned char>(size);size>>=8;}
        auto checksum=RayCacheFingerprint::digest(payload);std::copy(checksum.begin(),checksum.end(),header.begin()+16);
        auto temporary=path;temporary+=L".tmp-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(++temporarySerial_);
        HANDLE file=CreateFileW(temporary.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);if(file==INVALID_HANDLE_VALUE)return false;
        DWORD written=0;bool complete=WriteFile(file,header.data(),static_cast<DWORD>(header.size()),&written,nullptr)&&written==header.size();
        if(complete)complete=WriteFile(file,payload.data(),static_cast<DWORD>(payload.size()),&written,nullptr)&&written==payload.size();
        if(complete)complete=FlushFileBuffers(file)!=0;CloseHandle(file);
        if(complete){
            complete=false;
            for(int attempt=0;attempt<8;++attempt){
                if(MoveFileExW(temporary.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){complete=true;break;}
                DWORD reason=GetLastError();if(reason!=ERROR_SHARING_VIOLATION&&reason!=ERROR_ACCESS_DENIED)break;
                Sleep(1); // Briefly yield to parallel readers or file scanners.
            }
        }
        if(!complete){DWORD reason=GetLastError();std::filesystem::remove(temporary,error);SetLastError(reason);}return complete;
    }
    void prune(const std::set<std::string>& currentNames,const std::set<std::string>& persistedNames)const{
        std::error_code error;std::filesystem::directory_iterator it(directory_,error),end;
        for(;!error&&it!=end;it.increment(error)){
            const auto entry=*it;auto name=entry.path().filename().string();
            if(!ownedName(name)||currentNames.contains(name))continue;
            const auto stem=name.substr(0,name.rfind('-'));
            auto sameStem=[&](const std::string& key){return key.substr(0,key.rfind('-'))==stem;};
            // A lazy/failed replacement must not discard its last saved cache.
            // Removed shader passes have no current name and can be discarded.
            if(std::any_of(currentNames.begin(),currentNames.end(),sameStem)&&!std::any_of(persistedNames.begin(),persistedNames.end(),sameStem))continue;
            std::error_code itemError;if(!entry.is_regular_file(itemError)||entry.is_symlink(itemError)||itemError)continue;
            auto modified=entry.last_write_time(itemError);
            // A newer/parallel renderer may have just saved another version.
            // Leave those files until a later launch, rather than fighting it.
            if(!itemError&&modified<cleanupCutoff_)std::filesystem::remove(entry.path(),itemError);
        }
    }
    void removeLegacy(const std::filesystem::path& legacy)const{
        std::error_code error;auto modified=std::filesystem::last_write_time(legacy,error);
        if(!error&&modified<cleanupCutoff_&&legacy.filename()=="3DGameEngine-Reflections.pipelinecache")std::filesystem::remove(legacy,error);
    }
};
}
