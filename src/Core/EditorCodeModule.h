#pragma once
#include "EditorCodeApi.h"
#include <windows.h>
#include <filesystem>
#include <stdexcept>
class EditorCodeModule {
    HMODULE module_=nullptr;
    EditorConfigureField configure_=nullptr;
    EditorDrawPanel draw_=nullptr;
    std::filesystem::path live_;
    unsigned generation_=0;
public:
    ~EditorCodeModule(){if(module_)FreeLibrary(module_);std::error_code ec;if(!live_.empty())std::filesystem::remove(live_,ec);}
    EditorCodeModule()=default;
    EditorCodeModule(const EditorCodeModule&)=delete;
    void load(const std::filesystem::path& directory){
        auto next=directory/(L"EditorCode.live-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(++generation_)+L".dll");
        HMODULE candidate=nullptr;
        try{
            std::filesystem::copy_file(directory/"EditorCode.dll",next,std::filesystem::copy_options::overwrite_existing);
            candidate=LoadLibraryW(next.c_str());
            if(!candidate)throw std::runtime_error("Cannot load EditorCode.dll: "+std::to_string(GetLastError()));
            auto abi=reinterpret_cast<EditorAbiFunction>(GetProcAddress(candidate,"EditorGetAbi"));
            auto configure=reinterpret_cast<EditorConfigureField>(GetProcAddress(candidate,"EditorConfigure"));
            auto draw=reinterpret_cast<EditorDrawPanel>(GetProcAddress(candidate,"EditorDraw"));
            if(!abi||abi()!=EditorCodeAbi||!configure||!draw)throw std::runtime_error("Editor code ABI mismatch");
            // Called only between frames, after all previous editor callbacks returned.
            auto previous=module_;auto previousPath=live_;
            live_.swap(next);module_=candidate;candidate=nullptr;configure_=configure;draw_=draw;
            if(previous)FreeLibrary(previous);
            std::error_code ec;if(!previousPath.empty())std::filesystem::remove(previousPath,ec);
        }catch(...){if(candidate)FreeLibrary(candidate);std::error_code ec;std::filesystem::remove(next,ec);throw;}
    }
    bool draw(const char* panel,void* context,EditorPanelAction action)const {return draw_&&draw_(panel,context,action);}
    void configure(EditorField* field)const {if(configure_)configure_(field);}
};
