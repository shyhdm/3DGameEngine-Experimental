#include "Core/EditorCodeApi.h"
#include "Scene/TerrainResolutionLimits.h"
#include <cstring>
#include <cstdio>
#include <string_view>
#include <unordered_map>
namespace {
struct Rule {const char* key;const char* text;float number;};
const Rule rules[]={
#include "Presentation/CameraProperties.inl"
#include "Presentation/CollisionEditor.inl"
#include "Presentation/DebugPanel.inl"
#include "Presentation/DrawCallsPanel.inl"
#include "Presentation/EditorConfig.inl"
#include "Presentation/LightProperties.inl"
#include "Presentation/MaterialEditor.inl"
#include "Presentation/MeshProperties.inl"
#include "Presentation/MouseTools.inl"
#include "Presentation/ObjectPanels.inl"
#include "Presentation/PhysicsConfig.inl"
#include "Presentation/PrefabPhysicsEditor.inl"
#include "Presentation/PrefabPreview.inl"
#include "Presentation/PrefabPanel.inl"
#include "Presentation/ProfilerPanel.inl"
#include "Presentation/RenderConfig.inl"
#include "Presentation/RigidBodyProperties.inl"
#include "Presentation/ScaleEditor.inl"
#include "Presentation/ScenePanel.inl"
#include "Presentation/SettingsPanel.inl"
#include "Presentation/SoftBodyProperties.inl"
#include "Presentation/TerrainPanel.inl"
};
}
bool EditorConfigurePresentation(EditorField* field) {
    if(std::strncmp(field->key,"presentation/",13)!=0)return false;
    static const auto index=[]{
        std::unordered_map<std::string_view,const Rule*> result;
        for(const auto& rule:rules)result.emplace(rule.key,&rule);
        return result;
    }();
    const auto found=index.find(field->key);
    if(found==index.end())return true;
    const auto& rule=*found->second;
    if(rule.text) {
        if(std::strlen(rule.text)<sizeof(field->label))std::snprintf(field->label,sizeof(field->label),"%s",rule.text);
    } else field->minimum=rule.number;
    return true;
}

