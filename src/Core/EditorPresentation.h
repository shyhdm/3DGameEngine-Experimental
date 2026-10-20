#pragma once
#include "Core/EditorCode.h"
#include <cstring>
#include <limits>
#include <string>
namespace engine {
// Values are copied across the DLL boundary. Neither side retains the other's strings.
class EditorPresentation {
public:
    static std::string text(const char* key,const char* fallback) {
        EditorField field{key,{},0,0,0,.6f};
        if(std::strlen(fallback)>=sizeof(field.label))return fallback;
        std::snprintf(field.label,sizeof(field.label),"%s",fallback);
        if(EditorCode::configure)EditorCode::configure(EditorCode::owner,&field);
        if(!std::memchr(field.label,0,sizeof(field.label)))return fallback;
        return field.label;
    }
    static std::string label(const char* key,const char* fallback) {
        auto displayed=text(key,fallback);
        // Keep the original ImGui identity, including explicitly named windows.
        // Renaming must not lose active edits, collapse state, selection or docking.
        if(displayed==fallback)return displayed;
        auto delimiter=displayed.find("##");
        if(delimiter!=std::string::npos)displayed.resize(delimiter);
        const char* identity=std::strstr(fallback,"###");
        return displayed+"###"+(identity?identity+3:fallback);
    }
    template<class T> static T number(const char* key,T fallback) {
        static_assert(std::is_arithmetic_v<T>);
        EditorField field{key,{},static_cast<float>(fallback),0,0,.6f};
        if(EditorCode::configure)EditorCode::configure(EditorCode::owner,&field);
        const double value=field.minimum;
        if(!std::isfinite(value)||value<double(std::numeric_limits<T>::lowest())||value>double(std::numeric_limits<T>::max()))return fallback;
        if constexpr(std::is_integral_v<T>)if(std::trunc(value)!=value)return fallback;
        return static_cast<T>(value);
    }
};
}
