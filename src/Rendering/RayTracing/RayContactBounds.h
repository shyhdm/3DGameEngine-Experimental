#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numeric>
#include <span>
#include <vector>

namespace engine {
struct RayContactBounds {std::array<float,3> low,high;};
// A negative result certifies separation from EVERY other instance, including
// opaque receivers. Uncertain/invalid or excessively dense input stays on the
// original contact/overlap path. Inflation covers the shader's contact probe.
inline std::vector<float> rayContactCandidates(std::span<const RayContactBounds> input,std::size_t workLimit=262144){
    std::vector<float> result(input.size(),-1.f);
    std::vector<RayContactBounds> boxes(input.begin(),input.end());
    std::array<float,3> extent{};
    for(auto& box:boxes){
        float magnitude=0.f;
        for(int a=0;a<3;++a){
            if(!std::isfinite(box.low[a])||!std::isfinite(box.high[a])||box.low[a]>box.high[a])return std::vector<float>(input.size(),1.f);
            magnitude=std::max(magnitude,std::max(std::abs(box.low[a]),std::abs(box.high[a])));
        }
        const float margin=.01f+magnitude*.0001f;
        for(int a=0;a<3;++a){box.low[a]-=margin;box.high[a]+=margin;if(!std::isfinite(box.low[a])||!std::isfinite(box.high[a]))return std::vector<float>(input.size(),1.f);extent[a]+=box.high[a]-box.low[a];}
    }
    // Sweep the axis with the smallest aggregate box width.
    const int axis=int(std::min_element(extent.begin(),extent.end())-extent.begin());
    std::vector<std::size_t> order(input.size());std::iota(order.begin(),order.end(),0);
    std::sort(order.begin(),order.end(),[&](auto a,auto b){return boxes[a].low[axis]<boxes[b].low[axis];});
    std::size_t work=0;
    for(std::size_t i=0;i<order.size();++i)for(std::size_t j=i+1;j<order.size();++j){
        const auto a=order[i],b=order[j];if(boxes[b].low[axis]>boxes[a].high[axis])break;
        if(++work>workLimit)return std::vector<float>(input.size(),1.f);
        bool overlap=true;for(int k=0;k<3;++k)overlap&=boxes[a].low[k]<=boxes[b].high[k]&&boxes[b].low[k]<=boxes[a].high[k];
        if(overlap)result[a]=result[b]=1.f;
    }
    return result;
}
}
