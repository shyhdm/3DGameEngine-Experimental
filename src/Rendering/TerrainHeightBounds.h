#pragma once
#include <algorithm>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <vector>
namespace engine {
struct TerrainHeightBounds {
    struct Level {int size;std::vector<std::uint16_t> pixels;};
    std::vector<Level> levels;
    static TerrainHeightBounds build(std::span<const std::uint16_t> aoHeight,int size) {
        if(size<1||(size&(size-1))||aoHeight.size()!=std::size_t(size)*size*2)throw std::invalid_argument("Invalid terrain height bounds source");
        TerrainHeightBounds result;const int n=std::min(size,256),block=size/n;
        Level base{n,std::vector<std::uint16_t>(std::size_t(n)*n*2)};
        for(int y=0;y<n;++y)for(int x=0;x<n;++x){
            std::uint16_t lo=65535,hi=0;
            for(int j=0;j<block;++j)for(int i=0;i<block;++i){auto h=aoHeight[(std::size_t(y*block+j)*size+x*block+i)*2+1];lo=std::min(lo,h);hi=std::max(hi,h);}
            auto k=(std::size_t(y)*n+x)*2;base.pixels[k]=lo;base.pixels[k+1]=hi;
        }
        result.levels.push_back(std::move(base));
        for(int width=n/2;width; width/=2){
            const auto& previous=result.levels.back();Level next{width,std::vector<std::uint16_t>(std::size_t(width)*width*2)};
            for(int y=0;y<width;++y)for(int x=0;x<width;++x){auto k=(std::size_t(y)*width+x)*2;next.pixels[k]=65535;
                for(int j=0;j<2;++j)for(int i=0;i<2;++i){auto q=(std::size_t(y*2+j)*previous.size+x*2+i)*2;next.pixels[k]=std::min(next.pixels[k],previous.pixels[q]);next.pixels[k+1]=std::max(next.pixels[k+1],previous.pixels[q+1]);}}
            result.levels.push_back(std::move(next));
        }
        return result;
    }
};
}
