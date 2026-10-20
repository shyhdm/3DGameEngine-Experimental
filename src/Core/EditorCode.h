#pragma once
#include "Core/EditorCodeApi.h"
#include <cmath>
#include <cstdio>
#include <type_traits>
namespace engine {
class EditorCode {
public:
    inline static void* owner=nullptr;
    inline static void (*configure)(void*,EditorField*)=nullptr;
    inline static bool (*draw)(void*,const char*,void*,EditorPanelAction)=nullptr;
    template<class Action> static bool panel(const char* name,Action&& action) {
        if(!draw)return false;
        return draw(owner,name,const_cast<void*>(static_cast<const void*>(&action)),[](void* context,const char* key){return (*static_cast<std::remove_reference_t<Action>*>(context))(key);});
    }
    static EditorField field(const char* key,float minimum=0,float maximum=0,float speed=.01f) {
        EditorField value{key,{},minimum,maximum,speed,.60f};
        std::snprintf(value.label,sizeof(value.label),"%s",key);
        const auto fallback=value;
        if(configure)configure(owner,&value);
        value.label[sizeof(value.label)-1]=0;
        if(!std::isfinite(value.minimum)||!std::isfinite(value.maximum)||!std::isfinite(value.speed)||!std::isfinite(value.width)||value.speed<0||value.width<=0||value.width>1)return fallback;
        return value;
    }
};
}
