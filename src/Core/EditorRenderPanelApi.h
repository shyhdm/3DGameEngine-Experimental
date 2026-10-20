#pragma once
#include "Core/EditorCodeApi.h"
#include <cstddef>
// Borrowed only for a synchronous draw. Scene ownership stays in the runtime.
struct EditorRenderPanelState {
    int pendingCascadeCount=3;
    bool editingCascadeCount=false;
};
struct EditorRenderPanelRequest {
    unsigned version=1;
    std::size_t settingsSize=0;
    void* settings=nullptr;
    void* imguiContext=nullptr;
    const char* imguiVersion=nullptr;
    void* (*allocate)(std::size_t,void*)=nullptr;
    void (*release)(void*,void*)=nullptr;
    void* allocatorUser=nullptr;
    void* owner=nullptr;
    void (*configure)(void*,EditorField*)=nullptr;
    bool hardware=false;
    const char* rayStatus="";
    void* detectUser=nullptr;
    bool (*detectHardware)(void*)=nullptr;
    float maximumLineWidth=1;
    EditorRenderPanelState* state=nullptr;
};
