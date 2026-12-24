#pragma once
#include "Imgui/MouseTools.h"
#include "Imgui/EditorConfig.h"
#include "Imgui/PhysicsConfig.h"
#include "Imgui/RenderConfig.h"
#include "Rendering/Graphics/RenderSettingsLayers.h"
#include <imgui_internal.h>

// Drive real ImGui items without a GLFW window or a live simulation.
static void settingsDefaultsTest(){
    auto& io=ImGui::GetIO();
    MouseTools mouse;
    Scene::MouseOptions custom;custom.dragStrength=900;custom.dragDamping=98;custom.dragForceLimit=780;
    custom.localSpace=true;custom.selectParts=true;
    mouse.restore(custom,Scene::MouseTool::Drag);
    auto mouseFrame=[&]{
        ImGui::NewFrame();mouse.draw({750,0});ImGui::Render();
    };
    auto press=[&](auto frame,ImVec2 p){
        io.AddMousePosEvent(p.x,p.y);frame();
        io.AddMouseButtonEvent(ImGuiMouseButton_Right,true);frame();
        io.AddMouseButtonEvent(ImGuiMouseButton_Right,false);frame();
    };
    auto mouseRow=[&](int row){
        mouseFrame();mouseFrame();
        auto* w=ImGui::FindWindowByName("MouseTools");require(w,"MouseTools not drawn");
        const auto start=w->DC.CursorStartPos;
        const float step=ImGui::GetFrameHeightWithSpacing();
        const float icons=2*(32*ImGui::GetStyle().FontScaleDpi+ImGui::GetStyle().ItemSpacing.y);
        press(mouseFrame,{start.x+24,start.y+icons+(row+.4f)*step});
    };
    const Scene::MouseOptions defaults{};
    mouseRow(1);
    require(mouse.options().dragStrength==defaults.dragStrength&&mouse.options().dragDamping==98,"MouseTools strength isolation");
    mouseRow(2);mouseRow(3);mouseRow(0);
    require(mouse.options().dragDamping==defaults.dragDamping&&mouse.options().dragForceLimit==defaults.dragForceLimit&&!mouse.options().selectParts,"MouseTools drag and selection defaults");
    mouse.restore(mouse.options(),Scene::MouseTool::Move);mouseRow(1);
    require(!mouse.options().localSpace&&mouse.selected()==Scene::MouseTool::Move,"MouseTools space reset changed tool");

    auto click=[&](int row,auto draw){
        ImVec2 p;
        auto frame=[&]{
            ImGui::NewFrame();ImGui::SetNextWindowPos({0,0});ImGui::SetNextWindowSize({520,570});
            ImGui::Begin("Settings reset",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoSavedSettings);
            p=ImGui::GetCursorScreenPos();p.x+=32;p.y+=(row+.4f)*ImGui::GetFrameHeightWithSpacing();
            ImGui::SetNextItemOpen(true,ImGuiCond_Always);draw();
            ImGui::End();ImGui::Render();
        };
        frame();frame();press(frame,p);
    };
    PhysicsSettings physics;physics.useGpu=false;physics.softIterations=16;
    auto simulation=[&]{PhysicsConfig::draw(physics,false);};
    click(1,simulation);
    require(physics.useGpu==PhysicsSettings{}.useGpu&&physics.softIterations==16,"Physics compute mode reset");
    click(3,simulation);
    require(physics.softIterations==PhysicsSettings{}.softIterations,"Physics choice reset");

    struct StyleTarget {
        ImGuiStyle base,current;
        const ImGuiStyle& defaultEditorStyle()const{return base;}
        ImGuiStyle editorStyle()const{return current;}
        void setEditorStyle(const ImGuiStyle& s){current=s;}
        void resetEditorStyle(){current=base;}
    } style;
    style.base.FontSizeBase=16;style.current.FontSizeBase=24;style.current.FrameRounding=7;
    auto editor=[&]{EditorConfig::draw(style);};
    click(2,editor);
    require(style.current.FontSizeBase==16&&style.current.FrameRounding==7,"Editor font reset isolation");
    EditorConfig::selectedTheme=2;style.current.Colors[ImGuiCol_Text].x=.37f;
    click(1,editor);
    require(EditorConfig::selectedTheme==0&&style.current.Colors[ImGuiCol_Text].x==style.base.Colors[ImGuiCol_Text].x&&style.current.FrameRounding==7,"Theme reset isolation");

    RenderSettingsLayers layers;layers.activate({{"depthTest",false},{"depthWrite",false}});
    auto render=[&]{RenderConfig::draw(layers.effective);layers.commitEdits();};
    click(3,render);
    require(layers.effective.depthTest&&!layers.effective.depthWrite&&layers.overrides.at("depthTest")==true,"Render override reset");
    layers.activate(layers.overrides);
    require(layers.effective.depthTest&&!layers.effective.depthWrite,"Render override round trip");
    std::cout<<"PASS MouseTools, physics, editor style and render overrides"<<std::endl;
}
