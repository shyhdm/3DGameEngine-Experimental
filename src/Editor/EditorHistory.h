#pragma once
#include "Editor/EditorState.h"
#include <imgui.h>
#include <imgui_internal.h>
#include <functional>

namespace engine {
// One shared timeline for editor parameters and scene lifecycle changes.
class EditorHistory final {
public:
    struct Change {std::string key;std::function<void()> undo,redo;int priority=10;bool isolated=false;};
    void beginFrame(Scene* scene) {
        const auto identity=scene?scene->editorIdentity():0;
        if(scene!=scene_||identity!=sceneIdentity_){clear();scene_=scene;sceneIdentity_=identity;}
        current_=this;frame_.clear();startActive_=ImGui::GetActiveID();
    }
    void shortcuts(bool blocked=false) {
        constexpr auto flags=ImGuiInputFlags_RouteGlobal|ImGuiInputFlags_RouteOverActive|ImGuiInputFlags_RouteOverFocused;
        const bool redoKey=ImGui::Shortcut(ImGuiMod_Ctrl|ImGuiMod_Shift|ImGuiKey_Z,flags);
        const bool undoKey=ImGui::Shortcut(ImGuiMod_Ctrl|ImGuiKey_Z,flags);
        if(!blocked&&(redoKey||undoKey)) {
            ImGui::ClearActiveID();
            // InputText normally reapplies its deactivated buffer next draw; that would overwrite restored text.
            ImGui::GetCurrentContext()->InputTextDeactivatedState.ID=0;
            mergeId_=0;if(redoKey)redo();else undo();
        }
    }
    void endFrame() {
        const auto active=ImGui::GetActiveID();const auto editId=active?active:startActive_;
        if(!frame_.empty()) {
            if(cursor_<entries_.size())entries_.erase(entries_.begin()+cursor_,entries_.end());
            const bool isolated=std::any_of(frame_.begin(),frame_.end(),[](const auto& c){return c.isolated;});
            const bool previousIsolated=!entries_.empty()&&std::any_of(entries_.back().begin(),entries_.back().end(),[](const auto& c){return c.isolated;});
            const bool merge=!isolated&&!previousIsolated&&editId&&mergeId_==editId&&cursor_==entries_.size()&&!entries_.empty();
            if(!merge)entries_.push_back({});
            auto& changes=entries_.back();
            for(auto& change:frame_) {
                auto it=std::find_if(changes.begin(),changes.end(),[&](const auto& c){return c.key==change.key;});
                if(it==changes.end())changes.push_back(std::move(change));else it->redo=std::move(change.redo);
            }
            std::stable_sort(changes.begin(),changes.end(),[](const auto& a,const auto& b){return a.priority<b.priority;});
            if(entries_.size()>128)entries_.erase(entries_.begin());cursor_=entries_.size();error_.clear();
            mergeId_=isolated?0:active;
        } else if(active!=mergeId_||!active) {
            // Activation alone does not associate a control with the previous history entry.
            mergeId_=0;
        }
        frame_.clear();current_=nullptr;
    }
    template<class T,class Apply> static void record(std::string key,const T& before,const T& after,Apply apply,int priority=10,bool isolated=false) {
        if(!current_||current_->applying_)return;
        current_->frame_.push_back({std::move(key),[before,apply]{apply(before);},[after,apply]{apply(after);},priority,isolated});
    }
    static void recordScene(Scene& scene,const EditorState::SceneData& before,const EditorState::SceneData& after) {
        std::vector<Object::Id> ids;for(const auto& [id,o]:before.objects)ids.push_back(id);for(const auto& [id,o]:after.objects)if(!before.objects.contains(id))ids.push_back(id);
        bool changed=false;
        for(auto id:ids) {
            std::optional<EditorState::ObjectData> a,b;
            if(auto it=before.objects.find(id);it!=before.objects.end())a=it->second;
            if(auto it=after.objects.find(id);it!=after.objects.end())b=it->second;
            if(a&&b&&a->key==b->key)continue;
            const bool structural=!a||!b||bool(a->assembly)!=bool(b->assembly)||
                (a->assembly&&b->assembly&&a->assembly->parts.size()!=b->assembly->parts.size());
            changed=true;record("object:"+std::to_string(id),a,b,[&scene,id](const auto& value){EditorState::restoreObject(scene,id,value);},10,structural);
        }
        if(changed) {
            EditorState::SceneData a,b;
            a.selected=before.selected;a.node=before.node;a.activeCamera=before.activeCamera;a.activeLight=before.activeLight;
            b.selected=after.selected;b.node=after.node;b.activeCamera=after.activeCamera;b.activeLight=after.activeLight;
            record("selection",a,b,[&scene](const auto& s){EditorState::restoreSelection(scene,s);},100);
        }
    }
    bool canUndo()const{return cursor_>0;}
    bool canRedo()const{return cursor_<entries_.size();}
    bool undo(){return apply(false);}
    bool redo(){return apply(true);}
    void clear(){entries_.clear();frame_.clear();cursor_=0;mergeId_=0;error_.clear();}
    const std::string& error()const{return error_;}
private:
    inline static EditorHistory* current_=nullptr;
    Scene* scene_=nullptr;std::uint64_t sceneIdentity_=0;
    std::vector<std::vector<Change>> entries_;std::vector<Change> frame_;
    std::size_t cursor_=0;ImGuiID startActive_=0,mergeId_=0;bool applying_=false;std::string error_;
    bool apply(bool forward) {
        if(forward?!canRedo():!canUndo())return false;
        applying_=true;
        try {
            const auto index=forward?cursor_:cursor_-1;
            for(const auto& change:entries_[index]){if(forward)change.redo();else change.undo();}
            cursor_=forward?cursor_+1:cursor_-1;mergeId_=0;error_.clear();applying_=false;return true;
        }catch(const std::exception& e){error_=e.what();applying_=false;return false;}
    }
};
}
