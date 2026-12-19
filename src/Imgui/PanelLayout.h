#pragma once
#include <imgui_internal.h>
#include <algorithm>
#include <cmath>
#include <vector>
#include <unordered_map>

namespace engine {
// This editor uses a single GLFW viewport, with floating dock trees and
// standalone panels. Resize roots only: ImGui owns the split ratios and tabs.
class PanelLayout final {
    struct Rect { ImVec2 pos, full; bool collapsed; };
    struct Entry {
        Rect reference{}, applied{};
        ImVec2 extent{};
        bool pending=false;
    };
    std::unordered_map<ImGuiID,Entry> panels_;
    ImVec2 previous_{};
    bool settling_=false;

    static bool same(ImVec2 a,ImVec2 b){return a.x==b.x&&a.y==b.y;}
    static bool panel(const ImGuiWindow& w){
        if(w.DockNodeAsHost||(!w.DockNode&&w.DockId))return false;
        return !w.IsFallbackWindow && !w.DockIsActive && !(w.Flags&(ImGuiWindowFlags_ChildWindow|ImGuiWindowFlags_Popup|
            ImGuiWindowFlags_Tooltip|ImGuiWindowFlags_NoMove|ImGuiWindowFlags_DockNodeHost));
    }
    struct Item {
        ImGuiWindow* window;
        ImGuiDockNode* node;
        Entry* entry;
        Rect current;
        bool fixed, scaleWidth;
        ImVec2 size{}, original{}, visible{}, pos{};
    };
    // Solve each axis independently, using the original visible rectangles.
    // Start with viewport edges, then propagate across touching neighbours.
    static void place(std::vector<Item>& items,int axis,float extent){
        const int cross=1-axis;
        std::vector<Item*> queue;
        std::vector<Item*> free;
        for(auto& item:items){
            const auto& e=*item.entry;
            const float start=e.reference.pos[axis];
            const float end=start+item.original[axis];
            if(std::abs(start)<=1.f)item.pos[axis]=0;
            else if(std::abs(end-e.extent[axis])<=1.f)item.pos[axis]=extent-item.visible[axis];
            else {free.push_back(&item);continue;}
            queue.push_back(&item);
        }
        auto startOf=[axis](const Item* p){return p->entry->reference.pos[axis];};
        std::sort(free.begin(),free.end(),[&](auto* a,auto* b){return startOf(a)>startOf(b);});
        size_t next=0;
        while(next<queue.size()||!free.empty()){
            if(next==queue.size()){
                auto* root=free.back();
                free.pop_back();
                root->pos[axis]=std::round(startOf(root)*extent/root->entry->extent[axis]);
                queue.push_back(root);
            }
            auto* a=queue[next++];
            const float u=a->entry->reference.pos[cross];
            for(auto it=free.begin();it!=free.end();){
                auto* b=*it;
                const float v=b->entry->reference.pos[cross];
                if(std::min(u+a->original[cross],v+b->original[cross])-std::max(u,v)<=1.f){++it;continue;}
                const float delta=startOf(b)-startOf(a);
                if(std::abs(delta-a->original[axis])<=1.f)
                    b->pos[axis]=a->pos[axis]+a->visible[axis];
                else if(std::abs(delta+b->original[axis])<=1.f)
                    b->pos[axis]=a->pos[axis]-b->visible[axis];
                else {++it;continue;}
                queue.push_back(b);
                it=free.erase(it);
            }
        }
        for(auto& item:items)
            item.pos[axis]=std::clamp(item.pos[axis],0.f,std::max(0.f,extent-item.visible[axis]));
    }
public:
    // After the platform backend updates DisplaySize, before NewFrame builds
    // the dock hosts. Do not take a minimized window as a layout reference.
    void beforeFrame(ImVec2 extent){
        if(extent.x<=0||extent.y<=0)return;
        if(previous_.x==0){previous_=extent;return;}
        const bool resize=!same(previous_,extent);
        if(!resize&&!settling_)return;
        auto& g=*ImGui::GetCurrentContext();
        // A tab group has one rectangle. Keep it fixed if Setting is docked
        // there, even when another tab is active or the UI is hidden.
        auto* settings=ImGui::FindWindowByName("Setting###Settings");
        auto* settingsNode=settings?ImGui::DockBuilderGetNode(settings->DockId):nullptr;
        auto* fixedRoot=settingsNode?ImGui::DockNodeGetRootNode(settingsNode):nullptr;
        std::vector<Item> items;
        bool rebase=false;
        auto collect=[&](ImGuiWindow* w,ImGuiDockNode* node){
            const Rect current=node?Rect{node->Pos,node->Size,w&&w->Collapsed}:Rect{w->Pos,w->SizeFull,w->Collapsed};
            if(current.full.x<=0||current.full.y<=0)return;
            auto& e=panels_[node?node->ID:w->ID];
            if(!resize&&!e.pending)return;
            // Preserve the unrounded reference during long drags, even when
            // ImGui enforces a minimum size. A manual edit starts a new one.
            if(!e.pending&&(!same(current.pos,e.applied.pos)||!same(current.full,e.applied.full)||
                current.collapsed!=e.applied.collapsed||e.extent.x==0)){
                rebase=true;
            }
            const bool fixed=node?node==fixedRoot:
                w==settings||(w->Flags&ImGuiWindowFlags_AlwaysAutoResize)||
                w->ID==ImHashStr("###DrawCalls")||w->ID==ImHashStr("###Legit profiler");
            // All dockable editor panels keep their width. The separate
            // prefab preview retains its original two-axis resizing.
            const bool scaleWidth=!node&&(w->Flags&ImGuiWindowFlags_NoDocking);
            items.push_back({w,node,&e,current,fixed,scaleWidth});
        };
        // F1 can detach the host while the dock tree itself is still alive.
        for(const auto& item:g.DockContext.Nodes.Data){
            auto* node=static_cast<ImGuiDockNode*>(item.val_p);
            if(node&&node->IsFloatingNode()&&(node->HostWindow||!node->IsVisible))
                collect(node->HostWindow,node);
        }
        for(auto* w:g.Windows)if(panel(*w))collect(w,nullptr);
        // Manual moves, resizes and collapse changes redefine the contacts.
        for(auto& item:items){
            auto& e=*item.entry;
            if(rebase){e.reference=item.current;e.extent=previous_;}
            const auto& r=e.reference;
            item.size=item.current.full;
            if(resize&&!item.fixed){
                if(item.scaleWidth)item.size.x=std::max(1.f,std::round(r.full.x*extent.x/e.extent.x));
                item.size.y=std::max(1.f,std::round(r.full.y*extent.y/e.extent.y));
            }
            item.original=r.full;
            item.visible=item.size;
            if(r.collapsed&&item.window)item.original.y=item.visible.y=item.window->TitleBarHeight;
        }
        place(items,0,extent.x);
        place(items,1,extent.y);
        for(auto& item:items){
            if(item.node){
                ImGui::DockBuilderSetNodePos(item.node->ID,item.pos);
                if(resize&&!item.fixed)ImGui::DockBuilderSetNodeSize(item.node->ID,item.size);
            }else{
                ImGui::SetWindowPos(item.window,item.pos);
                if(resize&&!item.fixed)ImGui::SetWindowSize(item.window,item.size);
            }
            item.entry->applied={item.pos,item.size,item.current.collapsed};
            item.entry->pending=resize;
        }
        previous_=extent;
        settling_=resize;
    }
};
}
