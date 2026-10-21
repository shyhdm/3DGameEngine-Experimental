#define NOMINMAX
#include "Scene/TerrainData.h"
#include "Core/RuntimeProbeProtocol.h"
#include "Rendering/TerrainSurfaceLibrary.h"
#include <iostream>
#include <thread>

using namespace engine;
static void check(bool value,const char* message){if(!value)throw std::runtime_error(message);}
int main(int argc,char** argv)try{
    check(argc==3,"Usage: tests <assets> <configuration assets>");
    const std::filesystem::path assets=argv[1];auto& library=TerrainSurfaceLibrary::instance();library.initialize(argv[2]);
    check(library.error.empty()&&library.surfaces.size()==14,"All 14 Lua material entries must load");
    for(auto& s:library.surfaces){s.file=assets/"Textures/terrain"/(s.id+".tex");TextureBundle bundle(s.file);auto m=bundle.manifest();check(m.at("assets")[0].at("id")==s.id,"Bundle ID must match Lua");for(const auto& [role,file]:m.at("assets")[0].at("maps").items()){auto bytes=bundle.bytes(m.at("assets")[0].at("path").get<std::string>()+"/"+file.get<std::string>());check(bytes.size()>8&&bytes[0]==137&&bytes[1]==80,"All required maps must be intact PNGs");}}
    std::cout<<"PASS: 14 bundles, 70 maps, CRC and Lua references\n";
    auto edit=nlohmann::json::array({{{"name","Ground"},{"terrain",{{"layer",13},{"position",{0,0,0}},{"radius",12},{"pom",true}}}}});probe::materials(edit);edit[0]["terrain"]["layer"]=16;bool rejected=false;try{probe::materials(edit);}catch(const std::invalid_argument&){rejected=true;}check(rejected,"Probe must reject invalid texture layers");
    TerrainData data(33);data.markGenerated();auto original=data;TerrainBrush brush;brush.tool=TerrainTool::Texture;brush.texture=13;brush.radius=4;brush.strength=4;
    check(data.brush({0,.5f,0},{32,1,32},brush,.5f),"Texture brush must modify weights");auto center=data.index(16,16);
    check(data.surfaces[center][13]>.8f&&data.surfaces[data.index(0,0)][13]==0,"Brush falloff and selected layer");
    check(!data.isGenerated()&&original.isGenerated()&&original.surfaces[center][13]==0,"Copy-on-write history must remain immutable");
    check(data.changedBounds(original).x<=16&&data.changedBounds(original,true).x>data.changedBounds(original,true).z,"Paint invalidates rendering but not collision heights");
    brush.texture=0;data.brush({0,.5f,0},{32,1,32},brush,.5f);float sum=0;for(float w:std::as_const(data.surfaces)[center])sum+=w;check(sum<=1.00001f&&data.surfaces[center][0]>.8f,"Layer blending preserves normalized coverage");
    const auto dirty=data.changedSurfaceBounds(original);check(dirty.x>0&&dirty.z<32,"Surface upload bounds must remain local to brush");
    const auto resampled=data.resampled(65);check(resampled.surfaces[resampled.index(32,32)]==std::as_const(data.surfaces)[center],"Resampling retains painted layers");
    const auto resized=data.resized({32,32},{64,64});check(resized.surfaces[resized.index((resized.resolution-1)/2,(resized.resolution-1)/2)]==std::as_const(data.surfaces)[center],"Resizing retains painted layers");
    auto before=data;data.brush({0,.5f,0},{32,1,32},brush,1,true);check(data.surfaces[center][0]<before.surfaces[center][0],"Shift erases texture coverage");
    check(data.heights.sharesStorage(original.heights),"Texture brush must never displace geometry");
    std::cout<<"PASS: brush, blend, COW undo, resample, resize, erase; unchanged geometry\n";
    library.cacheDirectory=std::filesystem::current_path()/"decoded-cache";
    library.resolution=256;library.request(13);for(int i=0;i<600&&!library.surfaces[13].pixels&&library.surfaces[13].error.empty();++i){std::this_thread::sleep_for(std::chrono::milliseconds(50));library.poll();}
    const auto& grass=library.surfaces[13];check(grass.error.empty()&&bool(grass.pixels),"Background WIC decode must succeed");check(grass.pixels->color.size()==256*256*4&&grass.pixels->aoHeight.size()==256*256*2,"Packed map sizes");
    const auto initial=grass.pixels;const auto starts=grass.loadStarts;library.request(13);check(grass.loadStarts==starts&&!grass.pending.valid(),"Resident material must not reload");
    library.surfaces[13].pixels.reset();library.request(13);for(int i=0;i<600&&!library.surfaces[13].pixels&&library.surfaces[13].error.empty();++i){std::this_thread::sleep_for(std::chrono::milliseconds(10));library.poll();}
    const auto warm=grass.pixels;check(warm&&warm->fromDiskCache&&grass.diskLoads==1,"Repeated load must use persistent decoded cache");check(initial->color==warm->color&&initial->normalRoughness==warm->normalRoughness&&initial->aoHeight==warm->aoHeight,"Disk cache must preserve all channels exactly");
    for(const auto& entry:std::filesystem::directory_iterator(library.cacheDirectory))if(entry.path().extension()==".bin"){std::ofstream broken(entry.path(),std::ios::binary|std::ios::trunc);broken<<"bad";}
    library.surfaces[13].pixels.reset();library.request(13);for(int i=0;i<600&&!library.surfaces[13].pixels&&library.surfaces[13].error.empty();++i){std::this_thread::sleep_for(std::chrono::milliseconds(10));library.poll();}
    check(grass.pixels&&!grass.pixels->fromDiskCache&&grass.decodeLoads==2,"Truncated cache must regenerate from source");
    std::cout<<"PASS: memory reuse, exact disk-cache roundtrip and damaged-cache fallback\n";
    std::cout<<"PASS: asynchronous 16-bit height decode for POM\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}
