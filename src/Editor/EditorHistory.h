#pragma once
#include "Editor/EditorState.h"
#include <imgui.h>
#include <imgui_internal.h>
#include <functional>
#include <type_traits>

namespace engine {
// One shared timeline for editor parameters and scene lifecycle changes.
class EditorHistory final {
public:
    struct Change {std::string key;std::function<void()> undo,redo;int priority=10;bool isolated=false;bool persistent=false;Object::Id spawned=0;std::uint64_t birthStep=0;};
    void beginFrame(Scene* scene) {
        const auto identity=scene?scene->editorIdentity():0;
        if(scene!=scene_||identity!=sceneIdentity_){clearScene();scene_=scene;sceneIdentity_=identity;}
        current_=this;frame_.clear();touched_.clear();initialIds_.clear();
        if(scene){selectionBefore_=selection(*scene);for(const auto& o:scene->objects())initialIds_.push_back(o->id());std::sort(initialIds_.begin(),initialIds_.end());}
        startActive_=ImGui::GetActiveID();
        // Viewport input runs after the panel. Commit completed gestures before
        // processing shortcuts or new panel edits on the following frame.
        auto pending=std::move(pending_);pending_.clear();
        for(auto& edit:pending)if(scene&&edit.identity==identity){
            recordScene(*scene,edit.before,edit.after,edit.source,edit.step);
            for(auto& change:frame_)change.isolated=true;
            // Merge only a newly spawned piece breaking again in the immediate
            // collision cascade. A new grab or intervening edit is a boundary.
            bool cascade=false;
            if(edit.source&&!edit.grab&&cursor_==entries_.size()&&!entries_.empty()){
                for(const auto& change:entries_.back())
                    if(change.spawned==edit.source&&edit.step>=change.birthStep&&edit.step-change.birthStep<=12){
                        cascade=true;break;
                    }
            }
            endFrame(cascade);current_=this;
        }
    }
    // Consume only this probe object's queued edits, never user history.
    void collectProbe(Scene& scene,Object::Id root,bool replay){
        scene_=&scene;sceneIdentity_=scene.editorIdentity();
        auto belongs=[root](const auto& data){
            return !data.objects.empty()&&std::all_of(data.objects.begin(),data.objects.end(),[root](const auto& item){
                return item.first==root||item.second.fractureOrigin==root;
            });
        };
        std::vector<PendingInteraction> edits;
        std::erase_if(pending_,[&](auto& edit){
            if(edit.identity!=sceneIdentity_||!belongs(edit.before))return false;
            if(replay)edits.push_back(std::move(edit));
            return true;
        });
        if(edits.empty())return;
        auto other=std::move(pending_);pending_=std::move(edits);
        beginFrame(&scene);endFrame();pending_=std::move(other);
    }
    void shortcuts(bool blocked=false,int nativeCommand=-1) {
        constexpr auto flags=ImGuiInputFlags_RouteGlobal|ImGuiInputFlags_RouteOverActive|ImGuiInputFlags_RouteOverFocused;
        const bool routedRedo=ImGui::Shortcut(ImGuiMod_Ctrl|ImGuiMod_Shift|ImGuiKey_Z,flags);
        const bool routedUndo=ImGui::Shortcut(ImGuiMod_Ctrl|ImGuiKey_Z,flags);
        const bool redoKey=nativeCommand>=0?nativeCommand==2:routedRedo;
        const bool undoKey=nativeCommand>=0?nativeCommand==1:routedUndo;
        if(!blocked&&(redoKey||undoKey)) {
            if(terrainResize_){finishTerrainResize();endFrame();current_=this;}
            ImGui::ClearActiveID();
            // InputText normally reapplies its deactivated buffer next draw; that would overwrite restored text.
            ImGui::GetCurrentContext()->InputTextDeactivatedState.ID=0;
            mergeId_=0;if(redoKey)redo();else undo();resetSceneTracking();
        }
    }
    void endFrame(bool cascade=false) {
        if(scene_) {
            auto before=selectionBefore_,after=selection(*scene_);
            before.objects=std::move(touched_);
            for(const auto& [id,state]:before.objects)if(auto* o=scene_->findObject(id))after.objects.emplace(id,EditorState::object(*o,indexOf(*scene_,id),true,scene_));
            for(const auto& o:scene_->objects())if(!std::binary_search(initialIds_.begin(),initialIds_.end(),o->id())&&(!terrainResize_||!o->meshRenderer||o->meshRenderer->terrainOwner!=terrainResize_->owner))after.objects.emplace(o->id(),EditorState::object(*o,indexOf(*scene_,o->id()),true,scene_));
            if(!before.objects.empty()||!after.objects.empty())recordScene(*scene_,before,after);
            if(terrainResize_&&(!ImGui::GetActiveID()||ImGui::GetActiveID()!=terrainResize_->control))finishTerrainResize();
        }
        const auto active=ImGui::GetActiveID();const auto editId=active?active:startActive_;
        if(!frame_.empty()) {
            if(cursor_<entries_.size())entries_.erase(entries_.begin()+cursor_,entries_.end());
            const bool isolated=std::any_of(frame_.begin(),frame_.end(),[](const auto& c){return c.isolated;});
            const bool previousIsolated=!entries_.empty()&&std::any_of(entries_.back().begin(),entries_.back().end(),[](const auto& c){return c.isolated;});
            const bool merge=cascade||(!isolated&&!previousIsolated&&editId&&mergeId_==editId&&cursor_==entries_.size()&&!entries_.empty());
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
    static EditorState::SceneData captureInteraction(Scene& scene,Object& object){
        auto result=EditorState::selection(scene);
        result.objects.emplace(object.id(),EditorState::object(object,indexOf(scene,object.id()),true,&scene));
        for(auto* child:scene.descendants(object.id()))result.objects.emplace(child->id(),EditorState::object(*child,indexOf(scene,child->id()),true,&scene));
        return result;
    }
    static void beginTerrainResize(Object& root) {
        auto* h=current_;if(!h||h->applying_||!h->scene_)return;
        if(h->terrainResize_&&h->terrainResize_->owner!=root.id())h->finishTerrainResize();
        if(!h->terrainResize_){TerrainResize edit;edit.owner=root.id();edit.control=ImGui::GetActiveID();edit.before=EditorState::selection(*h->scene_);std::size_t index=0;for(const auto& object:h->scene_->objects())edit.indices.emplace(object->id(),index++);h->terrainResize_=std::move(edit);h->scene_->beginTerrainResize(root.id());}
        touchTerrainResize(root);
    }
    static void touchTerrainResize(Object& object) {
        auto* h=current_;if(!h||!h->terrainResize_)return;auto& edit=*h->terrainResize_;
        if(edit.before.objects.contains(object.id()))return;
        if(auto it=edit.indices.find(object.id());it!=edit.indices.end())edit.before.objects.emplace(object.id(),EditorState::object(object,it->second));
    }
    // Viewport creation happens after the panel's history frame has ended.
    // Capture new objects before simulation advances, then commit next frame.
    static void finishCreation(Scene& scene,EditorState::SceneData before,std::size_t firstIndex){
        auto after=EditorState::selection(scene);
        std::size_t index=0;
        for(const auto& object:scene.objects()){
            if(index>=firstIndex)after.objects.emplace(object->id(),EditorState::object(*object,index));
            ++index;
        }
        if(!after.objects.empty())pending_.push_back({scene.editorIdentity(),std::move(before),std::move(after)});
    }
    static void finishFracture(Scene& scene,EditorState::SceneData before,Object::Id source,size_t count,bool grab){
        auto after=EditorState::selection(scene);
        // A split replaces its source; an assembly detachment keeps it.
        const auto first=count-(scene.findObject(source)?0:1);
        size_t index=0;
        for(const auto& o:scene.objects()){
            if(index>=first||before.objects.contains(o->id()))
                after.objects.emplace(o->id(),EditorState::object(*o,index,true,&scene));
            ++index;
        }
        pending_.push_back({scene.editorIdentity(),std::move(before),std::move(after),source,
                            scene.editorPhysicsWorld()->SimulationRevision(),grab});
    }
    static void finishInteraction(Scene& scene,EditorState::SceneData before){
        if(before.objects.empty())return;
        auto after=EditorState::selection(scene);bool changed=false;
        for(const auto& [id,state]:before.objects)if(auto* object=scene.findObject(id)){auto value=EditorState::object(*object,indexOf(scene,id),true,&scene);changed|=state.key!=value.key;after.objects.emplace(id,std::move(value));}
        if(changed)pending_.push_back({scene.editorIdentity(),std::move(before),std::move(after)});
    }
    class ObjectEdit final {
    public:
        explicit ObjectEdit(Object* object):previous_(editing_){editing_=object;}
        ~ObjectEdit(){editing_=previous_;}
        ObjectEdit(const ObjectEdit&)=delete;
    private:Object* previous_;
    };
    class ValueEdit final {
    public:
        explicit ValueEdit(std::function<void()> capture):previous_(std::move(valueCapture_)){valueCapture_=std::move(capture);}
        ~ValueEdit(){valueCapture_=std::move(previous_);}
        ValueEdit(const ValueEdit&)=delete;
    private:std::function<void()> previous_;
    };
    static void touch(Object* object=nullptr) {
        if(!object&&valueCapture_){valueCapture_();return;}
        auto* h=current_;if(!h||h->applying_||!h->scene_)return;
        if(!object)object=editing_;if(!object||h->touched_.contains(object->id()))return;
        if(!std::binary_search(h->initialIds_.begin(),h->initialIds_.end(),object->id()))return;
        h->touched_.emplace(object->id(),EditorState::object(*object,indexOf(*h->scene_,object->id()),true,h->scene_));
    }
    static bool recording(const Scene& scene)noexcept{
        return current_&&!current_->applying_&&current_->scene_==&scene;
    }
    template<class T,class Apply> static void record(std::string key,const T& before,const T& after,Apply apply,int priority=10,bool isolated=false) {
        if(!current_||current_->applying_)return;
        // Repainting an unchanged scalar must not consume history or erase redo.
        if constexpr(std::is_arithmetic_v<T>||std::is_enum_v<T>)if(before==after)return;
        current_->frame_.push_back({std::move(key),[before,apply]{apply(before);},[after,apply]{apply(after);},priority,isolated});
    }
    template<class Owner,class T> static void setCameraValue(Scene& scene,Object& object,const char* key,T Owner::* member,const T& value) {
        if(!object.camera)return;
        const T before=object.camera.get()->*member;
        if(before==value)return;
        const auto id=object.id();
        auto& pose=object.camera->editedPose();
        const auto previous=pose;
        if constexpr(std::is_same_v<T,glm::vec3>){
            if(member==&SceneCamera::position)pose.position=value;
        }else if constexpr(std::is_same_v<T,float>){
            if(member==&SceneCamera::yaw)pose.yaw=value;
            if(member==&SceneCamera::pitch)pose.pitch=value;
            if(member==&SceneCamera::roll)pose.roll=value;
        }
        // Undo restores the viewport value and the authored value from before navigation separately.
        record("camera:"+std::to_string(id)+":"+key,std::pair{before,previous},std::pair{value,pose},[&scene,id,member](const auto& restored){
            if(auto* target=scene.findObject(id);target&&target->camera){
                target->camera.get()->*member=restored.first;
                target->camera->editedPose()=restored.second;
            }
        });
        object.camera.get()->*member=value;
    }
    static void recordScene(Scene& scene,const EditorState::SceneData& before,const EditorState::SceneData& after,Object::Id fracture=0,std::uint64_t step=0) {
        std::vector<Object::Id> ids;for(const auto& [id,o]:before.objects)ids.push_back(id);for(const auto& [id,o]:after.objects)if(!before.objects.contains(id))ids.push_back(id);
        bool changed=false;
        for(auto id:ids) {
            const auto ai=before.objects.find(id),bi=after.objects.find(id);
            // A lazy Blast actor can receive damage before a visible split.
            if(id!=fracture&&ai!=before.objects.end()&&bi!=after.objects.end()&&ai->second.key==bi->second.key)continue;
            std::optional<EditorState::ObjectData> a,b;
            if(auto it=before.objects.find(id);it!=before.objects.end())a=it->second;
            if(auto it=after.objects.find(id);it!=after.objects.end())b=it->second;
            if(id!=fracture&&a&&b&&a->key==b->key)continue;
            const bool structural=!a||!b||bool(a->assembly)!=bool(b->assembly)||
                (a->assembly&&b->assembly&&a->assembly->parts.size()!=b->assembly->parts.size());
            changed=true;record("object:"+std::to_string(id),a,b,[&scene,id](const auto& value){EditorState::restoreObject(scene,id,value,true);},10,structural);
            if(fracture&&!a&&b&&current_&&!current_->applying_){
                auto& change=current_->frame_.back();
                change.spawned=id;change.birthStep=step;
            }
        }
        if(changed) {
            EditorState::SceneData a,b;
            a.selectionItems=before.selectionItems;a.selectedIds=before.selectedIds;a.selected=before.selected;a.node=before.node;a.activeCamera=before.activeCamera;a.activeLight=before.activeLight;
            b.selectionItems=after.selectionItems;b.selectedIds=after.selectedIds;b.selected=after.selected;b.node=after.node;b.activeCamera=after.activeCamera;b.activeLight=after.activeLight;
            record("selection",a,b,[&scene](const auto& s){EditorState::restoreSelection(scene,s);},100);
        }
    }
    void resetSceneTracking(){touched_.clear();initialIds_.clear();if(scene_){selectionBefore_=selection(*scene_);for(const auto& o:scene_->objects())initialIds_.push_back(o->id());std::sort(initialIds_.begin(),initialIds_.end());}}
    bool canUndo()const{return cursor_>0;}
    bool canRedo()const{return cursor_<entries_.size();}
    bool undo(){return apply(false);}
    bool redo(){return apply(true);}
    void pushPersistent(std::string key,std::function<void()> undo,std::function<void()> redo){
        if(applying_)return;if(cursor_<entries_.size())entries_.erase(entries_.begin()+cursor_,entries_.end());
        entries_.push_back({{std::move(key),std::move(undo),std::move(redo),10,true,true}});
        if(entries_.size()>128)entries_.erase(entries_.begin());cursor_=entries_.size();mergeId_=0;error_.clear();
    }
    void clearScene(){
        std::vector<std::vector<Change>> kept;std::size_t cursor=0;
        for(std::size_t i=0;i<entries_.size();++i)if(std::all_of(entries_[i].begin(),entries_[i].end(),[](const auto& c){return c.persistent;})){if(i<cursor_)++cursor;kept.push_back(std::move(entries_[i]));}
        entries_=std::move(kept);cursor_=cursor;frame_.clear();pending_.clear();terrainResize_.reset();mergeId_=0;error_.clear();
    }
    void clear(){entries_.clear();frame_.clear();pending_.clear();terrainResize_.reset();cursor_=0;mergeId_=0;error_.clear();}
    const std::string& error()const{return error_;}
private:
    struct TerrainResize {Object::Id owner=0;ImGuiID control=0;EditorState::SceneData before;std::map<Object::Id,std::size_t> indices;};
    std::optional<TerrainResize> terrainResize_;
    void finishTerrainResize() {
        scene_->finishTerrainResize(terrainResize_->owner);
        auto edit=std::move(*terrainResize_);terrainResize_.reset();auto after=EditorState::selection(*scene_);std::size_t index=0;
        for(const auto& object:scene_->objects()){
            if(edit.before.objects.contains(object->id())||(!edit.indices.contains(object->id())&&object->meshRenderer&&object->meshRenderer->terrainOwner==edit.owner))after.objects.emplace(object->id(),EditorState::object(*object,index));
            ++index;
        }
        std::vector<Object::Id> ids;ids.reserve(edit.before.objects.size()+after.objects.size());
        for(const auto& [id,state]:edit.before.objects){const auto found=after.objects.find(id);if(found==after.objects.end()||found->second.key!=state.key)ids.push_back(id);}
        for(const auto& [id,state]:after.objects)if(!edit.before.objects.contains(id))ids.push_back(id);
        if(ids.empty())return;
        const auto beforeState=std::make_shared<const EditorState::SceneData>(std::move(edit.before)),afterState=std::make_shared<const EditorState::SceneData>(std::move(after));auto* scene=scene_;
        record("terrain-size:"+std::to_string(edit.owner),beforeState,afterState,[scene,ids=std::move(ids)](const auto& state){
            for(auto id:ids){const auto found=state->objects.find(id);if(found==state->objects.end())EditorState::restoreObject(*scene,id,std::nullopt);else EditorState::restoreObject(*scene,id,found->second);}
            EditorState::restoreSelection(*scene,*state);
        },10,true);
    }
    struct PendingInteraction {std::uint64_t identity;EditorState::SceneData before,after;Object::Id source=0;std::uint64_t step=0;bool grab=false;};
    inline static std::vector<PendingInteraction> pending_;
    inline static EditorHistory* current_=nullptr;
    inline static Object* editing_=nullptr;
    inline static std::function<void()> valueCapture_;
    std::map<Object::Id,EditorState::ObjectData> touched_;
    std::vector<Object::Id> initialIds_;
    EditorState::SceneData selectionBefore_;
    static std::size_t indexOf(Scene& scene,Object::Id id){std::size_t i=0;for(const auto& o:scene.objects()){if(o->id()==id)return i;++i;}return i;}
    static EditorState::SceneData selection(Scene& scene){return EditorState::selection(scene);}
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
