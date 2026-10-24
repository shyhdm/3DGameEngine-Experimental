#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <optional>
namespace engine {
inline std::optional<std::array<std::uint8_t,4>> uniformTerrainWeight(std::span<const std::uint8_t> pixels){
    if(pixels.empty()||pixels.size()%4)return {};
    std::array<std::uint8_t,4> value{pixels[0],pixels[1],pixels[2],pixels[3]};
    for(std::size_t i=4;i<pixels.size();++i)if(pixels[i]!=value[i%4])return {};
    return value;
}
} // namespace engine
