#pragma once
#include "Scene/Scene.h"
#include "Scene/Prefab.h"
#include <imgui.h>
#include <array>

namespace engine {
class PrefabPanel final {
public:
    void draw(Scene* scene) {
        if(!scene) { ImGui::TextUnformatted("No active scene."); return; }
        ImGui::InputFloat3("Position",&position_.x);
        ImGui::DragFloat("Size",&size_,.05f,.1f,10.0f);
        for(const auto& prefab:Prefab::all()) {
            if(ImGui::Button(prefab.name,ImVec2(-1,0))) {
                try {
                    auto* object=scene->spawnPrefab(prefab.name,position_,size_);
                    if(object) { scene->selectObject(object); error_.clear(); }
                    else error_="This scene does not support prefabs.";
                } catch(const std::exception& e) { error_=e.what(); }
            }
        }
        if(!error_.empty()) ImGui::TextWrapped("%s",error_.c_str());
        if(ImGui::TreeNode("Lua")) {
            ImGui::InputTextWithHint("Script path","Empty = current scene script",path_.data(),path_.size());
            if(ImGui::Button("Load / Reload")) {
                try { scene->loadScript(std::filesystem::u8path(path_.data())); error_.clear(); }
                catch(const std::exception& e) { error_=e.what(); }
            }
            ImGui::SameLine();
            if(ImGui::Button("Stop")) scene->stopScript();
            ImGui::TextWrapped("on_start() / on_update(dt)");
            if(!scene->scriptError().empty()) ImGui::TextWrapped("%s",scene->scriptError().c_str());
            ImGui::TreePop();
        }
    }
private:
    glm::vec3 position_{0,5,0};
    float size_=1;
    std::array<char,1024> path_{};
    std::string error_;
};
} // namespace engine
