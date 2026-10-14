#pragma once
#include <glm/glm.hpp>
#include <array>
#include <vector>
#include <algorithm>
#include <limits>
namespace engine {
class BoxSelection final {
public:

    static bool intersects(const glm::mat4& vp,glm::vec3 low,glm::vec3 high,glm::vec2 size,glm::vec2 selectionLow,glm::vec2 selectionHigh) {
        std::array<glm::vec4,8> corners;
        for(int i=0;i<8;++i)corners[i]=vp*glm::vec4((i&1)?high.x:low.x,(i&2)?high.y:low.y,(i&4)?high.z:low.z,1);
        constexpr int faces[6][4]={{0,1,3,2},{4,6,7,5},{0,4,5,1},{2,3,7,6},{0,2,6,4},{1,5,7,3}};
        glm::vec2 screenLow(std::numeric_limits<float>::max()),screenHigh(-std::numeric_limits<float>::max());bool visible=false;
        const auto plane=[](glm::vec4 p,int axis){switch(axis){case 0:return p.w+p.x;case 1:return p.w-p.x;case 2:return p.w+p.y;case 3:return p.w-p.y;case 4:return p.w+p.z;default:return p.w-p.z;}};
        for(const auto& face:faces) {
            std::vector<glm::vec4> polygon;for(int i:face)polygon.push_back(corners[i]);
            for(int axis=0;axis<6&&!polygon.empty();++axis) {
                std::vector<glm::vec4> clipped;auto a=polygon.back();float da=plane(a,axis);
                for(auto b:polygon){float db=plane(b,axis);if((da>=0)!=(db>=0))clipped.push_back(a+(b-a)*(da/(da-db)));if(db>=0)clipped.push_back(b);a=b;da=db;}
                polygon=std::move(clipped);
            }
            for(auto p:polygon)if(p.w>1e-6f){glm::vec2 screen{(p.x/p.w*.5f+.5f)*size.x,(.5f-p.y/p.w*.5f)*size.y};screenLow=glm::min(screenLow,screen);screenHigh=glm::max(screenHigh,screen);visible=true;}
        }

        if(!visible) {
            const auto inverse=glm::inverse(vp);
            for(int i=0;i<8;++i){auto p=inverse*glm::vec4((i&1)?1.f:-1.f,(i&2)?1.f:-1.f,(i&4)?1.f:-1.f,1);if(std::abs(p.w)<1e-6f)continue;const auto v=glm::vec3(p)/p.w;
                if(v.x>=low.x&&v.x<=high.x&&v.y>=low.y&&v.y<=high.y&&v.z>=low.z&&v.z<=high.z)return true;}
        }
        return visible&&screenLow.x<=selectionHigh.x&&screenHigh.x>=selectionLow.x&&screenLow.y<=selectionHigh.y&&screenHigh.y>=selectionLow.y;
    }
};
}
