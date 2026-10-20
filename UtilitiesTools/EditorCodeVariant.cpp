#include "Core/EditorCodeApi.h"
#include <cstring>
#include <cstdio>
extern "C" __declspec(dllexport) std::uint32_t EditorGetAbi(){return EditorCodeAbi;}
extern "C" __declspec(dllexport) void EditorConfigure(EditorField* field){
 field->maximum=77;
 if(std::strcmp(field->key,"presentation/MaterialEditor/SliderFloat/金属度/maximum/1")==0)field->minimum=.75f;
 if(std::strcmp(field->key,"presentation/SettingsPanel/text/Setting###Settings")==0)std::snprintf(field->label,sizeof(field->label),"%s","Renamed settings");
}
extern "C" __declspec(dllexport) bool EditorDraw(const char*,void*,EditorPanelAction){return false;}
