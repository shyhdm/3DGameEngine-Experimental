#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <sstream>
namespace engine::ErrorText {
inline std::string utf8(const std::wstring& text) {
    if(text.empty())return {};
    const int size=WideCharToMultiByte(CP_UTF8,0,text.data(),int(text.size()),nullptr,0,nullptr,nullptr);
    std::string result(size,0);
    WideCharToMultiByte(CP_UTF8,0,text.data(),int(text.size()),result.data(),size,nullptr,nullptr);
    return result;
}
inline std::string decode(std::string_view bytes) {
    if(bytes.size()>=2&&((static_cast<unsigned char>(bytes[0])==0xff&&static_cast<unsigned char>(bytes[1])==0xfe)||(static_cast<unsigned char>(bytes[0])==0xfe&&static_cast<unsigned char>(bytes[1])==0xff))) {
        const bool little=static_cast<unsigned char>(bytes[0])==0xff;
        std::wstring text; text.reserve((bytes.size()-2)/2);
        for(std::size_t i=2;i+1<bytes.size();i+=2){const auto a=static_cast<unsigned char>(bytes[i]),b=static_cast<unsigned char>(bytes[i+1]);text.push_back(wchar_t(little?(a|(b<<8)):((a<<8)|b)));}
        if(bytes.size()%2)text.push_back(L'\ufffd');
        return utf8(text);
    }
    if(bytes.starts_with("\xef\xbb\xbf"))bytes.remove_prefix(3);
    if(bytes.empty())return {};
    if(MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,bytes.data(),int(bytes.size()),nullptr,0))return std::string(bytes);
    // Native Windows exceptions and older compiler tools may use the active code page.
    const int size=MultiByteToWideChar(CP_ACP,0,bytes.data(),int(bytes.size()),nullptr,0);
    std::wstring text(size,0);MultiByteToWideChar(CP_ACP,0,bytes.data(),int(bytes.size()),text.data(),size);
    return utf8(text);
}
inline std::string readBuildLog(const std::filesystem::path& path) {
    std::ifstream file(path,std::ios::binary);
    const std::string bytes{std::istreambuf_iterator<char>(file),{}};
    auto text=decode(bytes);
    // Show diagnostics, not the VS banner, include trace or successful build steps.
    std::istringstream lines(text);std::string line,diagnostics;
    bool cmakeBlock=false;
    while(std::getline(lines,line)) {
        if(!line.empty()&&line.back()=='\r')line.pop_back();
        const bool error=line.find("error ")!=std::string::npos||line.find("error:")!=std::string::npos||line.find("Error")!=std::string::npos||line.find("错误")!=std::string::npos;
        if(error|| (cmakeBlock&&!line.empty())){if(!diagnostics.empty())diagnostics+='\n';diagnostics+=line;}
        if(line.find("CMake Error")!=std::string::npos)cmakeBlock=true;
        else if(line.empty())cmakeBlock=false;
    }
    if(!diagnostics.empty())text=std::move(diagnostics);
    if(text.size()>18000){auto start=text.size()-18000;while(start<text.size()&&(static_cast<unsigned char>(text[start])&0xc0)==0x80)++start;text.erase(0,start);}
    return text;
}
}
