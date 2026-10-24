#pragma once
#include <algorithm>
#include <cstddef>
#include <span>
#include <stdexcept>
#include <utility>

namespace engine {
// Material records encode addresses as floats: keep integers exactly representable.
struct RayTextureBudget {
    static constexpr std::size_t addressLimit=1u<<24;
    static bool compactTextures(std::size_t cached,std::size_t active,std::size_t sampled,std::size_t pending,bool direct){
        return cached>std::max(std::size_t(128),active*4)||(direct&&sampled+pending>1024);
    }
    static std::size_t packedSize(int width,int height,int maximum) {
        while(width>maximum||height>maximum){width=std::max(1,width/2);height=std::max(1,height/2);}
        std::size_t count=0;
        for(;;){count+=1+(std::size_t(width)*height+3)/4;if(width==1&&height==1)return count;width=std::max(1,width/2);height=std::max(1,height/2);}
    }
    static int maximumSize(std::span<const std::pair<int,int>> dimensions,std::size_t available) {
        for(int maximum=1024;maximum>=1;maximum/=2) {
            std::size_t remaining=available;bool fits=true;
            for(auto [width,height]:dimensions){const auto count=packedSize(width,height,maximum);if(count>remaining){fits=false;break;}remaining-=count;}
            if(fits)return maximum;
        }
        throw std::runtime_error("Active ray texture headers exceed the available table budget");
    }
};
} // namespace engine