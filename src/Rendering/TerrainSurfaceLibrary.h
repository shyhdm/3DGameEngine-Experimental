#pragma once
#include "Rendering/TextureBundle.h"
#include "Rendering/TerrainHeightBounds.h"
#include "Scripting/LuaPaths.h"
#include "Core/LiveFiles.h"
#include <glm/glm.hpp>
#include <future>
#include <span>
#include <algorithm>
#include <array>
#include <memory>
#include <cmath>
#include <wincodec.h>
#include <wrl/client.h>

namespace engine {
struct TerrainSurfacePixels {
    int size=0;bool fromDiskCache=false;double loadMilliseconds=0;
    std::vector<unsigned char> color,normalRoughness;
    std::vector<std::uint16_t> aoHeight;
    TerrainHeightBounds heightBounds;

};
class TerrainSurfaceLibrary {
public:
    struct Surface {std::string id,name;std::filesystem::path file;float tileMeters=2,heightMeters=.05f;
        float roughnessScale=1,roughnessOffset=0,normalStrength=1,referenceTileMeters=2,referenceHeightMeters=.05f;
        bool pom=false,hasColorMap=false,hasNormalMap=false,hasRoughnessMap=false,hasAOMap=false,hasHeightMap=false;
        bool pomEnabled()const{return pom&&hasHeightMap;}
        float effectiveNormalStrength()const {
            float scale=normalStrength;
            if(pomEnabled()&&referenceHeightMeters>1e-6f)scale*=heightMeters/referenceHeightMeters*referenceTileMeters/tileMeters;
            return std::clamp(scale,0.f,16.f);
        }std::shared_ptr<TerrainSurfacePixels> pixels;std::future<std::shared_ptr<TerrainSurfacePixels>> pending;std::string error;std::uint64_t loadStarts=0,diskLoads=0,decodeLoads=0;};
    std::filesystem::path cacheDirectory;
    std::vector<Surface> surfaces;int resolution=4096;std::string error;
    static TerrainSurfaceLibrary& instance(){static TerrainSurfaceLibrary library;return library;}
    ~TerrainSurfaceLibrary(){LiveFiles::forget(this);}
    void initialize(const std::filesystem::path& assets){
        if(initialized_)return;
        const auto path=assets/"Scripts/Config/TerrainTextures.lua";
        if(!std::filesystem::exists(path))return;
        initialized_=true;cacheDirectory=assets.parent_path()/"out/texture-cache/terrain";
        try{std::ifstream file(path,std::ios::binary);std::string code{std::istreambuf_iterator<char>(file),{}};
            std::unique_ptr<lua_State,decltype(&lua_close)> state(luaL_newstate(),lua_close);auto* L=state.get();if(!L)throw std::runtime_error("Cannot create terrain config Lua state");
            if(luaL_loadbuffer(L,code.data(),code.size(),"TerrainTextures.lua")||lua_pcall(L,0,1,0)||!lua_istable(L,-1))throw std::runtime_error("Invalid terrain texture configuration");
            const auto str=[&](const char* key){lua_getfield(L,-1,key);if(!lua_isstring(L,-1))throw std::runtime_error("Missing terrain texture string");std::string s=lua_tostring(L,-1);lua_pop(L,1);return s;};
            const auto num=[&](const char* key,float fallback){lua_getfield(L,-1,key);if(!lua_isnil(L,-1)&&lua_type(L,-1)!=LUA_TNUMBER)throw std::runtime_error("Terrain texture parameter must be numeric");float v=lua_isnil(L,-1)?fallback:float(lua_tonumber(L,-1));lua_pop(L,1);if(!std::isfinite(v))throw std::runtime_error("Non-finite terrain texture parameter");return v;};
            resolution=int(num("gpu_resolution",4096));if(resolution<256||resolution>4096||(resolution&(resolution-1)))throw std::runtime_error("GPU resolution must be a power of two, 256..4096");
            lua_getfield(L,-1,"textures");if(!lua_istable(L,-1)||lua_rawlen(L,-1)>16)throw std::runtime_error("Terrain requires at most 16 textures");
            for(std::size_t i=1;i<=lua_rawlen(L,-1);++i){lua_rawgeti(L,-1,i);Surface s;s.id=str("id");s.name=str("name");auto relative=std::filesystem::path(str("file"));if(relative.is_absolute()||relative.has_root_name())throw std::runtime_error("Texture path must be relative to Assets");for(auto& part:relative)if(part=="..")throw std::runtime_error("Invalid texture path");s.file=assets/relative;s.tileMeters=num("tile_meters",2);s.heightMeters=num("height_meters",.05f);if(s.tileMeters<.1f||s.tileMeters>1000||s.heightMeters<0||s.heightMeters>2)throw std::runtime_error("Terrain texture scale out of range");
                s.referenceTileMeters=s.tileMeters;s.referenceHeightMeters=s.heightMeters;
                s.roughnessScale=num("roughness_scale",1);s.roughnessOffset=num("roughness_offset",0);s.normalStrength=num("normal_strength",1);
                if(s.roughnessScale<0||s.roughnessScale>2||s.roughnessOffset<-1||s.roughnessOffset>1||s.normalStrength<0||s.normalStrength>4)throw std::runtime_error("Terrain material parameter out of range");
                for(const auto& previous:surfaces)if(previous.id==s.id)throw std::runtime_error("Duplicate terrain texture ID");
                lua_getfield(L,-1,"pom");s.pom=lua_toboolean(L,-1);lua_pop(L,1);
                try{TextureBundle bundle(s.file);const auto asset=bundle.manifest().at("assets").at(0);if(asset.at("id")!=s.id)throw std::runtime_error("Terrain bundle ID mismatch");const auto maps=asset.value("maps",nlohmann::json::object());const auto prefix=asset.at("path").get<std::string>()+"/";
                    s.hasColorMap=hasMap(bundle,maps,prefix,"Diffuse");s.hasNormalMap=hasMap(bundle,maps,prefix,"nor_gl");s.hasRoughnessMap=hasMap(bundle,maps,prefix,"Rough");s.hasAOMap=hasMap(bundle,maps,prefix,"AO");s.hasHeightMap=hasMap(bundle,maps,prefix,"Displacement")&&asset.value("pom_height_available",true);if(!s.hasHeightMap)s.pom=false;
                }catch(const std::exception& e){s.error=e.what();s.pom=false;}
                surfaces.push_back(std::move(s));lua_pop(L,1);
            }
        }catch(const std::exception& e){surfaces.clear();error=e.what();}
        if(error.empty())LiveFiles::watch(this,path,[this,path]{reloadNames(path);});
    }
    void poll(){for(auto& s:surfaces)if(s.pending.valid()&&s.pending.wait_for(std::chrono::seconds(0))==std::future_status::ready)try{s.pixels=s.pending.get();if(s.pixels->fromDiskCache)++s.diskLoads;else ++s.decodeLoads;}catch(const std::exception& e){s.error=e.what();}}
    void request(int id,bool needPixels=false){
        if(id<0||id>=int(surfaces.size()))return;auto& s=surfaces[id];if((s.pixels&&(!needPixels||!s.pixels->color.empty()))||s.pending.valid()||!s.error.empty())return;
        // One decoder at a time bounds peak CPU memory and disk traffic.
        for(auto& other:surfaces)if(other.pending.valid())return;
        const auto path=s.file;const auto expected=s.id;const int size=resolution;const auto cache=cacheDirectory;++s.loadStarts;
        s.pending=std::async(std::launch::async,[path,expected,size,cache]{return load(path,expected,size,cache);});
    }
private:
    bool initialized_=false;
    // Labels are presentation metadata. Refresh them without resetting mutable material state or GPU residency.
    void reloadNames(const std::filesystem::path& path){
        std::ifstream file(path,std::ios::binary);if(!file)throw std::runtime_error("Cannot read terrain texture names");const std::string code{std::istreambuf_iterator<char>(file),{}};
        std::unique_ptr<lua_State,decltype(&lua_close)> state(luaL_newstate(),lua_close);auto* L=state.get();if(!L)throw std::runtime_error("Cannot create terrain config Lua state");
        if(luaL_loadbuffer(L,code.data(),code.size(),"TerrainTextures.lua")||lua_pcall(L,0,1,0)||!lua_istable(L,-1))throw std::runtime_error("Invalid terrain texture configuration; previous names retained");
        lua_getfield(L,-1,"textures");if(!lua_istable(L,-1)||lua_rawlen(L,-1)!=surfaces.size())throw std::runtime_error("Name reload requires unchanged terrain layer IDs and order");
        std::vector<std::string> names;names.reserve(surfaces.size());
        for(std::size_t i=0;i<surfaces.size();++i){lua_rawgeti(L,-1,i+1);if(!lua_istable(L,-1))throw std::runtime_error("Invalid terrain texture entry");
            lua_getfield(L,-1,"id");const char* id=lua_type(L,-1)==LUA_TSTRING?lua_tostring(L,-1):nullptr;if(!id||surfaces[i].id!=id)throw std::runtime_error("Name reload requires unchanged terrain layer IDs and order");lua_pop(L,1);
            lua_getfield(L,-1,"name");if(lua_type(L,-1)!=LUA_TSTRING)throw std::runtime_error("Invalid terrain texture name");std::size_t size=0;const char* text=lua_tolstring(L,-1,&size);names.emplace_back(text,size);lua_pop(L,2);
        }
        for(std::size_t i=0;i<surfaces.size();++i)surfaces[i].name.swap(names[i]);
    }
    static bool hasMap(const TextureBundle& bundle,const nlohmann::json& maps,const std::string& prefix,const char* role){
        if(!maps.is_object())throw std::runtime_error("Terrain maps must be an object");
        const auto it=maps.find(role);return it!=maps.end()&&it->is_string()&&!it->get_ref<const std::string&>().empty()&&bundle.contains(prefix+it->get<std::string>());
    }
    static std::vector<unsigned char> image(std::span<const unsigned char> bytes,int size,const WICPixelFormatGUID& format,int pixelBytes){
        using Microsoft::WRL::ComPtr;const auto check=[](HRESULT h){if(FAILED(h))throw std::runtime_error("Cannot decode .tex image");};
        ComPtr<IWICImagingFactory> factory;check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)));
        ComPtr<IWICStream> stream;check(factory->CreateStream(&stream));check(stream->InitializeFromMemory(const_cast<BYTE*>(bytes.data()),DWORD(bytes.size())));
        ComPtr<IWICBitmapDecoder> decoder;check(factory->CreateDecoderFromStream(stream.Get(),nullptr,WICDecodeMetadataCacheOnLoad,&decoder));ComPtr<IWICBitmapFrameDecode> frame;check(decoder->GetFrame(0,&frame));UINT w,h;check(frame->GetSize(&w,&h));if(w<1||h<1||w>8192||h>8192)throw std::runtime_error("Invalid terrain image dimensions");
        ComPtr<IWICBitmapScaler> scaler;IWICBitmapSource* source=frame.Get();if(w!=UINT(size)||h!=UINT(size)){check(factory->CreateBitmapScaler(&scaler));check(scaler->Initialize(source,size,size,WICBitmapInterpolationModeFant));source=scaler.Get();}
        ComPtr<IWICFormatConverter> converter;check(factory->CreateFormatConverter(&converter));check(converter->Initialize(source,format,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom));
        std::vector<unsigned char> pixels(std::size_t(size)*size*pixelBytes);check(converter->CopyPixels(nullptr,size*pixelBytes,UINT(pixels.size()),pixels.data()));return pixels;
    }
    static std::shared_ptr<TerrainSurfacePixels> decode(const std::filesystem::path& path,const std::string& id,int size){
        const auto hr=CoInitializeEx(nullptr,COINIT_MULTITHREADED);if(FAILED(hr))throw std::runtime_error("Cannot initialize terrain image worker");struct Com{~Com(){CoUninitialize();}} com;
        TextureBundle bundle(path);auto manifest=bundle.manifest();const auto& asset=manifest.at("assets").at(0);if(asset.at("id")!=id)throw std::runtime_error("Terrain bundle ID mismatch");
        const auto maps=asset.value("maps",nlohmann::json::object());const auto prefix=asset.at("path").get<std::string>()+"/";
        const auto get=[&](const char* role,const WICPixelFormatGUID& format,int bytes){if(!hasMap(bundle,maps,prefix,role))return std::vector<unsigned char>{};auto encoded=bundle.bytes(prefix+maps.at(role).get<std::string>());return image(encoded,size,format,bytes);};
        auto result=std::make_shared<TerrainSurfacePixels>();result->size=size;const auto n=std::size_t(size)*size;
        result->color=get("Diffuse",GUID_WICPixelFormat32bppRGBA,4);if(result->color.empty())result->color.assign(n*4,255);
        result->normalRoughness=get("nor_gl",GUID_WICPixelFormat32bppRGBA,4);
        if(result->normalRoughness.empty()){result->normalRoughness.resize(n*4);for(std::size_t i=0;i<n;++i){result->normalRoughness[i*4]=128;result->normalRoughness[i*4+1]=128;result->normalRoughness[i*4+2]=255;}}
        const auto rough=get("Rough",GUID_WICPixelFormat8bppGray,1);for(std::size_t i=0;i<n;++i)result->normalRoughness[i*4+3]=rough.empty()?255:rough[i];
        result->aoHeight.resize(n*2);
        for(int c=0;c<2;++c){const auto gray=(c==1&&!asset.value("pom_height_available",true))?std::vector<unsigned char>{}:get(c==0?"AO":"Displacement",GUID_WICPixelFormat16bppGray,2);for(std::size_t i=0;i<n;++i)result->aoHeight[i*2+c]=gray.empty()?(c==0?65535:32768):std::uint16_t(gray[i*2])|(std::uint16_t(gray[i*2+1])<<8);}

        return result;
    }
    static std::shared_ptr<TerrainSurfacePixels> load(const std::filesystem::path& path,const std::string& id,int size,const std::filesystem::path& directory){
        const auto start=std::chrono::steady_clock::now();const auto n=std::size_t(size)*size;
        std::filesystem::path cache;
        if(!directory.empty()){auto key=id+":"+std::filesystem::absolute(path).generic_string()+":"+std::to_string(std::filesystem::file_size(path))+":"+std::to_string(std::filesystem::last_write_time(path).time_since_epoch().count());cache=directory/("v3-"+std::to_string(std::hash<std::string>{}(key))+"-"+std::to_string(size)+".bin");}
        const auto stamp=[&](const std::shared_ptr<TerrainSurfacePixels>& value){value->heightBounds=TerrainHeightBounds::build(value->aoHeight,value->size);value->loadMilliseconds=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();return value;};
        if(!cache.empty())try{
            if(std::filesystem::file_size(cache)==16+n*12){std::ifstream in(cache,std::ios::binary);std::array<std::uint32_t,4> header{};in.read(reinterpret_cast<char*>(header.data()),16);
                if(header==std::array<std::uint32_t,4>{0x58544554,3,std::uint32_t(size),12}){auto result=std::make_shared<TerrainSurfacePixels>();result->size=size;result->color.resize(n*4);result->normalRoughness.resize(n*4);result->aoHeight.resize(n*2);in.read(reinterpret_cast<char*>(result->color.data()),n*4);in.read(reinterpret_cast<char*>(result->normalRoughness.data()),n*4);in.read(reinterpret_cast<char*>(result->aoHeight.data()),n*4);if(in){result->fromDiskCache=true;return stamp(result);}}
            }
        }catch(const std::filesystem::filesystem_error&){}
        auto result=decode(path,id,size);
        if(!cache.empty()){
            std::filesystem::path temporary;
            try{std::filesystem::create_directories(directory);temporary=cache;temporary+=".tmp."+std::to_string(GetCurrentProcessId())+"."+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());std::ofstream out(temporary,std::ios::binary);const std::array<std::uint32_t,4> header{0x58544554,3,std::uint32_t(size),12};out.write(reinterpret_cast<const char*>(header.data()),16);out.write(reinterpret_cast<const char*>(result->color.data()),n*4);out.write(reinterpret_cast<const char*>(result->normalRoughness.data()),n*4);out.write(reinterpret_cast<const char*>(result->aoHeight.data()),n*4);out.close();if(!out)throw std::runtime_error("Cannot cache terrain images");if(!MoveFileExW(temporary.c_str(),cache.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))throw std::runtime_error("Cannot publish terrain image cache");}
            catch(const std::exception&){std::error_code ec;if(!temporary.empty())std::filesystem::remove(temporary,ec);}
        }
        return stamp(result);
    }
};
}
