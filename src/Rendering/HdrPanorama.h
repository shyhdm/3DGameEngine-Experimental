#pragma once
#include <glm/glm.hpp>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>
#include <array>
#include <cmath>
#include <algorithm>
#include <stdexcept>
namespace engine {
// Deliberately strict Radiance RGBE reader for authored -Y/+X lat-long assets.
// Decode into temporary CPU storage before touching any live GL resources.
struct HdrPanorama {
    int width=0,height=0;std::vector<glm::vec3> pixels;
    static HdrPanorama load(const std::filesystem::path& path,bool allowExtendedRange=false){
        std::ifstream in(path,std::ios::binary);std::string line;
        const auto fail=[](){throw std::runtime_error("Invalid or truncated HDR panorama");};
        const auto readLine=[&](){if(!std::getline(in,line)||line.size()>4096)fail();if(!line.empty()&&line.back()=='\r')line.pop_back();};
        readLine();if(line!="#?RADIANCE"&&line!="#?RGBE")fail();bool format=false;int lines=0;
        do{readLine();if(++lines>64)fail();if(line=="FORMAT=32-bit_rle_rgbe")format=true;}while(!line.empty());
        if(!format)fail();readLine();HdrPanorama out;std::string y,x,extra;std::istringstream dimensions(line);
        if(!(dimensions>>y>>out.height>>x>>out.width)||dimensions>>extra||y!="-Y"||x!="+X"||out.width<8||out.width>4096||out.height<1||out.height>2048||out.width!=2*out.height)fail();
        out.pixels.resize(std::size_t(out.width)*out.height);std::vector<unsigned char> row(out.width*4);
        const auto byte=[&](){const int n=in.get();if(n==EOF)fail();return n;};
        for(int j=0;j<out.height;++j){
            const int a=byte(),b=byte(),c=byte(),d=byte();if(a!=2||b!=2||(c*256+d)!=out.width)fail();
            for(int ch=0;ch<4;++ch){int i=0;while(i<out.width){const int n=byte(),count=n>128?n-128:n;if(!count||count>out.width-i)fail();if(n>128){const int value=byte();for(int k=0;k<count;++k)row[(i+k)*4+ch]=static_cast<unsigned char>(value);}else for(int k=0;k<count;++k)row[(i+k)*4+ch]=static_cast<unsigned char>(byte());i+=count;}}
            for(int i=0;i<out.width;++i){const auto* p=row.data()+i*4;const float scale=p[3]?std::ldexp(1.f,int(p[3])-136):0.f;auto& value=out.pixels[std::size_t(j)*out.width+i];value=glm::vec3(p[0],p[1],p[2])*scale;if(!std::isfinite(value.x)||!std::isfinite(value.y)||!std::isfinite(value.z))fail();
                if(!allowExtendedRange&&glm::any(glm::greaterThan(value,glm::vec3(65504))))fail();
            }
        }
        if(in.peek()!=EOF)fail();return out;
    }
};
}
