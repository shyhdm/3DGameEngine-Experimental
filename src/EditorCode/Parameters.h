#include "Core/EditorCodeApi.h"
#include <cstring>
#ifdef _WIN32
#define EDITOR_EXPORT extern "C" __declspec(dllexport)
#else
#define EDITOR_EXPORT extern "C"
#endif
EDITOR_EXPORT std::uint32_t EditorGetAbi(){return EditorCodeAbi;}
// This C++ module can be replaced while the engine, scene and physics keep running.
// Change labels, ranges, drag speeds and width here. Do not change existing object values.
bool EditorConfigurePresentation(EditorField* field);
EDITOR_EXPORT void EditorConfigure(EditorField* field) {
    if(EditorConfigurePresentation(field))return;
    auto& p=*field;
    p.width=.60f;
    const auto is=[&](const char* key){return std::strcmp(p.key,key)==0;};
    const auto range=[&](float lo,float hi,float speed){p.minimum=lo;p.maximum=hi;p.speed=speed;};
    // Camera parameters.
    if(is("偏航（度）"))range(-360,360,.5f);
    else if(is("俯仰（度）"))range(-89,89,.5f);
    else if(is("视野（度）"))range(1,120,.1f);
    else if(is("移动速度（米/秒）"))range(0,10000,.1f);
    // Near/far and cone-angle limits depend on the object: preserve supplied limits.
    else if(is("近裁剪"))p.speed=.01f;
    else if(is("远裁剪"))p.speed=1.f;
    else if(is("光源方位（度）")||is("光源仰角（度）"))p.speed=.5f;
    else if(is("范围"))range(0,100000,.1f);
    // Shared rigid/soft-body parameter editing rules. These are not material defaults.
    else if(is("质量（kg）"))range(.001f,1000000,.1f);
    else if(is("线性阻尼")||is("角阻尼")||is("弹性阻尼"))range(0,1000,.01f);
    else if(is("静摩擦")||is("动摩擦"))range(0,1000,.01f);
    else if(is("恢复系数"))range(0,1,.01f);
    else if(is("硬度"))range(.001f,10,.005f);
    else if(is("泊松比"))range(0,.49f,.01f);
    // Example label change: if(is("质量（kg）")) std::strcpy(p.label,"Mass (kg)");
}
