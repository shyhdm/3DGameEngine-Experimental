#pragma once
#include <glm/glm.hpp>
#include "Scene/TerrainSamples.h"
#include "Scene/TerrainResolutionLimits.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
#include <memory>
#include <stdexcept>
#include <string>
#include <array>

namespace engine {
enum class TerrainTool { Raise,Lower,Smooth,Flatten,Paint,Texture };
struct TerrainBrush {
    TerrainTool tool=TerrainTool::Raise;
    float radius=5,strength=2,hardness=.25f,targetHeight=0;
    int texture=0;
    glm::vec3 color{.25f,.5f,.12f};
};
// Heights are relative to the top of the original ground slab, in object space.
// Published instances are immutable: history and renderer can safely share them.
struct TerrainData {
    bool generated=false;
    std::uint64_t generatedHeights=0,generatedColors=0,generatedSurfaces=0;
    void markGenerated(){generated=true;generatedHeights=heights.revision();generatedColors=colors.revision();generatedSurfaces=surfaces.revision();}
    bool isGenerated()const{return generated&&generatedHeights==heights.revision()&&generatedColors==colors.revision()&&generatedSurfaces==surfaces.revision();}
    int resolution=129;
    float skirtDepth=0,lodRangeScale=0;
    float lodMorphStart=.7f;
    glm::vec4 lodEdgeScale{1};
    glm::vec4 visibleBounds{-.5f,-.5f,.5f,.5f};
    TerrainSamples<float> heights;
    TerrainSamples<glm::vec3> colors;
    using SurfaceWeights=std::array<float,16>;
    TerrainSamples<SurfaceWeights> surfaces;
    std::uint16_t surfaceMask=0;
    SurfaceWeights sampleSurfaces(float x,float z)const {
        const auto f=glm::clamp(glm::vec2(x,z)+.5f,glm::vec2(0),glm::vec2(1))*float(resolution-1);
        const int ix=std::min(int(f.x),resolution-2),iz=std::min(int(f.y),resolution-2);SurfaceWeights result{};
        for(int c=0;c<16;++c)result[c]=glm::mix(glm::mix(surfaces[index(ix,iz)][c],surfaces[index(ix+1,iz)][c],f.x-ix),glm::mix(surfaces[index(ix,iz+1)][c],surfaces[index(ix+1,iz+1)][c],f.x-ix),f.y-iz);
        return result;
    }
    explicit TerrainData(int size=129):resolution(size) {
        if(size<TerrainMinimumResolution||size>TerrainMaximumResolution)throw std::invalid_argument("Terrain resolution must be between "+std::to_string(TerrainMinimumResolution)+" and "+std::to_string(TerrainMaximumResolution)+".");
        heights.resize(std::size_t(size)*size);colors.resize(heights.size(),glm::vec3(1));surfaces.resize(heights.size());
    }
    std::size_t index(int x,int z)const{return std::size_t(z)*resolution+x;}
    glm::ivec4 changedBounds(const TerrainData& previous,bool heightOnly=false)const {
        const int n=resolution;if(n!=previous.resolution)return {0,0,n-1,n-1};
        glm::ivec4 bounds(n,n,-1,-1);
        const auto changed=[&](std::size_t i){const int x=int(i%n),z=int(i/n);bounds.x=std::min(bounds.x,x);bounds.y=std::min(bounds.y,z);bounds.z=std::max(bounds.z,x);bounds.w=std::max(bounds.w,z);};
        heights.forEachDifference(previous.heights,changed);if(!heightOnly){colors.forEachDifference(previous.colors,changed);surfaces.forEachDifference(previous.surfaces,changed);}return bounds;
    }
    glm::ivec4 changedSurfaceBounds(const TerrainData& previous)const {
        const int n=resolution;if(n!=previous.resolution)return {0,0,n-1,n-1};glm::ivec4 bounds(n,n,-1,-1);
        surfaces.forEachDifference(previous.surfaces,[&](std::size_t i){const int x=int(i%n),z=int(i/n);bounds.x=std::min(bounds.x,x);bounds.y=std::min(bounds.y,z);bounds.z=std::max(bounds.z,x);bounds.w=std::max(bounds.w,z);});return bounds;
    }
    glm::ivec4 changedColorBounds(const TerrainData& previous)const {
        const int n=resolution;if(n!=previous.resolution)return {0,0,n-1,n-1};
        glm::ivec4 bounds(n,n,-1,-1);
        colors.forEachDifference(previous.colors,[&](std::size_t i){const int x=int(i%n),z=int(i/n);bounds.x=std::min(bounds.x,x);bounds.y=std::min(bounds.y,z);bounds.z=std::max(bounds.z,x);bounds.w=std::max(bounds.w,z);});return bounds;
    }
    glm::vec3 position(int x,int z)const{if(visibleBounds==glm::vec4(-.5f,-.5f,.5f,.5f))return {float(x)/(resolution-1)-.5f,.5f+heights[index(x,z)],float(z)/(resolution-1)-.5f};const auto p=glm::clamp(glm::vec2(float(x),float(z))/float(resolution-1)-.5f,glm::vec2(visibleBounds),glm::vec2(visibleBounds.z,visibleBounds.w));return {p.x,.5f+sample(p.x,p.y),p.y};}
    struct BaseGrid {std::vector<glm::vec3> vertices;std::vector<std::uint32_t> indices;};
    // The finest unmorphed render grid, with collapsed outside rows removed.
    // Boundary vertices use the same clamped coordinates as the terrain shader.
    // Keep this independent of camera distance and visual LOD selection.
    glm::ivec4 baseGridRegion()const {
        const float cells=float(resolution-1);
        const auto low=glm::clamp(glm::vec2(visibleBounds),glm::vec2(-.5f),glm::vec2(.5f));
        const auto high=glm::clamp(glm::vec2(visibleBounds.z,visibleBounds.w),glm::vec2(-.5f),glm::vec2(.5f));
        if(!std::isfinite(low.x)||!std::isfinite(low.y)||!std::isfinite(high.x)||!std::isfinite(high.y)||glm::any(glm::lessThanEqual(high,low)))throw std::invalid_argument("Invalid terrain grid bounds.");
        return {glm::ivec2(glm::floor((low+.5f)*cells)),glm::ivec2(glm::ceil((high+.5f)*cells))};
    }
    BaseGrid baseGrid()const {
        const auto region=baseGridRegion();const glm::ivec2 first{region.x,region.y},last{region.z,region.w};
        const int width=last.x-first.x+1,depth=last.y-first.y+1;
        BaseGrid grid;grid.vertices.reserve(std::size_t(width)*depth);grid.indices.reserve(std::size_t(width-1)*(depth-1)*6);
        for(int z=first.y;z<=last.y;++z)for(int x=first.x;x<=last.x;++x)grid.vertices.push_back(position(x,z));
        for(int z=0;z<depth-1;++z)for(int x=0;x<width-1;++x){const auto a=std::uint32_t(z*width+x),b=a+1,c=a+width,d=c+1;grid.indices.insert(grid.indices.end(),{a,c,b,b,c,d});}
        return grid;
    }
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
        TerrainData result(size);result.surfaceMask=surfaceMask;result.skirtDepth=skirtDepth;result.lodRangeScale=lodRangeScale;
        for(int z=0;z<size;++z)for(int x=0;x<size;++x) {
            const float u=float(x)/(size-1),v=float(z)/(size-1);
            result.heights[result.index(x,z)]=sample(u-.5f,v-.5f);
            if(surfaceMask)result.surfaces[result.index(x,z)]=sampleSurfaces(u-.5f,v-.5f);
            const float fx=u*(resolution-1),fz=v*(resolution-1);const int ix=std::min(int(fx),resolution-2),iz=std::min(int(fz),resolution-2);
            result.colors[result.index(x,z)]=glm::mix(glm::mix(colors[index(ix,iz)],colors[index(ix+1,iz)],fx-ix),glm::mix(colors[index(ix,iz+1)],colors[index(ix+1,iz+1)],fx-ix),fz-iz);
        }
        return result;
    }
    TerrainData resized(glm::vec2 before,glm::vec2 after)const {
        for(int axis=0;axis<2;++axis)if(!std::isfinite(before[axis])||!std::isfinite(after[axis])||before[axis]<=0||after[axis]<=0)throw std::invalid_argument("Invalid terrain dimensions.");
        const auto ratio=after/before;
        const double cells=std::ceil(double(resolution-1)*std::max(ratio.x,ratio.y)*.5)*2;
        if(cells>TerrainMaximumIntervals)throw std::invalid_argument("单块地形尺寸超出采样容量，请使用分块地形扩展范围。");
        TerrainData result(std::max(17,int(cells)+1));result.surfaceMask=surfaceMask;result.skirtDepth=skirtDepth;result.lodRangeScale=lodRangeScale;result.lodMorphStart=lodMorphStart;
        for(int z=0;z<result.resolution;++z)for(int x=0;x<result.resolution;++x) {
            const auto p=glm::vec2(float(x),float(z))/float(result.resolution-1)-.5f;
            const auto source=p*ratio;const auto clamped=glm::clamp(source,glm::vec2(-.5f),glm::vec2(.5f));
            const auto i=result.index(x,z);result.heights[i]=sample(clamped.x,clamped.y);if(surfaceMask)result.surfaces[i]=sampleSurfaces(clamped.x,clamped.y);
            const auto f=(clamped+.5f)*float(resolution-1);const int ix=std::min(int(f.x),resolution-2),iz=std::min(int(f.y),resolution-2);
            result.colors[i]=glm::mix(glm::mix(colors[index(ix,iz)],colors[index(ix+1,iz)],f.x-ix),glm::mix(colors[index(ix,iz+1)],colors[index(ix+1,iz+1)],f.x-ix),f.y-iz);
            if(f.x==std::floor(f.x)&&f.y==std::floor(f.y)){const auto original=index(int(f.x),int(f.y));result.heights[i]=heights[original];result.colors[i]=colors[original];}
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
        const auto before=brush.tool==TerrainTool::Smooth?heights:TerrainSamples<float>{};bool changed=false;
        for(int z=bz.x;z<=bz.y;++z)for(int x=bx.x;x<=bx.y;++x) {
            const auto p=position(x,z);const float distance=glm::length(glm::vec2((p.x-center.x)*scale.x,(p.z-center.z)*scale.z))/radius;
            if(distance>=1)continue;
            const float t=std::clamp((distance-hardness)/(1-hardness),0.f,1.f),weight=1-t*t*(3-2*t);
            const auto i=index(x,z);const float old=std::as_const(heights)[i];
            const float blend=1-std::exp(-brush.strength*weight*dt);
            if(brush.tool==TerrainTool::Texture){
                if(brush.texture<0||brush.texture>=16)continue;
                auto weights=std::as_const(surfaces)[i];const auto previous=weights;
                for(auto& value:weights)value*=1-blend;
                if(!invert)weights[brush.texture]+=blend;
                if(weights!=previous){surfaces[i]=weights;surfaceMask|=std::uint16_t(1u<<brush.texture);changed=true;}
                continue;
            }
            if(brush.tool==TerrainTool::Paint) {
                const auto oldColor=std::as_const(colors)[i];const auto color=glm::mix(oldColor,invert?glm::vec3(1):glm::clamp(brush.color,glm::vec3(0),glm::vec3(1)),blend);
                if(color!=oldColor){colors[i]=color;changed=true;}continue;
            }
            float value=old;
            if(brush.tool==TerrainTool::Smooth) {
                float sum=0;int count=0;
                for(int dz=-1;dz<=1;++dz)for(int dx=-1;dx<=1;++dx){sum+=before[index(std::clamp(x+dx,0,resolution-1),std::clamp(z+dz,0,resolution-1))];++count;}
                value=glm::mix(old,sum/count,blend);
            } else if(brush.tool==TerrainTool::Flatten)value=glm::mix(old,brush.targetHeight/scale.y,blend);
            else value+=brush.strength*weight*dt/scale.y*((brush.tool==TerrainTool::Lower)!=invert?-1.f:1.f);
            value=std::clamp(value,-10000.f,10000.f);if(value!=old){heights[i]=value;changed=true;}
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
