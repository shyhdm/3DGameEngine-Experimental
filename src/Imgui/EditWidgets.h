#pragma once
#include "Imgui/ParameterReset.h"
#include "Editor/EditorHistory.h"
#include <imgui_stdlib.h>
#include <array>
#include <algorithm>
namespace engine {
class EditWidgets final {
    template<int N,class T,class Draw> static bool value(T* p,Draw draw) {
        std::array<T,N> before;std::copy_n(p,N,before.begin());
        const bool changed=draw();
        if(changed){std::array<T,N> after;std::copy_n(p,N,after.begin());std::copy(before.begin(),before.end(),p);EditorHistory::touch();std::copy(after.begin(),after.end(),p);}
        return changed;
    }
public:
    static bool resetRequested(){return ParameterReset::requested();}
    // Combine normal edits and single-field resets before the caller validates
    // and commits the value. Use immediately around the widget that owns it.
    template<class T> static bool parameter(T& current,const T& initial,bool edited){
        return edited||resetOnRightClick(current,initial);
    }
    // Call immediately after drawing the corresponding item, even when it
    // was not edited. Record the old value before applying the reset.
    template<class T> static bool resetOnRightClick(T& current,const T& initial,Object* owner=nullptr){
        return ParameterReset::reset(current,initial,[&]{EditorHistory::touch(owner);});
    }
    static bool InputText(const char* l,std::string* p,ImGuiInputTextFlags f=0){const auto before=*p;const bool changed=ImGui::InputText(l,p,f);if(changed){auto after=std::move(*p);*p=before;EditorHistory::touch();*p=std::move(after);}return changed;}
    static bool Checkbox(const char* l,bool* p){return value<1>(p,[&]{return ImGui::Checkbox(l,p);});}
    static bool ColorEdit3(const char* l,float* p,ImGuiColorEditFlags f=0){return value<3>(p,[&]{return ImGui::ColorEdit3(l,p,f);});}
    static bool Combo(const char* l,int* p,const char* items,int height=-1){return value<1>(p,[&]{return ImGui::Combo(l,p,items,height);});}
    static bool DragFloat(const char* l,float* p,float speed=.1f,float lo=0,float hi=0,const char* fmt="%.3f",ImGuiSliderFlags f=0){return value<1>(p,[&]{return ImGui::DragFloat(l,p,speed,lo,hi,fmt,f);});}
    static bool DragFloat2(const char* l,float* p,float speed=.1f,float lo=0,float hi=0,const char* fmt="%.3f",ImGuiSliderFlags f=0){return value<2>(p,[&]{return ImGui::DragFloat2(l,p,speed,lo,hi,fmt,f);});}
    static bool DragFloat3(const char* l,float* p,float speed=.1f,float lo=0,float hi=0,const char* fmt="%.3f",ImGuiSliderFlags f=0){return value<3>(p,[&]{return ImGui::DragFloat3(l,p,speed,lo,hi,fmt,f);});}
    static bool DragInt(const char* l,int* p,float speed=1.f,int lo=0,int hi=0,const char* fmt="%d",ImGuiSliderFlags f=0){return value<1>(p,[&]{return ImGui::DragInt(l,p,speed,lo,hi,fmt,f);});}
    static bool SliderFloat(const char* l,float* p,float lo,float hi,const char* fmt="%.3f",ImGuiSliderFlags f=0){return value<1>(p,[&]{return ImGui::SliderFloat(l,p,lo,hi,fmt,f);});}
};
}
