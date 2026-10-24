#pragma once
#include <cstdint>
#include <vector>
namespace engine {
struct RayTextureImage {uint64_t source=0;int width=0,height=0,levels=0;std::vector<std::vector<uint8_t>> mips;};
}