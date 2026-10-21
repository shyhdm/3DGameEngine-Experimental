#pragma once
#include "Editor/EditorHistory.h"
#include "Rendering/TerrainSurfaceLibrary.h"

#include "Physics/DebugTools/MousePicker.h"
#include "Tools/TranslationGizmo.h"

namespace engine {
class TerrainInteraction final {
public:
    explicit TerrainInteraction(Scene& scene):scene_(scene){}
    bool active()const noexcept{return strokeId_!=0;}
    void clear()noexcept{finish();hover_=false;lastPoint_=false;leftWasDown_=true;}
    bool handleInput(const Input& input,bool blocked) {
        auto& editor=scene_.terrainEditor();auto* object=scene_.findObject(editor.target);
        const bool mode=editor.editing&&scene_.toolsVisible()&&object&&scene_.selectedObject()==object&&object->meshRenderer&&object->meshRenderer->terrainEnabled;
        hover_=false;
        if(!mode){finish();editor.editing=false;leftWasDown_=input.mouseDown(GLFW_MOUSE_BUTTON_LEFT);return false;}
        if(strokeId_&&strokeId_!=object->id())finish();
        const bool world=object->meshRenderer->terrainOwner==object->id();
        if(input.keyPressed(GLFW_KEY_ESCAPE)){finish();editor.editing=false;return true;}
        const bool down=input.mouseDown(GLFW_MOUSE_BUTTON_LEFT);
        if(blocked||!input.focused()||!scene_.camera()||input.mouseDown(GLFW_MOUSE_BUTTON_RIGHT)||input.mouseDown(GLFW_MOUSE_BUTTON_MIDDLE)) {
            finish();leftWasDown_=true;return true;
        }
        if(!down)finish();
        int width=0,height=0;glfwGetWindowSize(glfwGetCurrentContext(),&width,&height);
        const auto mouse=input.mousePosition();glm::vec3 ray;
        if(MousePicker::MakeRay(*scene_.camera(),mouse.x,mouse.y,width,height,ray)) {
            float distance=scene_.camera()->farPlane;
            if(scene_.raycastTerrainTarget(object->id(),scene_.camera()->position,ray,distance)) {
                const auto point=scene_.camera()->position+ray*distance;
                center_=world?point:glm::vec3(glm::inverse(object->terrainMatrix())*glm::vec4(point,1));hover_=true;
            }
        }
        const bool ctrl=input.keyDown(GLFW_KEY_LEFT_CONTROL)||input.keyDown(GLFW_KEY_RIGHT_CONTROL);
        if(hover_&&down&&ctrl) {
            finish();editor.brush.targetHeight=world?center_.y:(center_.y-.5f)*object->transform().scale.y;
        } else if(hover_&&down&&(!leftWasDown_||strokeId_))try {
            if(!strokeId_){before_=EditorHistory::captureInteraction(scene_,*object);strokeId_=object->id();editor.status.clear();lastPoint_=false;}
            const auto scale=world?glm::vec3(1):object->transform().scale;
            const bool shift=input.keyDown(GLFW_KEY_LEFT_SHIFT)||input.keyDown(GLFW_KEY_RIGHT_SHIFT);
            TerrainBrush brush=editor.brush;
            if(brush.tool==TerrainTool::Texture){auto& library=TerrainSurfaceLibrary::instance();library.poll();library.request(brush.texture);if(brush.texture<0||brush.texture>=int(library.surfaces.size()))throw std::runtime_error("请选择有效的地形纹理");const auto& surface=library.surfaces[brush.texture];if(!surface.error.empty())throw std::runtime_error(surface.error);if(!surface.pixels){editor.status.clear();return true;}editor.status.clear();
            }
            const float dt=std::clamp(ImGui::GetIO().DeltaTime,.001f,.1f);
            int steps=1;
            if(lastPoint_)steps=std::clamp(int(std::ceil(glm::length((center_-previous_)*scale)/std::max(.01f,brush.radius*.2f))),1,64);
            if(world) {
                std::vector<glm::vec3> points;for(int i=1;i<=steps;++i)points.push_back(lastPoint_?glm::mix(previous_,center_,float(i)/steps):center_);
                scene_.brushTerrainWorld(object->id(),points,brush,dt,shift,[&](Object& tile){if(!before_.objects.contains(tile.id())){auto snapshot=EditorHistory::captureInteraction(scene_,tile);before_.objects.merge(snapshot.objects);}});
            } else {
            auto data=std::make_shared<TerrainData>(*object->meshRenderer->terrain);
            bool changed=false;
            for(int i=1;i<=steps;++i)changed|=data->brush(lastPoint_?glm::mix(previous_,center_,float(i)/steps):center_,scale,brush,dt/steps,shift);
            if(changed) {
                object->meshRenderer->terrain=std::move(data);collisionDirty_|=brush.tool!=TerrainTool::Paint&&brush.tool!=TerrainTool::Texture;
                if(collisionDirty_){object->syncTerrainCollision();collisionDirty_=false;}
            }
            }
            previous_=center_;lastPoint_=true;
        }catch(const std::exception& e){editor.status=std::string("地形绘制失败：")+e.what();finish();editor.editing=false;}
        if(!hover_)lastPoint_=false;
        leftWasDown_=down;return true;
    }
    void draw() {
        auto& editor=scene_.terrainEditor();auto* object=scene_.findObject(editor.target);
        if(!hover_||!editor.editing||!object||!object->meshRenderer||!object->meshRenderer->terrainEnabled||!scene_.camera())return;
        int width=0,height=0;glfwGetWindowSize(glfwGetCurrentContext(),&width,&height);if(width<=0||height<=0)return;
        const auto vp=scene_.camera()->projection(float(width)/height)*scene_.camera()->view();const auto matrix=object->terrainMatrix();
        const auto scale=object->transform().scale;const auto offset=ImGui::GetMainViewport()->Pos;
        const bool world=object->meshRenderer->terrainOwner==object->id();
        auto* draw=ImGui::GetForegroundDrawList();
        const auto ring=[&](float radius,ImU32 color,float thickness) {
            glm::vec2 previous{0};bool valid=false;
            for(int i=0;i<=96;++i) {
                const float angle=float(i)*6.28318530718f/96;
                auto local=center_+glm::vec3(std::cos(angle)*radius/(world?1:scale.x),0,std::sin(angle)*radius/(world?1:scale.z));
                glm::vec2 point{0};bool inside=false;glm::vec3 position;
                if(world){inside=scene_.sampleTerrainWorld(object->id(),{local.x,local.z},local.y);position=local;}
                else {inside=std::abs(local.x)<=.5f&&std::abs(local.z)<=.5f;local.y=.5f+object->meshRenderer->terrain->sample(local.x,local.z);position=glm::vec3(matrix*glm::vec4(local,1));}
                const bool projected=inside&&TranslationGizmo::project(vp,position,{width,height},point);
                if(projected&&valid)draw->AddLine({offset.x+previous.x,offset.y+previous.y},{offset.x+point.x,offset.y+point.y},color,thickness);
                previous=point;valid=projected;
            }
        };
        ring(editor.brush.radius,IM_COL32(60,195,255,240),2);
        if(editor.brush.hardness>.01f)ring(editor.brush.radius*editor.brush.hardness,IM_COL32(130,220,255,150),1);
    }
private:
    Scene& scene_;
    Object::Id strokeId_=0;
    EditorState::SceneData before_;
    bool hover_=false,lastPoint_=false,leftWasDown_=true,collisionDirty_=false;
    glm::vec3 center_{0},previous_{0};
    void finish()noexcept {
        if(!strokeId_)return;
        auto* object=scene_.findObject(strokeId_);strokeId_=0;lastPoint_=false;
        try {
            if(object&&collisionDirty_)object->syncTerrainCollision();
            collisionDirty_=false;EditorHistory::finishInteraction(scene_,std::move(before_));before_={};
        }catch(const std::exception& e){scene_.terrainEditor().status=std::string("地形碰撞更新失败：")+e.what();
            // Keep displayed geometry and physics in agreement if cooking failed.
            if(object)try{const auto& old=before_.objects.at(object->id());object->setTerrain(old.mesh->terrain,old.mesh->terrainEnabled);}catch(...){}
            before_={};collisionDirty_=false;
        }
    }
};
}
