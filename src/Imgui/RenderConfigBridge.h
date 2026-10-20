#pragma once
#ifdef _WIN32
#include "Core/EditorCode.h"
#include "Core/EditorRenderPanelApi.h"
#include "Rendering/Graphics/RenderSettings.h"
#include "Rendering/OpenGL.h"
#include <imgui.h>
#include <functional>
namespace engine {
class RenderConfig final {
    inline static EditorRenderPanelState state_{};
    static void drawPanel(const char* name,RenderSettings& settings,bool hardware,const std::string& status,const std::function<bool()>& detect) {
        if(!EditorCode::draw)return;
        EditorRenderPanelRequest request;
        request.settingsSize=sizeof(settings);request.settings=&settings;
        request.imguiContext=ImGui::GetCurrentContext();request.imguiVersion=IMGUI_VERSION;
        ImGui::GetAllocatorFunctions(&request.allocate,&request.release,&request.allocatorUser);
        request.owner=EditorCode::owner;request.configure=EditorCode::configure;
        request.hardware=hardware;request.rayStatus=status.c_str();request.state=&state_;
        if(detect){request.detectUser=const_cast<void*>(static_cast<const void*>(&detect));request.detectHardware=[](void* user){return (*static_cast<const std::function<bool()>*>(user))();};}
        if(settings.wireframe){GLfloat range[2]{1,1};glGetFloatv(0x846E,range);request.maximumLineWidth=range[1];}
        if(!EditorCode::draw(EditorCode::owner,name,&request,nullptr))ImGui::TextUnformatted("界面模块版本不匹配，请等待引擎更新完成。");
    }
public:
    static void draw(RenderSettings& settings){drawPanel("renderConfig.draw",settings,false,{},{});}
    static void drawLighting(RenderSettings& settings,bool hardware=false,const std::string& status={},const std::function<bool()>& detect={}){drawPanel("renderConfig.lighting",settings,hardware,status,detect);}
};
}
#else
#include "Imgui/RenderConfig.h"
#endif
