#pragma once
#include <glm/glm.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
#include <stdexcept>
#include <string>

namespace engine {
enum class TerrainTool { Raise,Lower,Smooth,Flatten,Paint };
struct TerrainBrush {
    TerrainTool tool=TerrainTool::Raise;
    float radius=5,strength=2,hardness=.25f,targetHeight=0;
    glm::vec3 color{.25f,.5f,.12f};
};
// Heights are relative to the top of the original ground slab, in object space.
// Published instances are immutable: history and renderer can safely share them.
struct TerrainData {
    int resolution=129;
    std::vector<float> heights;
    std::vector<glm::vec3> colors;
    explicit TerrainData(int size=129):resolution(size) {
        if(size<17||size>257)throw std::invalid_argument("Terrain resolution must be between 17 and 257.");
        heights.resize(std::size_t(size)*size);colors.resize(heights.size(),glm::vec3(1));
    }
    std::size_t index(int x,int z)const{return std::size_t(z)*resolution+x;}
    glm::vec3 position(int x,int z)const{return {float(x)/(resolution-1)-.5f,.5f+heights[index(x,z)],float(z)/(resolution-1)-.5f};}
    std::vector<glm::vec3> positions()const {
        std::vector<glm::vec3> result;result.reserve(heights.size());
        for(int z=0;z<resolution;++z)for(int x=0;x<resolution;++x)result.push_back(position(x,z));return result;
    }
    std::vector<std::uint32_t> indices()const {
        std::vector<std::uint32_t> result;result.reserve(std::size_t(resolution-1)*(resolution-1)*6);
        for(int z=0;z<resolution-1;++z)for(int x=0;x<resolution-1;++x) {
            const auto a=static_cast<std::uint32_t>(index(x,z)),b=a+1,c=a+resolution,d=c+1;
            result.insert(result.end(),{a,c,b,b,c,d});
        }
        return result;
    }
    // Interpolate the same diagonal as the rendered/collision triangles.
    float sample(float x,float z)const {
        const float fx=std::clamp(x+.5f,0.f,1.f)*(resolution-1),fz=std::clamp(z+.5f,0.f,1.f)*(resolution-1);
        const int ix=std::min(int(fx),resolution-2),iz=std::min(int(fz),resolution-2);
        const float u=fx-ix,v=fz-iz,a=heights[index(ix,iz)],b=heights[index(ix+1,iz)],c=heights[index(ix,iz+1)],d=heights[index(ix+1,iz+1)];
        return u+v<=1?a+(b-a)*u+(c-a)*v:d+(c-d)*(1-u)+(b-d)*(1-v);
    }
    TerrainData resampled(int size)const {
        TerrainData result(size);
        for(int z=0;z<size;++z)for(int x=0;x<size;++x) {
            const float u=float(x)/(size-1),v=float(z)/(size-1);
            result.heights[result.index(x,z)]=sample(u-.5f,v-.5f);
            const float fx=u*(resolution-1),fz=v*(resolution-1);const int ix=std::min(int(fx),resolution-2),iz=std::min(int(fz),resolution-2);
            result.colors[result.index(x,z)]=glm::mix(glm::mix(colors[index(ix,iz)],colors[index(ix+1,iz)],fx-ix),glm::mix(colors[index(ix,iz+1)],colors[index(ix+1,iz+1)],fx-ix),fz-iz);
        }
        return result;
    }
    bool brush(glm::vec3 center,glm::vec3 scale,const TerrainBrush& brush,float dt,bool invert=false) {
        if(!(brush.radius>0)||!std::isfinite(brush.radius)||!(dt>0)||!std::isfinite(dt)||!std::isfinite(brush.strength)||brush.strength<0||
           !std::isfinite(scale.x)||!std::isfinite(scale.y)||!std::isfinite(scale.z)||glm::any(glm::lessThanEqual(scale,glm::vec3(0))))return false;
        const auto finite=[](glm::vec3 v){return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);};
        if(!finite(center)||!finite(brush.color)||!std::isfinite(brush.hardness)||!std::isfinite(brush.targetHeight))return false;
        const float radius=brush.radius,hardness=std::clamp(brush.hardness,0.f,.99f);
        const auto bounds=[&](float c,float r){return glm::ivec2(int(std::floor(std::clamp((c-r+.5f)*(resolution-1),0.f,float(resolution-1)))),int(std::ceil(std::clamp((c+r+.5f)*(resolution-1),0.f,float(resolution-1)))));};
        const auto bx=bounds(center.x,radius/scale.x),bz=bounds(center.z,radius/scale.z);
        const auto before=brush.tool==TerrainTool::Smooth?heights:std::vector<float>{};bool changed=false;
        for(int z=bz.x;z<=bz.y;++z)for(int x=bx.x;x<=bx.y;++x) {
            const auto p=position(x,z);const float distance=glm::length(glm::vec2((p.x-center.x)*scale.x,(p.z-center.z)*scale.z))/radius;
            if(distance>=1)continue;
            const float t=std::clamp((distance-hardness)/(1-hardness),0.f,1.f),weight=1-t*t*(3-2*t);
            const auto i=index(x,z);const float old=heights[i];
            const float blend=1-std::exp(-brush.strength*weight*dt);
            if(brush.tool==TerrainTool::Paint) {
                const auto oldColor=colors[i];colors[i]=glm::mix(oldColor,invert?glm::vec3(1):glm::clamp(brush.color,glm::vec3(0),glm::vec3(1)),blend);
                changed|=colors[i]!=oldColor;continue;
            }
            if(brush.tool==TerrainTool::Smooth) {
                float sum=0;int count=0;
                for(int dz=-1;dz<=1;++dz)for(int dx=-1;dx<=1;++dx){sum+=before[index(std::clamp(x+dx,0,resolution-1),std::clamp(z+dz,0,resolution-1))];++count;}
                heights[i]=glm::mix(old,sum/count,blend);
            } else if(brush.tool==TerrainTool::Flatten)heights[i]=glm::mix(old,brush.targetHeight/scale.y,blend);
            else heights[i]+=brush.strength*weight*dt/scale.y*((brush.tool==TerrainTool::Lower)!=invert?-1.f:1.f);
            heights[i]=std::clamp(heights[i],-10000.f,10000.f);changed|=heights[i]!=old;
        }
        return changed;
    }
};
struct TerrainEditorSettings {
    std::uint64_t target=0;
    bool editing=false;
    TerrainBrush brush;
    std::string status;
};
} // namespace engine
