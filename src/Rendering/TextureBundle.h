#pragma once
#include <nlohmann/json.hpp>
#include <filesystem>
#include <fstream>
#include <map>
#include <array>
#include <algorithm>
#include <vector>
#include <cstdint>
#include <stdexcept>

namespace engine {
// .tex v1 is a ZIP64-capable, uncompressed collection of encoded images.
// Read the central directory; do not extract paths or load the entire bundle.
class TextureBundle {
    struct Entry {std::uint64_t offset=0,size=0;std::uint32_t crc=0;};
    std::filesystem::path file_;std::map<std::string,Entry> entries_;
    static std::uint64_t number(const unsigned char* p,int n){std::uint64_t v=0;for(int i=0;i<n;++i)v|=std::uint64_t(p[i])<<(8*i);return v;}
    static void require(bool b){if(!b)throw std::runtime_error("Invalid or unsupported .tex bundle");}
    static void read(std::ifstream& f,void* p,std::size_t n){require(bool(f.read(static_cast<char*>(p),n)));}
public:
    explicit TextureBundle(const std::filesystem::path& path):file_(path){
        std::ifstream f(path,std::ios::binary);require(bool(f));f.seekg(0,std::ios::end);const auto size=std::uint64_t(f.tellg());require(size>=22);
        const auto tailSize=std::size_t(std::min<std::uint64_t>(size,65557));std::vector<unsigned char> tail(tailSize);f.seekg(size-tailSize);read(f,tail.data(),tail.size());
        std::size_t pos=tail.size()-22;while(number(tail.data()+pos,4)!=0x06054b50){require(pos>0);--pos;}
        const auto* end=tail.data()+pos;require(number(end+4,4)==0&&pos+22+number(end+20,2)==tail.size());
        auto count=number(end+10,2),directory=number(end+16,4);
        if(count==65535||directory==0xffffffff){
            const auto absolute=size-tailSize+pos;require(absolute>=20);unsigned char locator[20],record[56];f.seekg(absolute-20);read(f,locator,20);require(number(locator,4)==0x07064b50);f.seekg(number(locator+8,8));read(f,record,56);require(number(record,4)==0x06064b50);count=number(record+32,8);directory=number(record+48,8);
        }
        require(count>0&&count<=256&&directory<size);f.seekg(directory);
        for(std::size_t i=0;i<count;++i){unsigned char header[46];read(f,header,46);require(number(header,4)==0x02014b50&&number(header+10,2)==0&&(number(header+8,2)&9)==0);
            auto length=number(header+28,2),extraSize=number(header+30,2),comment=number(header+32,2);require(length>0&&length<1024);std::string name(length,'\0');read(f,name.data(),length);std::vector<unsigned char> extra(extraSize);read(f,extra.data(),extra.size());f.seekg(comment,std::ios::cur);
            Entry e{number(header+42,4),number(header+24,4),std::uint32_t(number(header+16,4))};auto compressed=number(header+20,4);
            for(std::size_t x=0;x+4<=extra.size();){const auto type=number(extra.data()+x,2),n=number(extra.data()+x+2,2);x+=4;require(n<=extra.size()-x);if(type==1){std::size_t at=x;const auto get=[&](){require(at+8<=x+n);auto v=number(extra.data()+at,8);at+=8;return v;};if(e.size==0xffffffff)e.size=get();if(compressed==0xffffffff)compressed=get();if(e.offset==0xffffffff)e.offset=get();}x+=n;}
            require(e.size==compressed&&e.size<=512ull*1024*1024&&e.offset<size&&name.find("..") == std::string::npos&&name.front()!='/'&&name.find('\\')==std::string::npos);require(entries_.emplace(name,e).second);
        }
    }
    bool contains(const std::string& name)const{return entries_.contains(name);}
    std::vector<unsigned char> bytes(const std::string& name)const{
        const auto e=entries_.at(name);std::ifstream f(file_,std::ios::binary);f.seekg(e.offset);unsigned char h[30];read(f,h,30);require(number(h,4)==0x04034b50&&number(h+8,2)==0);f.seekg(number(h+26,2)+number(h+28,2),std::ios::cur);std::vector<unsigned char> result(std::size_t(e.size));read(f,result.data(),result.size());
        static const auto table=[] {std::array<std::uint32_t,256> t{};for(std::uint32_t i=0;i<256;++i){auto c=i;for(int k=0;k<8;++k)c=(c>>1)^((c&1)?0xedb88320u:0);t[i]=c;}return t;}();
        std::uint32_t crc=~0u;for(auto b:result)crc=table[(crc^b)&255]^(crc>>8);require((~crc)==e.crc);return result;
    }
    nlohmann::json manifest()const{auto b=bytes("manifest.json");require(b.size()<1024*1024);auto j=nlohmann::json::parse(b);require(j.at("format")=="texture-bundle"&&j.at("version")==1&&j.at("assets").size()==1);return j;}
};
}
