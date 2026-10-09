#pragma once
#include <filesystem>
#include <string_view>
namespace engine::ShaderAssets {
// All consumers receive the Shaders root, not a pass-specific subdirectory.
inline std::filesystem::path rootFromLighting(const std::filesystem::path& file){return file.parent_path().parent_path();}
inline std::filesystem::path lighting(const std::filesystem::path& root){return root/"Raster"/"StandardLighting.glsl";}
inline std::filesystem::path rayBinary(const std::filesystem::path& root,std::string_view name){
    const auto category=name.starts_with("RayProbe")||name.starts_with("RayWorld")?"GI":"Tracing";
    return root/"RayTracing"/"Compiled"/category/name;
}
} // namespace engine::ShaderAssets
