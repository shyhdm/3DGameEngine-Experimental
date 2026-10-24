#pragma once
#include "Scene/TerrainData.h"
#include <nlohmann/json.hpp>
#include <memory>
#include <filesystem>
#include <fstream>

namespace engine {
class TerrainGenerator final {
    friend class SceneArchiveCodec;
    TerrainGenerator()=default;
public:
    explicit TerrainGenerator(const nlohmann::json& json,const std::filesystem::path& directory={}) {
        if(json.at("type")=="heightmap_r16") {
            spacing_=json.at("sample_spacing").get<double>();mapSize_=json.at("size_m").get<double>();mapResolution_=json.at("resolution").get<int>();
            const double unit=json.at("meters_per_unit").get<double>(),offset=json.value("height_offset",0.0);
            if(!std::isfinite(spacing_)||spacing_<.125||spacing_>16||!std::isfinite(mapSize_)||mapSize_<=0||mapSize_>1000000||mapResolution_<2||mapResolution_>4097||!std::isfinite(unit)||unit<=0||!std::isfinite(offset))throw std::invalid_argument("Invalid terrain heightmap dimensions.");
            const auto path=directory/std::filesystem::u8path(json.at("file").get<std::string>());const auto count=std::size_t(mapResolution_)*mapResolution_;
            if(std::filesystem::file_size(path)!=count*2)throw std::invalid_argument("Invalid R16 terrain heightmap size.");
            std::ifstream input(path,std::ios::binary);std::vector<unsigned char> bytes(count*2);
            if(!input.read(reinterpret_cast<char*>(bytes.data()),std::streamsize(bytes.size())))throw std::runtime_error("Cannot read terrain heightmap.");
            mapHeights_.resize(count);for(std::size_t i=0;i<count;++i){const double h=(unsigned(bytes[i*2])|(unsigned(bytes[i*2+1])<<8))*unit+offset;if(!std::isfinite(h)||std::abs(h)>10000)throw std::invalid_argument("Invalid terrain heightmap elevation.");mapHeights_[i]=float(h);}
            // Preserve a portable source recipe when the heightmap belongs to Assets.
            // Procedural previews and scene saves then reference R16 instead of
            // serializing millions of already-derived float samples.
            for(auto base=std::filesystem::absolute(directory);!base.empty();){
                if(std::filesystem::is_directory(base/"Scripts")&&std::filesystem::is_directory(base/"Data")){
                    const auto relative=std::filesystem::weakly_canonical(path).lexically_relative(std::filesystem::weakly_canonical(base));
                    if(!relative.empty()&&!relative.is_absolute()&&*relative.begin()!=".."){assetConfig_=json;const auto text=relative.generic_u8string();assetConfig_["file"]=std::string(reinterpret_cast<const char*>(text.data()),text.size());}break;
                }
                const auto parent=base.parent_path();if(parent==base)break;base=parent;
            }
            if(json.contains("detail")) {
                const auto& detail=json.at("detail");const auto& seed=detail.at("seed");if(!seed.is_number_integer()||seed.get<double>()<0||seed.get<double>()>UINT32_MAX)throw std::invalid_argument("Invalid terrain detail seed.");seed_=seed.get<std::uint32_t>();
                const auto& layers=detail.at("layers");if(!layers.is_array()||layers.empty()||layers.size()>12)throw std::invalid_argument("Invalid terrain detail layers.");double amplitude=0;
                for(const auto& item:layers){Layer layer{item.at("wavelength").get<double>(),item.at("amplitude").get<double>()};if(!std::isfinite(layer.wavelength)||layer.wavelength<spacing_*2||layer.wavelength>100000||!std::isfinite(layer.amplitude)||layer.amplitude<0)throw std::invalid_argument("Invalid terrain detail layer.");amplitude+=layer.amplitude;layers_.push_back(layer);}
                if(amplitude>100)throw std::invalid_argument("Terrain detail height range is too large.");
            }
            return;
        }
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
        if(rounded<32||rounded>TerrainMaximumIntervals||std::abs(cells-rounded)>1e-6||(rounded&(rounded-1)))throw std::invalid_argument("Terrain tile size must contain 32 to 2048 power-of-two sample intervals.");
        return rounded+1;
    }
    float height(double x,double z)const {
        if(mapHeights_.empty())return float(rawHeight(x,z)-origin_);
        const double u=std::clamp(x/mapSize_+.5,0.0,1.0)*(mapResolution_-1),v=std::clamp(z/mapSize_+.5,0.0,1.0)*(mapResolution_-1);
        const int ix=std::min(int(u),mapResolution_-2),iz=std::min(int(v),mapResolution_-2);const double fx=u-ix,fz=v-iz;const auto i=std::size_t(iz)*mapResolution_+ix;
        return float((mapHeights_[i]*(1-fx)+mapHeights_[i+1]*fx)*(1-fz)+(mapHeights_[i+mapResolution_]*(1-fx)+mapHeights_[i+mapResolution_+1]*fx)*fz+rawHeight(x,z));
    }
    std::shared_ptr<TerrainData> generate(int tileX,int tileZ,float tileSize,int size)const {
        const int detailed=resolution(tileSize);if(size<17||size>detailed||((size-1)&(size-2))||(detailed-1)%(size-1))throw std::invalid_argument("Invalid generated terrain resolution.");
        auto data=std::make_shared<TerrainData>(size);data->skirtDepth=8;
        const double step=double(tileSize)/(size-1);
        for(int z=0;z<size;++z)for(int x=0;x<size;++x)data->heights[data->index(x,z)]=height(double(tileX)*tileSize+x*step,double(tileZ)*tileSize+z*step);
        data->markGenerated();return data;
    }
private:
    nlohmann::json assetConfig_;
    int mapResolution_=0;double mapSize_=0;std::vector<float> mapHeights_;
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
