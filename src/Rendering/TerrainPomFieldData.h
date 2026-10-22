#pragma once
#include "Scene/TerrainData.h"
#include <span>
#include <limits>
#include <cstring>
namespace engine {
// CPU-only world index, independent of raster texture-array page allocation.
class TerrainPomFieldData final {
public:
    struct Leaf {int x,z,span;std::shared_ptr<const TerrainData> data;glm::vec4 edges{1};};
    std::vector<glm::vec4> nodes;std::vector<float> heights;glm::vec4 bounds{0};
    std::uint64_t revision=0;
    std::vector<glm::vec4> packed()const {
        static_assert(sizeof(glm::vec4)==4*sizeof(float));
        auto result=nodes;result.resize(nodes.size()+(heights.size()+3)/4,glm::vec4(0));
        if(!heights.empty())std::memcpy(result.data()+nodes.size(),heights.data(),heights.size()*sizeof(float));
        return result;
    }
    bool update(std::span<const Leaf> leaves,glm::vec2 origin,int rootSpan,float spacing,glm::vec4 clip) {
        bool same=origin==origin_&&rootSpan==rootSpan_&&spacing==spacing_&&clip==bounds&&leaves.size()==previous_.size();
        if(same)for(std::size_t i=0;i<leaves.size();++i){const auto& a=leaves[i];const auto& b=previous_[i];
            if(!a.data||a.x!=b.x||a.z!=b.z||a.span!=b.span||a.edges!=b.edges||!a.data->heights.sharesStorage(b.data->heights)){same=false;break;}}
        if(same)return false;
        if(rootSpan<=0||(rootSpan&(rootSpan-1))||!(spacing>0))throw std::invalid_argument("Invalid POM field root");
        nodes.clear();heights.clear();bounds=clip;
        nodes.emplace_back(origin.x,origin.y,rootSpan*spacing,-1);nodes.emplace_back(-1.f);
        for(const auto& leaf:leaves){
            if(!leaf.data||leaf.data->resolution!=33||leaf.span<32||(leaf.span&(leaf.span-1))||leaf.x<0||leaf.z<0||leaf.x%leaf.span||leaf.z%leaf.span||leaf.x+leaf.span>rootSpan||leaf.z+leaf.span>rootSpan)throw std::invalid_argument("Invalid POM field leaf");
            int index=0,x=0,z=0,span=rootSpan;
            while(span>leaf.span){
                const int half=span/2,q=(leaf.x>=x+half?1:0)+(leaf.z>=z+half?2:0);
                if(nodes[index*2].w>=0)throw std::logic_error("Overlapping POM leaves");
                int next=int(nodes[index*2+1][q]);
                if(next<0){next=int(nodes.size()/2);const auto parent=nodes[index*2];const float width=parent.z*.5f;
                    nodes.emplace_back(parent.x+(q%2)*width,parent.y+(q/2)*width,width,-1);nodes.emplace_back(-1.f);nodes[index*2+1][q]=float(next);}
                if(q%2)x+=half;if(q/2)z+=half;span=half;index=next;
            }
            if(nodes[index*2].w>=0||nodes[index*2+1]!=glm::vec4(-1.f))throw std::logic_error("Overlapping POM leaves");
            if(heights.size()+1089>16777216)throw std::length_error("POM field offset exceeds exact float range");
            nodes[index*2].w=float(heights.size());
            const auto& data=*leaf.data;
            const auto edgeHeight=[&](int coordinate,int step,bool alongX,int fixed){
                const int low=coordinate/step*step,high=std::min(low+step,32);const float t=high>low?float(coordinate-low)/(high-low):0;
                return glm::mix(data.heights[data.index(alongX?low:fixed,alongX?fixed:low)],data.heights[data.index(alongX?high:fixed,alongX?fixed:high)],t);
            };
            for(int j=0;j<=32;++j)for(int i=0;i<=32;++i){float value=data.heights[data.index(i,j)];
                if(i==0&&leaf.edges.x>1)value=edgeHeight(j,int(leaf.edges.x),false,0);
                if(i==32&&leaf.edges.y>1)value=edgeHeight(j,int(leaf.edges.y),false,32);
                if(j==0&&leaf.edges.z>1)value=edgeHeight(i,int(leaf.edges.z),true,0);
                if(j==32&&leaf.edges.w>1)value=edgeHeight(i,int(leaf.edges.w),true,32);
                heights.push_back(value);
            }
        }
        previous_.assign(leaves.begin(),leaves.end());origin_=origin;rootSpan_=rootSpan;spacing_=spacing;++revision;return true;
    }
private:
    std::vector<Leaf> previous_;glm::vec2 origin_{0};int rootSpan_=0;float spacing_=0;
};
}
