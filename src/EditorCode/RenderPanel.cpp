#include "Imgui/RenderConfig.h"
#include <type_traits>
static_assert(std::is_trivially_copyable_v<engine::RenderSettings>);
bool EditorDrawRenderPanel(const char* panel,void* context) {
    const bool render=std::strcmp(panel,"renderConfig.draw")==0;
    if(!render&&std::strcmp(panel,"renderConfig.lighting")!=0)return false;
    if(!context)return false;
    auto& request=*static_cast<EditorRenderPanelRequest*>(context);
    if(request.version!=1||request.settingsSize!=sizeof(engine::RenderSettings)||!request.settings||!request.imguiContext||!request.imguiVersion||std::strcmp(request.imguiVersion,IMGUI_VERSION)!=0||!request.allocate||!request.release)
        return false;
    // ImGui documents this setup for DLLs with separate heaps/globals. Use the
    // runtime's context and allocator; never leave pointers into this DLL in it.
    struct Borrow {
        ImGuiContext* previous=ImGui::GetCurrentContext();
        ImGuiMemAllocFunc allocate;ImGuiMemFreeFunc release;void* user;
        Borrow(EditorRenderPanelRequest& r){
            ImGui::GetAllocatorFunctions(&allocate,&release,&user);
            ImGui::SetAllocatorFunctions(r.allocate,r.release,r.allocatorUser);
            ImGui::SetCurrentContext(static_cast<ImGuiContext*>(r.imguiContext));
            engine::EditorCode::owner=r.owner;engine::EditorCode::configure=r.configure;
        }
        ~Borrow(){engine::EditorCode::owner=nullptr;engine::EditorCode::configure=nullptr;ImGui::SetCurrentContext(previous);ImGui::SetAllocatorFunctions(allocate,release,user);}
    } borrow(request);
    auto& settings=*static_cast<engine::RenderSettings*>(request.settings);
    if(render)engine::RenderConfig::draw(settings,request.maximumLineWidth,request.hardware,request.rayStatus?request.rayStatus:"",[&]{return request.detectHardware?request.detectHardware(request.detectUser):request.hardware;},request.state);
    // Older runtimes may still request the retired standalone lighting section.
    return true;
}
