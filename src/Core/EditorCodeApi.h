#pragma once
#include <cstdint>
// No engine objects, ImGui state, allocations or callbacks may be retained by editor code.
inline constexpr std::uint32_t EditorCodeAbi=2;
struct EditorField {
    const char* key;
    char label[256];
    float minimum,maximum,speed,width;
};
using EditorConfigureField=void (*)(EditorField*);
using EditorAbiFunction=std::uint32_t (*)();

using EditorPanelAction=bool (*)(void*,const char*);
using EditorDrawPanel=bool (*)(const char*,void*,EditorPanelAction);
