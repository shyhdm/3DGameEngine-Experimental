#pragma once
#include <imgui.h>
#include <imgui_internal.h>
namespace engine {
// Keep the player's raw Input events while excluding them from editor widgets.
class PlayerMouseInput final {
public:
 void prepare(bool captured){
  auto& io=ImGui::GetIO();discard_=captured||captured_;
  constexpr auto mask=ImGuiConfigFlags_NoMouse|ImGuiConfigFlags_NoMouseCursorChange;
  if(captured&&!captured_){savedFlags_=io.ConfigFlags&mask;ImGui::ClearActiveID();}
  if(captured)io.ConfigFlags|=mask;
  else if(captured_)io.ConfigFlags=(io.ConfigFlags&~mask)|savedFlags_;
  captured_=captured;
 }
 void filterEvents(){
  if(!discard_)return;auto& queue=ImGui::GetCurrentContext()->InputEventsQueue;
  for(int i=queue.Size-1;i>=0;--i){const auto type=queue[i].Type;if(type==ImGuiInputEventType_MousePos||type==ImGuiInputEventType_MouseWheel||type==ImGuiInputEventType_MouseButton||type==ImGuiInputEventType_MouseViewport)queue.erase(queue.Data+i);}
  ImGui::GetIO().ClearInputMouse();
 }
 void finish(){if(captured_)ImGui::GetIO().ClearInputMouse();}
private:
 bool captured_=false,discard_=false;ImGuiConfigFlags savedFlags_=0;
};
}
