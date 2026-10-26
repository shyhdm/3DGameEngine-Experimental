#define NOMINMAX
#include "Scene/TerrainData.h"
#include "Core/RuntimeProbeProtocol.h"
#include "Rendering/TerrainSurfaceLibrary.h"
#include <iostream>
#include <thread>

using namespace engine;
static void check(bool value,const char* message){if(!value)throw std::runtime_error(message);}
int main(int argc,char** argv)try{
    check(argc==4,"Usage: tests <assets> <configuration assets> <optional map fixtures>");
    const std::filesystem::path assets=argv[1];auto& library=TerrainSurfaceLibrary::instance();library.initialize(argv[2]);
    check(library.error.empty()&&library.surfaces.size()==16,"All 16 Lua material entries must load");
    {
        auto& selected=library.surfaces[14];const auto& neighbor=library.surfaces[13];const auto neighborNormal=neighbor.normalStrength,neighborRoughness=neighbor.roughnessScale,neighborOffset=neighbor.roughnessOffset;
        check(selected.roughnessScale==1&&selected.roughnessOffset==0&&selected.normalStrength==1,"Lua material defaults preserve authored maps");
        selected.pom=true;selected.heightMeters*=2;check(std::abs(selected.effectiveNormalStrength()-2)<1e-5f,"Height doubles normal slopes");
        selected.tileMeters*=2;check(std::abs(selected.effectiveNormalStrength()-1)<1e-5f,"Proportional height and tiling preserve slopes");
        selected.normalStrength=.5f;check(std::abs(selected.effectiveNormalStrength()-.5f)<1e-5f,"Manual normal factor multiplies physical slopes");
        selected.pom=false;selected.heightMeters=2;check(selected.effectiveNormalStrength()==.5f,"POM off keeps manual normal strength");
        selected.pom=true;selected.tileMeters=.1f;selected.normalStrength=4;check(selected.effectiveNormalStrength()==16,"Extreme slope remains finite and bounded");
        selected.normalStrength=0;check(selected.effectiveNormalStrength()==0,"Manual zero remains flat while POM is enabled");selected.normalStrength=1;
        TerrainSurfaceLibrary::Surface noHeight;noHeight.pom=true;noHeight.referenceHeightMeters=0;check(noHeight.effectiveNormalStrength()==1,"Zero reference height remains finite");
        check(neighbor.normalStrength==neighborNormal&&neighbor.roughnessScale==neighborRoughness&&neighbor.roughnessOffset==neighborOffset,"Editing one layer preserves neighboring materials");
        selected.tileMeters=selected.referenceTileMeters;selected.heightMeters=selected.referenceHeightMeters;selected.pom=false;selected.normalStrength=1;
        auto valid=nlohmann::json::array({{{"name","Ground"},{"terrain",{{"layer",14},{"position",{0,0,0}},{"radius",2},{"roughness_scale",.2},{"roughness_offset",-.1},{"normal_strength",2},{"tile_meters",4}}}}});probe::materials(valid);
        auto invalid=valid;invalid[0]["terrain"]["normal_strength"]=5;bool rejected=false;try{probe::materials(invalid);}catch(const std::invalid_argument&){rejected=true;}check(rejected,"Probe rejects material values beyond UI bounds");
        std::cout<<"PASS: independent terrain materials, height/tiling slope coupling, bounded normals and probe validation\n";
    }
    {
        for(int size:{1,2,16,512}){
            std::vector<std::uint16_t> source(std::size_t(size)*size*2);
            for(std::size_t i=0;i<source.size()/2;++i){source[i*2]=std::uint16_t(i);source[i*2+1]=std::uint16_t((i*17497+7123)%65536);}
            const auto bounds=TerrainHeightBounds::build(source,size);
            for(const auto& level:bounds.levels){int block=size/level.size;
                for(int y=0;y<level.size;++y)for(int x=0;x<level.size;++x){std::uint16_t lo=65535,hi=0;
                    for(int j=0;j<block;++j)for(int i=0;i<block;++i){auto h=source[(std::size_t(y*block+j)*size+x*block+i)*2+1];lo=std::min(lo,h);hi=std::max(hi,h);}
                    auto q=(std::size_t(y)*level.size+x)*2;check(level.pixels[q]==lo&&level.pixels[q+1]==hi,"Every bounds cell must enclose exactly its original height footprint, excluding AO");}}
        }
        bool invalid=false;try{TerrainHeightBounds::build({},3);}catch(const std::invalid_argument&){invalid=true;}check(invalid,"Invalid height hierarchy input must fail");
        std::cout<<"PASS: conservative height min/max pyramid at every mip, 256-cell reduction, AO exclusion and invalid input\n";
    }
    for(auto& s:library.surfaces){s.file=assets/"Textures/terrain"/(s.id+".tex");TextureBundle bundle(s.file);auto m=bundle.manifest();check(m.at("assets")[0].at("id")==s.id,"Bundle ID must match Lua");for(const auto& [role,file]:m.at("assets")[0].at("maps").items()){auto bytes=bundle.bytes(m.at("assets")[0].at("path").get<std::string>()+"/"+file.get<std::string>());check(bytes.size()>8&&((bytes[0]==137&&bytes[1]==80)||(bytes[0]==255&&bytes[1]==216)),"All map entries must contain PNG or JPEG image data");}}
    std::cout<<"PASS: 16 bundles, all map roles (PNG/JPEG), CRC and Lua references\n";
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
    const auto warm=grass.pixels;check(warm&&warm->fromDiskCache&&grass.diskLoads==1,"Repeated load must use persistent decoded cache");check(initial->heightBounds.levels.back().pixels==warm->heightBounds.levels.back().pixels&&!warm->heightBounds.levels.empty(),"Cached decode rebuilds identical conservative bounds");check(initial->color==warm->color&&initial->normalRoughness==warm->normalRoughness&&initial->aoHeight==warm->aoHeight,"Disk cache must preserve all channels exactly");
    for(const auto& entry:std::filesystem::directory_iterator(library.cacheDirectory))if(entry.path().extension()==".bin"){std::ofstream broken(entry.path(),std::ios::binary|std::ios::trunc);broken<<"bad";}
    library.surfaces[13].pixels.reset();library.request(13);for(int i=0;i<600&&!library.surfaces[13].pixels&&library.surfaces[13].error.empty();++i){std::this_thread::sleep_for(std::chrono::milliseconds(10));library.poll();}
    check(grass.pixels&&!grass.pixels->fromDiskCache&&grass.decodeLoads==2,"Truncated cache must regenerate from source");
    std::cout<<"PASS: memory reuse, exact disk-cache roundtrip and damaged-cache fallback\n";
    auto& rocky=library.surfaces[14];check(rocky.id=="rocky_sand"&&rocky.tileMeters==2.f&&std::abs(rocky.heightMeters-.077f)<1e-6f,"Rocky Sand physical scale and stable layer ID");
    library.request(14);for(int i=0;i<600&&!rocky.pixels&&rocky.error.empty();++i){std::this_thread::sleep_for(std::chrono::milliseconds(10));library.poll();}
    check(rocky.error.empty()&&rocky.pixels&&rocky.pixels->color.size()==256*256*4&&rocky.pixels->normalRoughness.size()==256*256*4&&rocky.pixels->aoHeight.size()==256*256*2,"WIC must decode all five JPEG roles");
    std::cout<<"PASS: Rocky Sand JPEG color/normal/roughness/AO/height decode and 2m/0.077m metadata\n";
    auto& beach=library.surfaces[15];check(beach.id=="spongebob_beach"&&beach.name=="海绵宝宝海滩","Beach must append at stable layer 15 with explicit name");
    check(beach.hasColorMap&&beach.hasNormalMap&&beach.hasRoughnessMap&&!beach.hasHeightMap&&!beach.hasAOMap,"Beach uses exactly three authored maps");
    check(!beach.pom&&beach.heightMeters==0&&beach.normalStrength==.25f&&beach.tileMeters==4,"Cartoon sand must use weak normals and no displacement");
    library.request(15);for(int i=0;i<600&&!beach.pixels&&beach.error.empty();++i){std::this_thread::sleep_for(std::chrono::milliseconds(10));library.poll();}
    check(beach.error.empty()&&beach.pixels&&beach.pixels->normalRoughness.size()==256*256*4,"Beach PNG maps must decode through engine WIC loader");
    double roughness=0;for(std::size_t i=0;i<256*256;++i){roughness+=beach.pixels->normalRoughness[i*4+3];check(beach.pixels->normalRoughness[i*4+2]>128,"Beach normals point toward positive Z");check(beach.pixels->aoHeight[i*2]==65535&&beach.pixels->aoHeight[i*2+1]==beach.pixels->aoHeight[1]&&std::abs(int(beach.pixels->aoHeight[i*2+1])-32768)<=257,"Compatibility AO and height remain neutral");}
    check(roughness/(256*256)>200,"Beach roughness stays matte");
    std::cout<<"PASS: SpongeBob beach stable layer, PNG decode, matte roughness, weak normals and neutral compatibility channels\n";
    for(int c=0;c<36;++c){
        TerrainSurfaceLibrary fixture;fixture.initialize(std::filesystem::path(argv[3])/std::to_string(c));check(fixture.error.empty()&&fixture.surfaces.size()==1,"Optional-map fixture initializes");
        auto& surface=fixture.surfaces[0];const int mask=c<32?c:(c==32||c==33)?0:31;const bool height=(mask&16)&&c!=34;
        check(surface.hasColorMap==bool(mask&1)&&surface.hasNormalMap==bool(mask&2)&&surface.hasRoughnessMap==bool(mask&4)&&surface.hasAOMap==bool(mask&8)&&surface.hasHeightMap==height,"Capabilities follow actual ZIP members and authored height metadata");
        surface.pom=true;check(surface.pomEnabled()==height,"Saved/manual POM cannot enable absent height");
        fixture.request(0);for(int i=0;i<600&&!surface.pixels&&surface.error.empty();++i){std::this_thread::sleep_for(std::chrono::milliseconds(10));fixture.poll();}
        if(c==35){check(!surface.error.empty()&&!surface.pixels,"Present but corrupt map must report an error");continue;}
        check(surface.error.empty()&&surface.pixels,"All missing-map combinations must decode");const auto pixels=surface.pixels;
        for(std::size_t i=0;i<256*256;++i){
            check(pixels->color[i*4]==((mask&1)?80:255),"Missing color defaults to white");
            check(pixels->normalRoughness[i*4]==128&&pixels->normalRoughness[i*4+1]==128&&pixels->normalRoughness[i*4+2]==255,"Missing normal stays flat");
            check(pixels->normalRoughness[i*4+3]==((mask&4)?128:255),"Missing roughness stays rough");
            check(std::abs(int(pixels->aoHeight[i*2])-((mask&8)?200*257:65535))<=257,"Missing AO does not darken");
            check(std::abs(int(pixels->aoHeight[i*2+1])-(height?192*257:32768))<=257,"Missing height remains flat");
        }
        surface.pixels.reset();fixture.request(0);for(int i=0;i<600&&!surface.pixels&&surface.error.empty();++i){std::this_thread::sleep_for(std::chrono::milliseconds(10));fixture.poll();}
        check(surface.pixels&&surface.pixels->fromDiskCache&&surface.pixels->normalRoughness==pixels->normalRoughness&&surface.pixels->aoHeight==pixels->aoHeight,"Missing-map defaults survive disk cache");
        if(c==0){
            const auto config=std::filesystem::path(argv[3])/"0/Scripts/Config/TerrainTextures.lua";
            auto save=[&](const std::string& text){std::ofstream file(config,std::ios::binary|std::ios::trunc);file<<text;file.close();const auto t=std::filesystem::last_write_time(config);std::filesystem::last_write_time(config,t+std::chrono::seconds(1));};
            auto poll=[](){for(int i=0;i<24;++i){LiveFiles::poll();std::this_thread::sleep_for(std::chrono::milliseconds(50));}};
            surface.tileMeters=17;surface.roughnessOffset=.12f;const auto resident=surface.pixels;const auto starts=surface.loadStarts;
            save("return {textures={{id='fixture',name='海绵宝宝海滩',tile_meters=99}}}");poll();
            check(surface.name=="海绵宝宝海滩","Configuration name change must refresh through LiveFiles");
            check(surface.tileMeters==17&&surface.roughnessOffset==.12f&&surface.pixels==resident&&surface.loadStarts==starts,"Name refresh preserves edited material parameters, resident pixels and load counts");
            save("return {textures={{id='fixture',name='partly changed'},{id='wrong',name='invalid'}}}");poll();
            check(surface.name=="海绵宝宝海滩"&&!LiveFiles::error().empty(),"Invalid layer edits retain all previous names");
            save("return {textures={{id='fixture',name='Recovered'}}}");poll();check(surface.name=="Recovered"&&LiveFiles::error().empty(),"Valid save recovers after a failed hot update");
        }

    }
    std::cout<<"PASS: live name refresh, retained material/GPU residency, invalid update rollback and recovery\n";
    std::cout<<"PASS: all 32 map subsets, absent manifest maps, missing ZIP entries, height opt-out, corrupt image errors and cache roundtrips\n";
    std::cout<<"PASS: asynchronous 16-bit height decode for POM\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}
