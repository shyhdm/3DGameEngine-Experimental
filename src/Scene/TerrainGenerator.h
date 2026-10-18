#pragma once
#include "Scene/TerrainData.h"
#include <nlohmann/json.hpp>
#include <memory>

namespace engine {
class TerrainGenerator final {
public:
    explicit TerrainGenerator(const nlohmann::json& json) {
        if(json.at("type")!="rolling_hills"||!json.at("seed").is_number_integer()||json.at("seed").get<double>()<0)throw std::invalid_argument("Invalid terrain generator.");
        const auto seed=json.at("seed").get<std::uint64_t>();if(seed>UINT32_MAX)throw std::invalid_argument("Invalid terrain seed.");seed_=std::uint32_t(seed);
        spacing_=json.at("sample_spacing").get<double>();
        if(!std::isfinite(spacing_)||spacing_<.125||spacing_>16)throw std::invalid_argument("Invalid terrain sample spacing.");
        const auto& layers=json.at("layers");if(!layers.is_array()||layers.empty()||layers.size()>12)throw std::invalid_argument("Invalid terrain noise layers.");
        double amplitude=0;
        for(const auto& item:layers){Layer layer{item.at("wavelength").get<double>(),item.at("amplitude").get<double>()};if(!std::isfinite(layer.wavelength)||layer.wavelength<spacing_*2||layer.wavelength>100000||!std::isfinite(layer.amplitude)||layer.amplitude<0)throw std::invalid_argument("Invalid terrain noise layer.");amplitude+=layer.amplitude;layers_.push_back(layer);}
        if(amplitude>1000)throw std::invalid_argument("Terrain generator height range is too large.");
        origin_=rawHeight(0,0);
    }
    double spacing()const noexcept{return spacing_;}
    int resolution(float tileSize)const {
        const double cells=double(tileSize)/spacing_;const int rounded=int(std::round(cells));
        if(rounded<32||rounded>1024||std::abs(cells-rounded)>1e-6||(rounded&(rounded-1)))throw std::invalid_argument("Terrain tile size must contain 32 to 1024 power-of-two sample intervals.");
        return rounded+1;
    }
    float height(double x,double z)const{return float(rawHeight(x,z)-origin_);}
    std::shared_ptr<TerrainData> generate(int tileX,int tileZ,float tileSize,int size)const {
        const int detailed=resolution(tileSize);if(size<17||size>detailed||((size-1)&(size-2))||(detailed-1)%(size-1))throw std::invalid_argument("Invalid generated terrain resolution.");
        auto data=std::make_shared<TerrainData>(size);data->skirtDepth=8;
        const double step=double(tileSize)/(size-1);
        for(int z=0;z<size;++z)for(int x=0;x<size;++x)data->heights[data->index(x,z)]=height(double(tileX)*tileSize+x*step,double(tileZ)*tileSize+z*step);
        data->markGenerated();return data;
    }
private:
    struct Layer{double wavelength,amplitude;};
    std::uint32_t seed_=0;double spacing_=1.25,origin_=0;std::vector<Layer> layers_;
    static std::uint32_t hash(std::uint32_t value){value^=value>>16;value*=0x7feb352du;value^=value>>15;value*=0x846ca68bu;return value^(value>>16);}
    double lattice(int x,int z,std::uint32_t salt)const{return double(hash(std::uint32_t(x)*0x9e3779b9u^std::uint32_t(z)*0x85ebca6bu^seed_^salt))/4294967295.0*2-1;}
    double noise(double x,double z,std::uint32_t salt)const {
        const int ix=int(std::floor(x)),iz=int(std::floor(z));double u=x-ix,v=z-iz;
        u=u*u*u*(u*(u*6-15)+10);v=v*v*v*(v*(v*6-15)+10);
        const double a=lattice(ix,iz,salt),b=lattice(ix+1,iz,salt),c=lattice(ix,iz+1,salt),d=lattice(ix+1,iz+1,salt);
        return (a+(b-a)*u)*(1-v)+(c+(d-c)*u)*v;
    }
    double rawHeight(double x,double z)const {
        double value=0;std::uint32_t index=0;
        for(const auto& layer:layers_)value+=layer.amplitude*noise(x/layer.wavelength+.371,z/layer.wavelength+.619,hash(++index));
        return value;
    }
};
}
