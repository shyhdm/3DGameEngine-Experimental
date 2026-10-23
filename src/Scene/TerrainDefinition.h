#pragma once
#include "Scene/TerrainGenerator.h"

namespace engine {
struct TerrainDefinition {
    float tileSize=1280,loadRadius=2080,lodScale=4,groundDepth=1;
    int resolution=1025,baseSurfaceLayer=-1;
    void applyBaseSurface(TerrainData& data)const {
        if(baseSurfaceLayer<0)return;
        if(baseSurfaceLayer>=16)throw std::invalid_argument("Invalid terrain base surface layer.");
        TerrainData::SurfaceWeights weights{};weights[baseSurfaceLayer]=1.f;
        TerrainSamples<TerrainData::SurfaceWeights> uniform;uniform.resize(data.surfaces.size(),weights);
        data.surfaces=std::move(uniform);data.surfaceMask=std::uint16_t(1u<<baseSurfaceLayer);
    }
    glm::vec2 center{.5f},seedDimensions{1};
    std::shared_ptr<const TerrainData> seed;
    std::shared_ptr<const TerrainGenerator> generator;
    std::pair<float,glm::vec3> sample(double x,double z)const {
        if(generator)return {generator->height(x,z),glm::vec3(1)};
        if(!seed)return {0.f,glm::vec3(1)};
        const auto p=glm::clamp((glm::vec2(float(x),float(z))-center*tileSize)/seedDimensions,glm::vec2(-.5f),glm::vec2(.5f));
        const auto f=(p+.5f)*float(seed->resolution-1);const int ix=std::min(int(f.x),seed->resolution-2),iz=std::min(int(f.y),seed->resolution-2);
        const auto color=glm::mix(glm::mix(seed->colors[seed->index(ix,iz)],seed->colors[seed->index(ix+1,iz)],f.x-ix),glm::mix(seed->colors[seed->index(ix,iz+1)],seed->colors[seed->index(ix+1,iz+1)],f.x-ix),f.y-iz);
        return {seed->sample(p.x,p.y),color};
    }
    std::shared_ptr<TerrainData> generate(int x,int z,int size)const {
        if(generator&&size<=generator->resolution(tileSize)&&((size-1)&(size-2))==0){auto data=generator->generate(x,z,tileSize,size);applyBaseSurface(*data);data->markGenerated();return data;}
        auto data=std::make_shared<TerrainData>(size);data->lodRangeScale=lodScale;
        for(int j=0;j<size;++j)for(int i=0;i<size;++i){const auto [height,color]=sample((double(x)+double(i)/(size-1))*tileSize,(double(z)+double(j)/(size-1))*tileSize);const auto index=data->index(i,j);if(height!=0)data->heights[index]=height;if(color!=glm::vec3(1))data->colors[index]=color;}
        if(seed&&seed->surfaceMask){data->surfaceMask=seed->surfaceMask;for(int j=0;j<size;++j)for(int i=0;i<size;++i){const auto point=glm::clamp((glm::vec2((float(x)+float(i)/(size-1))*tileSize,(float(z)+float(j)/(size-1))*tileSize)-center*tileSize)/seedDimensions,glm::vec2(-.5f),glm::vec2(.5f));data->surfaces[data->index(i,j)]=seed->sampleSurfaces(point.x,point.y);}}
        applyBaseSurface(*data);data->markGenerated();return data;
    }
    int cells()const {int count=32;while(count<resolution-1)count*=2;return count;}
};
}
