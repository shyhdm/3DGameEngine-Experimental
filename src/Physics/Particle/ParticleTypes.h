#pragma once
#include <glm/vec3.hpp>
#include <string_view>
#include <span>
namespace engine::particles {
class ParticleManager;
inline constexpr unsigned DefaultLimit=1000000;
inline constexpr unsigned IndexCapacity=1u<<23; // CouplingKernel packs 23 + 4 + 4 bits.
enum class Species { Water, Sand };
struct MaterialType {Species species;bool solid;const char* id;const char* label;float radius;};
inline constexpr MaterialType materials[]={
    {Species::Water,false,"water","水体",.1f},
    {Species::Sand,true,"sand","沙子",1.f/6.f}
};
inline constexpr auto& defaultMaterial(bool solid){return materials[solid?1:0];}
inline constexpr const MaterialType* findMaterial(Species species){
    for(auto& m:materials)if(m.species==species)return &m;
    return nullptr;
}
struct Seed {glm::vec3 position,velocity{};};
enum class Source { Generator, Launcher, Code, Probe };
}
