#pragma once
#include "Imgui/EditWidgets.h"
#include "Imgui/CollisionEditor.h"
#include "Imgui/MaterialEditor.h"
#include "Imgui/ScaleEditor.h"
#include "Scene/Scene.h"
#include "Scene/Object.h"
#include <imgui.h>
#include <imgui_stdlib.h>
#include <cfloat>
#include <limits>

namespace engine {
// Content for the peer hierarchy/properties tabs; selection stays in the scene.
class ObjectPanels final {
public:
    static void deleteSelectedShortcut(Scene* scene) {
        if(!scene||scene->manipulatingObject())return;
        const auto& io=ImGui::GetIO();
        if(io.WantTextInput||ImGui::GetActiveID()!=0||io.KeyCtrl||io.KeyShift||io.KeyAlt||io.KeySuper||
           ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopupId|ImGuiPopupFlags_AnyPopupLevel))return;
        if(ImGui::IsKeyPressed(ImGuiKey_Delete,false))if(auto* selected=scene->selectedObject())
            removeObject(*scene,selected->id(),scene->selectedNode());
    }
    static bool drawHierarchy(Scene* scene,const std::string& sceneName) {
        bool openProperties=false;int createKind=0;
        Object::Id deleteId=0;
        std::size_t deleteNode=Scene::noNode;
        std::size_t count=scene?scene->objectCount():0;
        if(scene)for(const auto& object:scene->objects())if(object->assembly)count+=object->assembly->parts().size();
        ImGui::TextWrapped("Scene: %s    Objects: %zu",scene?sceneName.c_str():"None",count);
        ImGui::Separator();
        ImGui::SetNextItemWidth(-FLT_MIN);
        const bool searchChanged=ImGui::InputTextWithHint("##HierarchySearch","搜索",hierarchyFilter_.InputBuf,IM_ARRAYSIZE(hierarchyFilter_.InputBuf));
        if(searchChanged)hierarchyFilter_.Build();
        if(ImGui::BeginChild("HierarchyObjects",ImVec2(0,0))) {
            if(scene) {
                auto* selected=scene->selectedObject();
                const auto selectedId=selected?selected->id():0;
                const auto node=scene->selectedNode();
                const bool revealSelection=hierarchyScene_!=scene->editorIdentity()||hierarchySelectionRevision_!=scene->selectionRevision()||
                    hierarchySelectedId_!=selectedId||hierarchySelectedNode_!=node;
                hierarchyScene_=scene->editorIdentity();hierarchySelectionRevision_=scene->selectionRevision();
                hierarchySelectedId_=selectedId;hierarchySelectedNode_=node;
                std::vector<Object::Id> revealParents;
                const bool centerSelection=revealSelection&&!hierarchyFilter_.IsActive();
                if(centerSelection&&selected) {
                    if(selected->assembly&&node!=Scene::noNode)revealParents.push_back(selectedId);
                    auto parentId=selected->parentId();
                    for(std::size_t depth=0;parentId&&depth<scene->objectCount();++depth) {
                        auto* parent=scene->findObject(parentId);if(!parent)break;
                        revealParents.push_back(parentId);parentId=parent->parentId();
                    }
                }
                std::function<bool(Object*)> matches=[&](Object* object) {
                    if(hierarchyFilter_.PassFilter(object->name.c_str()))return true;
                    if(object->assembly)for(const auto& part:object->assembly->parts())if(hierarchyFilter_.PassFilter(part.name.c_str()))return true;
                    for(const auto& child:scene->objects())if(child->parentId()==object->id()&&matches(child.get()))return true;
                    return false;
                };
                std::function<void(Object*,bool)> draw=[&](Object* object,bool ancestorMatches) {const bool parentMatches=ancestorMatches||hierarchyFilter_.PassFilter(object->name.c_str());
                    if(!parentMatches&&!matches(object))return;
                    const bool hasChildren=std::any_of(scene->objects().begin(),scene->objects().end(),[&](const auto& child){return child->parentId()==object->id();});
                    const auto id=std::to_string(object->id());
                    ImGui::PushID(id.c_str());
                    if(object->assembly||hasChildren) {
                        const auto flags=ImGuiTreeNodeFlags_OpenOnArrow|ImGuiTreeNodeFlags_OpenOnDoubleClick|ImGuiTreeNodeFlags_SpanAvailWidth|
                            ((selectedId==object->id()&&scene->selectedNode()==Scene::noNode)?ImGuiTreeNodeFlags_Selected:0);
                        if((searchChanged&&hierarchyFilter_.IsActive())||(centerSelection&&std::find(revealParents.begin(),revealParents.end(),object->id())!=revealParents.end()))ImGui::SetNextItemOpen(true,ImGuiCond_Always);
                        const bool open=ImGui::TreeNodeEx("Assembly",flags,"%s",object->name.c_str());
                        if(centerSelection&&selectedId==object->id()&&node==Scene::noNode)ImGui::SetScrollHereY(.5f);
                        if(ImGui::IsItemClicked()&&!ImGui::IsItemToggledOpen())scene->selectObject(object);
                        if(ImGui::IsItemHovered()&&ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)){scene->selectObject(object);openProperties=true;}
                        if(hierarchyDeleteMenu(*scene,*object,Scene::noNode,&createKind))deleteId=object->id();
                        if(open) {
                            if(object->assembly) {auto& parts=object->assembly->parts();
                            for(std::size_t j=0;j<parts.size();++j) {
                                if(!parentMatches&&!hierarchyFilter_.PassFilter(parts[j].name.c_str()))continue;
                                ImGui::PushID(static_cast<int>(j));
                                if(hierarchyLeaf(parts[j].name.c_str(),selectedId==object->id()&&scene->selectedNode()==j)) {
                                    scene->selectNode(object,j);openProperties=ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
                                }
                                if(centerSelection&&selectedId==object->id()&&node==j)ImGui::SetScrollHereY(.5f);
                                if(hierarchyDeleteMenu(*scene,*object,j,&createKind)){deleteId=object->id();deleteNode=j;}
                                ImGui::PopID();
                            }
                            }
                            for(const auto& child:scene->objects())if(child->parentId()==object->id())draw(child.get(),parentMatches);
                            ImGui::TreePop();
                        }
                    } else {
                        if(hierarchyLeaf(object->name.c_str(),selectedId==object->id())) {
                            scene->selectObject(object);openProperties=ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
                        }
                        if(centerSelection&&selectedId==object->id()&&node==Scene::noNode)ImGui::SetScrollHereY(.5f);
                        if(hierarchyDeleteMenu(*scene,*object,Scene::noNode,&createKind))deleteId=object->id();
                    }
                    ImGui::PopID();
                };
                for(const auto& owned:scene->objects())if(!owned->parentId())draw(owned.get(),false);
            }
        }
        if(scene) {
            ContextMenuLayout layout;
            if(ImGui::BeginPopupContextWindow("HierarchyContextMenu",ImGuiPopupFlags_MouseButtonRight|ImGuiPopupFlags_NoOpenOverItems)) {
                ImGui::BeginDisabled(scene->manipulatingObject());
                createKind=createMenu();
                ImGui::EndDisabled();ImGui::EndPopup();
            }
        }
        ImGui::EndChild();
        // Apply after traversal so neither the object list nor assembly parts are invalidated while drawing.
        if(scene&&deleteId) {
            removeObject(*scene,deleteId,deleteNode);openProperties=false;
        }
        if(scene&&createKind) {
            auto* camera=scene->camera();const auto position=camera?camera->position+camera->forward()*3.f:glm::vec3(0,2,0);
            auto& object=createKind==1?scene->createPointLight("PointLight",position):scene->createSpotLight("SpotLight",position);
            if(createKind==2&&camera){auto transform=object.transform();transform.rotationDegrees={camera->pitch,-camera->yaw-90.f,0};object.setTransform(transform);}
            scene->selectObject(&object);openProperties=true;
        }
        if(!deleteError_.empty())ImGui::TextWrapped("%s",deleteError_.c_str());
        return openProperties;
    }
    static void drawProperties(Scene* scene) {
        auto* object=scene?scene->selectedObject():nullptr;
        EditorHistory::ObjectEdit edit(object);
        if(!object) ImGui::TextUnformatted("未选中对象");
        else if(object->assembly&&scene->selectedNode()<object->assembly->parts().size()) {
            const auto node=scene->selectedNode();auto& part=object->assembly->parts()[node];
            object->assembly->sync();
            ImGui::PushID(static_cast<int>(node));ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x*.60f);
            EditWidgets::InputText("名称",&part.name);
            readOnlyText("所属对象",object->name.c_str());
            ImGui::BeginDisabled(scene->manipulatingObject());
            const bool detach=ImGui::Button("脱离父对象");
            ImGui::EndDisabled();
            if(detach) {
                EditorHistory::touch(object);
                try {scene->detachNode(*object,node);staticError_.clear();}
                catch(const std::exception& e){staticError_=e.what();}
                ImGui::PopItemWidth();ImGui::PopID();return;
            }
            staticControl(scene,object);
            bodyProperties(*part.body,false);
            CollisionEditor::body(*part.body,scene,object->id(),part.node);
            if(part.hinge) {
                auto low=part.joint?part.joint->lowerDegrees():part.hinge->lowerDegrees;
                auto high=part.joint?part.joint->upperDegrees():part.hinge->upperDegrees;
                bool changed=editFloat("最小角度（度）",low,-179.f,high-.01f,.1f);
                changed|=editFloat("最大角度（度）",high,low+.01f,179.f,.1f);
                if(changed){part.hinge->lowerDegrees=low;part.hinge->upperDegrees=high;if(part.joint)part.joint->setLimits(low,high);}
            }
            materialSlots(*object,scene->renderSettings().lightingModel==LightingModel::CookTorranceGGX,part.node);
            ImGui::PopItemWidth();ImGui::PopID();
        } else properties(scene,*object,scene->renderSettings().lightingModel==LightingModel::CookTorranceGGX);
    }

