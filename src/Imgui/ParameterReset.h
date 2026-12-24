#pragma once
#include <imgui.h>

namespace engine {
// Shared by the runtime and the separately loaded render panel. The caller
// supplies the typed default and owns validation, history and side effects.
class ParameterReset final {
    static bool equal(const ImVec2& a,const ImVec2& b){return a.x==b.x&&a.y==b.y;}
    static bool equal(const ImVec4& a,const ImVec4& b){return a.x==b.x&&a.y==b.y&&a.z==b.z&&a.w==b.w;}
    template<class T> static bool equal(const T& a,const T& b){return a==b;}
public:
    static bool requested(){return ImGui::IsItemClicked(ImGuiMouseButton_Right);}
    template<class T,class Before> static bool reset(T& value,const T& initial,Before before){
        if(!requested()||equal(value,initial))return false;
        before();
        value=initial;
        return true;
    }
    // Call around the widget itself so right clicks use the normal commit path.
    template<class T> static bool edit(T& value,const T& initial,bool edited=false){
        return edited||reset(value,initial,[]{});
    }
};
}
