#pragma once
#include <cstddef>
namespace engine {
inline constexpr int TerrainMinimumResolution=17;
inline constexpr int TerrainMaximumResolution=2049;
inline constexpr int TerrainMaximumIntervals=TerrainMaximumResolution-1;
inline constexpr std::size_t TerrainMaximumSamples=std::size_t(TerrainMaximumResolution)*TerrainMaximumResolution;
}
