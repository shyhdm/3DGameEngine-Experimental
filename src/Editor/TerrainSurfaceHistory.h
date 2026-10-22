#pragma once
#include "Editor/EditorHistory.h"
#include "Rendering/TerrainSurfaceLibrary.h"

namespace engine {
// Material parameters live in the shared library, outside object checkpoints.
class TerrainSurfaceHistory final {
public:
    struct State {
        float tileMeters,heightMeters,roughnessScale,roughnessOffset,normalStrength;
        bool pom;
    };
    static State capture(const TerrainSurfaceLibrary::Surface& surface) {
        return {surface.tileMeters,surface.heightMeters,surface.roughnessScale,
                surface.roughnessOffset,surface.normalStrength,surface.pom};
    }
    static void record(const TerrainSurfaceLibrary::Surface& surface,const State& before) {
        recordValue(surface,"tile_meters",before.tileMeters,&TerrainSurfaceLibrary::Surface::tileMeters);
        recordValue(surface,"height_meters",before.heightMeters,&TerrainSurfaceLibrary::Surface::heightMeters);
        recordValue(surface,"roughness_scale",before.roughnessScale,&TerrainSurfaceLibrary::Surface::roughnessScale);
        recordValue(surface,"roughness_offset",before.roughnessOffset,&TerrainSurfaceLibrary::Surface::roughnessOffset);
        recordValue(surface,"normal_strength",before.normalStrength,&TerrainSurfaceLibrary::Surface::normalStrength);
        recordValue(surface,"pom",before.pom,&TerrainSurfaceLibrary::Surface::pom);
    }
private:
    template<class T> static void recordValue(const TerrainSurfaceLibrary::Surface& surface,const char* name,
                                               T before,T TerrainSurfaceLibrary::Surface::* member) {
        const T after=surface.*member;
        if(before==after)return;
        const auto id=surface.id;
        EditorHistory::record("terrain-surface:"+id+":"+name,before,after,[id,member](T restored){
            // Resolve the stable material ID again: never retain a vector element pointer.
            auto& surfaces=TerrainSurfaceLibrary::instance().surfaces;
            const auto found=std::find_if(surfaces.begin(),surfaces.end(),[&](const auto& candidate){return candidate.id==id;});
            if(found!=surfaces.end())(*found).*member=restored;
        });
    }
};
}