private:
    static void removeObject(Scene& scene,Object::Id id,std::size_t node) {
        try {
            if(auto* object=scene.findObject(id)) {
                EditorHistory::touch(object);
                if(node==Scene::noNode)for(auto* child:scene.descendants(id))EditorHistory::touch(child);
                if(node!=Scene::noNode) {
                    auto& detached=scene.detachNode(*object,node);
                    scene.destroyObject(detached.id());
                } else scene.destroyObject(id);
            }
            deleteError_.clear();
        } catch(const std::exception& e){deleteError_=e.what();}
    }
    inline static std::uint64_t hierarchyScene_=0,hierarchySelectionRevision_=0;
    inline static Object::Id hierarchySelectedId_=0;
    inline static std::size_t hierarchySelectedNode_=Scene::noNode;
    inline static ImGuiTextFilter hierarchyFilter_;
    inline static std::string deleteError_;
    struct ContextMenuLayout {
        ContextMenuLayout() {
            const float scale=ImGui::GetFontSize()/16.f;
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2(12*scale,9*scale));
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,ImVec2(4*scale,5*scale));
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,ImVec2(4*scale,2*scale));
            const float labelWidth=std::max(ImGui::CalcTextSize("创建").x,ImGui::CalcTextSize("删除").x);
            const float width=labelWidth+ImGui::GetFontSize()*.64f+ImGui::GetStyle().WindowPadding.x*2+2*scale;
            ImGui::SetNextWindowSizeConstraints(ImVec2(width,0),ImVec2(width,FLT_MAX));
        }
        ~ContextMenuLayout(){ImGui::PopStyleVar(3);}
    };
    static int createMenu() {
        int kind=0;
        auto* draw=ImGui::GetWindowDrawList();
        const auto position=ImGui::GetCursorScreenPos();
        const auto color=ImGui::GetColorU32(ImGuiCol_Text);
        const auto labelSize=ImGui::CalcTextSize("创建");
        const float unit=ImGui::GetFontSize();
        // Keep native submenu interaction and draw a smaller indicator beside the label.
        ImGui::PushStyleColor(ImGuiCol_Text,ImVec4(0,0,0,0));
        const float submenuWidth=std::max(ImGui::CalcTextSize("点光源").x,ImGui::CalcTextSize("聚光灯").x)+ImGui::GetStyle().WindowPadding.x*2+unit/8;
        ImGui::SetNextWindowSizeConstraints(ImVec2(submenuWidth,0),ImVec2(submenuWidth,FLT_MAX));
        const bool open=ImGui::BeginMenu("创建");
        ImGui::PopStyleColor();
        draw->AddText(position,color,"创建");
        const float x=position.x+labelSize.x+unit*.3f,y=position.y+labelSize.y*.5f;
        draw->AddTriangleFilled(ImVec2(x,y-unit*.28f),ImVec2(x+unit*.34f,y),ImVec2(x,y+unit*.28f),color);
        if(open) {
            if(ImGui::MenuItem("点光源"))kind=1;
            if(ImGui::MenuItem("聚光灯"))kind=2;
            ImGui::EndMenu();
        }
        return kind;
    }
    static bool hierarchyDeleteMenu(Scene& scene,Object& object,std::size_t node=Scene::noNode,int* createKind=nullptr) {
        bool remove=false;
        ImGui::OpenPopupOnItemClick("ObjectContextMenu",ImGuiPopupFlags_MouseButtonRight);
        if(!ImGui::IsPopupOpen("ObjectContextMenu"))return false;
        ContextMenuLayout layout;
        if(ImGui::BeginPopup("ObjectContextMenu")) {
            const bool busy=scene.manipulatingObject();
            if(!busy) {
                if(node==Scene::noNode)scene.selectObject(&object);
                else scene.selectNode(&object,node);
            }
            ImGui::BeginDisabled(busy);
            if(createKind)*createKind=createMenu();
            remove=ImGui::MenuItem("删除");
            ImGui::EndDisabled();
            ImGui::EndPopup();
        }
        return remove;
    }
    inline static std::string staticError_;
    inline static std::string scaleError_;
    static void staticControl(Scene* scene,Object* object) {
        if(object&&object->body) {
            const auto node=scene->selectedNode();
            const bool child=object->assembly&&node<object->assembly->parts().size();
            bool value=child?object->assembly->parts()[node].body->GetProperties().isStatic:object->body->GetProperties().isStatic;
            readOnlyText("类型",!child&&object->assembly?"预制件组":(value?"静态刚体":"动态刚体"));
            ImGui::BeginDisabled(object->meshRenderer&&object->meshRenderer->groundSlab);
            if(EditWidgets::Checkbox("静态",&value)) {
                try {
                    if(child){scene->selectNode(object,node);object->assembly->setNodeStatic(node,value);}
                    else {scene->selectObject(object);if(object->assembly)object->assembly->setStatic(value);else object->body->SetStatic(value);}
                    staticError_.clear();
                }catch(const std::exception& e){staticError_=e.what();}
            }
            ImGui::EndDisabled();
            if(!staticError_.empty())ImGui::TextWrapped("%s",staticError_.c_str());
        }
    }
    static bool hierarchyLeaf(const char* name,bool selected) {
        const auto flags=ImGuiTreeNodeFlags_Leaf|ImGuiTreeNodeFlags_NoTreePushOnOpen|ImGuiTreeNodeFlags_SpanAvailWidth|
            (selected?ImGuiTreeNodeFlags_Selected:0);
        ImGui::TreeNodeEx("Object",flags,"%s",name);
        return ImGui::IsItemClicked(ImGuiMouseButton_Left);
    }
    static void beginReadOnly(const char* label) {
        ImGui::PushID(label);
        ImGui::BeginDisabled();
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x*0.60f);
    }
    static void endReadOnly() {
        ImGui::EndDisabled(); ImGui::PopID();
    }
    static void readOnlyText(const char* label,const char* value) {
        std::string text=value;
        beginReadOnly(label);
        EditWidgets::InputText("##Value",&text,ImGuiInputTextFlags_ReadOnly);
        ImGui::SameLine(); ImGui::TextWrapped("%s",label);
        endReadOnly();
    }
    static void readOnlyVector(const char* label,glm::vec3 value) {
        beginReadOnly(label);
        EditWidgets::DragFloat3("##Value",&value.x,0,0,0,"%.3f",ImGuiSliderFlags_NoInput);
        ImGui::SameLine(); ImGui::TextWrapped("%s",label);
        endReadOnly();
    }
    static bool editVector(const char* label,glm::vec3& value,float speed=0.05f) {
        ImGui::PushID(label); ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x*0.60f);
        const bool changed=EditWidgets::DragFloat3("##Value",&value.x,speed,0,0,"%.3f");
        ImGui::SameLine(); ImGui::TextWrapped("%s",label);
        ImGui::PopID();
        return changed && std::isfinite(value.x)&&std::isfinite(value.y)&&std::isfinite(value.z);
    }
    static bool editFloat(const char* label,float& value,float minimum,float maximum,float speed=0.01f) {
        ImGui::PushID(label); ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x*0.60f);
        const bool changed=EditWidgets::DragFloat("##Value",&value,speed,minimum,maximum,"%.3f",minimum<maximum?ImGuiSliderFlags_AlwaysClamp:ImGuiSliderFlags_None);
        ImGui::SameLine(); ImGui::TextWrapped("%s",label);
        ImGui::PopID(); return changed && std::isfinite(value);
    }
    static void bodyProperties(RigidBody& body,bool editablePose=true,bool anchor=false,Object* scaleOwner=nullptr,bool disableScale=false) {
            ImGui::PushID("RigidBody");
            auto p=body.GetProperties();
            if(editablePose) {
                if(editVector("位置",p.position)) body.SetPose(p.position,p.rotationDegrees);
                if(editVector("旋转（度）",p.rotationDegrees,0.5f)) body.SetPose(p.position,p.rotationDegrees);
            } else {readOnlyVector("位置",p.position);readOnlyVector("旋转（度）",p.rotationDegrees); }
            if(scaleOwner) {
            auto transform=scaleOwner->transform();
            ImGui::BeginDisabled(disableScale);
            if(ScaleEditor::draw("缩放",transform.scale,false,scaleOwner->meshRenderer&&scaleOwner->meshRenderer->groundSlab)) {
                try {scaleOwner->setTransform(transform);scaleError_.clear();}
                catch(const std::exception& e){scaleError_=e.what();}
            }
            ImGui::EndDisabled();
            if(!scaleError_.empty())ImGui::TextWrapped("%s",scaleError_.c_str());
            } else readOnlyVector("缩放",p.scale);
            if(!p.isStatic&&!anchor) {
                if(editFloat("质量（kg）",p.mass,0.001f,1000000.0f,0.1f)) body.SetMass(p.mass);
                if(editVector("线速度",p.velocity)) body.SetVelocity(p.velocity);
                if(editVector("角速度（rad/s）",p.angularVelocity)) body.SetAngularVelocity(p.angularVelocity);
                bool damping=editFloat("线性阻尼",p.linearDamping,0,1000);
                damping|=editFloat("角阻尼",p.angularDamping,0,1000);
                if(damping) body.SetDamping(p.linearDamping,p.angularDamping);
                readOnlyText("状态",p.sleeping?"休眠":"活动");
            }
            if(!anchor) {
            bool material=editFloat("静摩擦",p.staticFriction,0,1000);
            material|=editFloat("动摩擦",p.dynamicFriction,0,1000);
            material|=editFloat("恢复系数",p.restitution,0,1);
            if(material) body.SetMaterial(p.staticFriction,p.dynamicFriction,p.restitution);
            }
            ImGui::PopID();
        }
    static void materialSlots(Object& object,bool pbr,std::size_t node=Scene::noNode) {
        auto& mesh=*object.meshRenderer;
        for(std::size_t i=0;i<mesh.materialSlots.size();++i) {
            const auto& source=mesh.importedModel->parts[i];
            if(node!=Scene::noNode&&source.node!=node)continue;
            auto& slot=mesh.materialSlots[i];ImGui::PushID(static_cast<int>(i));
            if(ImGui::TreeNodeEx("MaterialSlot",ImGuiTreeNodeFlags_DefaultOpen,"%s",source.material.name.c_str())) {
                MaterialEditor::draw(slot.material,slot.color,slot.surface,pbr,&source);
                ImGui::TreePop();
            }
            ImGui::PopID();
        }
    }
    static void animationControls(Object& object) {
        if(!object.meshRenderer||!object.meshRenderer->importedModel||!object.meshRenderer->importedModel->animation)return;
        auto& mesh=*object.meshRenderer;const auto& clips=mesh.importedModel->animation->clips;if(clips.empty())return;
        auto& settings=mesh.animator;const auto index=std::clamp(settings.clip,0,int(clips.size())-1);
        if(ImGui::BeginCombo("动画",clips[index].name.c_str())) {for(std::size_t i=0;i<clips.size();++i)if(ImGui::Selectable(clips[i].name.c_str(),int(i)==index)){EditorHistory::touch(&object);settings.clip=int(i);settings.seek=0;++settings.seekSerial;}ImGui::EndCombo();}
        EditWidgets::Checkbox("播放",&settings.playing);ImGui::SameLine();EditWidgets::Checkbox("循环",&settings.loop);
        EditWidgets::DragFloat("播放速度",&settings.speed,.01f,0.f,4.f);
        auto* pose=mesh.pose();float time=pose?pose->time:0;
        if(ImGui::SliderFloat("动画时间",&time,0,clips[index].duration,"%.2f s")){EditorHistory::touch(&object);settings.seek=time;++settings.seekSerial;mesh.pose();}
    }
    static void properties(Scene* scene,Object& object,bool pbr) {
        const auto id=std::to_string(object.id());
        ImGui::PushID(id.c_str());
        ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x*0.60f);
        EditWidgets::InputText("名称",&object.name);
        readOnlyText("ID",id.c_str());
        animationControls(object);
        if(object.body) {
            staticControl(scene,&object);
            bodyProperties(*object.body,true,object.assembly!=nullptr,&object,scene->manipulatingObject()&&scene->mouseTool()==Scene::MouseTool::Scale);
            if(!object.assembly)CollisionEditor::body(*object.body,scene,object.id());
        }
        if(object.camera) {
            ImGui::PushID("Camera");
            auto& camera=*object.camera;
            readOnlyText("类型","相机");
            auto position=camera.position;
            if(editVector("位置",position)) camera.position=position;
            float yaw=camera.yaw,pitch=camera.pitch,fov=camera.fieldOfView;
            if(editFloat("偏航（度）",yaw,-360,360,0.5f)) camera.yaw=yaw;
            if(editFloat("俯仰（度）",pitch,-89,89,0.5f)) camera.pitch=pitch;
            if(editFloat("视野（度）",fov,1,120,0.1f)) camera.fieldOfView=fov;
            float nearPlane=camera.nearPlane,farPlane=camera.farPlane;
            if(editFloat("近裁剪",nearPlane,0.001f,camera.farPlane-0.001f)) camera.nearPlane=nearPlane;
            if(editFloat("远裁剪",farPlane,camera.nearPlane+0.001f,1000000,1)) camera.farPlane=farPlane;
            ImGui::PopID();
        }
        if(object.light) {
            ImGui::PushID("DirectionalLight");
            auto& light=*object.light;
            readOnlyText("类型","平行光");
            float azimuth=light.azimuth,elevation=light.elevation;
            if(editFloat("光源方位（度）",azimuth,0,0,0.5f)) light.azimuth=azimuth;
            if(editFloat("光源仰角（度）",elevation,0,0,0.5f)) light.elevation=elevation;
            EditWidgets::ColorEdit3("颜色 RGB",&light.color.x);
            float intensity=light.intensity;
            if(editFloat("光照强度",intensity,0,1000,0.01f)) light.intensity=intensity;
            ImGui::PopID();
        }
        if(object.pointLight||object.spotLight) {
            ImGui::PushID("PunctualLight");
            auto& light=object.spotLight?static_cast<PointLight&>(*object.spotLight):*object.pointLight;
            readOnlyText("类型",object.spotLight?"聚光灯":"点光源");
            EditWidgets::Checkbox("启用",&light.enabled);
            ImGui::SameLine();EditWidgets::Checkbox("调试网格",&light.debugGrid);
            auto transform=object.transform();bool changed=editVector("位置",transform.position);
            if(object.spotLight)changed|=editVector("旋转（度）",transform.rotationDegrees,.5f);
            if(changed)object.setTransform(transform);
            EditWidgets::ColorEdit3("颜色 RGB",&light.color.x);
            editFloat("光照强度",light.intensity,0,1000,.1f);
            if(editFloat("范围",light.range,0,100000,.1f))light.unlimitedRange=false;
            if(object.spotLight){auto& spot=*object.spotLight;editFloat("内锥角（度）",spot.innerDegrees,0,spot.outerDegrees,.1f);editFloat("外锥角（度）",spot.outerDegrees,std::max(.01f,spot.innerDegrees),89.9f,.1f);}
            ImGui::PopID();
        }
        if(object.meshRenderer) {
            ImGui::PushID("MeshRenderer");
            auto& mesh=*object.meshRenderer;
            readOnlyText("模型",mesh.modelLabel.empty()?Object::ModelName(mesh.model):mesh.modelLabel.c_str());
            if(!object.body&&!object.camera) {
                auto transform=object.transform();
                bool changed=editVector("位置",transform.position);
                changed|=editVector("旋转（度）",transform.rotationDegrees,0.5f);
                changed|=editVector("缩放",transform.scale);
                if(changed)object.setTransform(transform);
            }
            if(mesh.importedModel&&!mesh.importedModel->parts.empty()) {
                EditWidgets::ColorEdit3("整体颜色",&mesh.color.x,ImGuiColorEditFlags_Float);
                if(!object.assembly)materialSlots(object,pbr);
            } else MaterialEditor::draw(mesh.material,mesh.color,mesh.surface,pbr);
            ImGui::PopID();
        } else if(!object.body&&!object.camera&&!object.light&&!object.pointLight&&!object.spotLight) {
            readOnlyText("类型","对象");
            auto transform=object.transform();
            bool changed=editVector("位置",transform.position);
            changed|=editVector("旋转（度）",transform.rotationDegrees,0.5f);
            changed|=editVector("缩放",transform.scale);
            if(changed)object.setTransform(transform);
        }
        ImGui::PopItemWidth();
        ImGui::PopID();
    }
};
} // namespace engine
