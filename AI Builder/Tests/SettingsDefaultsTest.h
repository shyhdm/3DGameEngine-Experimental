#pragma once
#include "Imgui/MouseTools.h"
#include "Imgui/EditorConfig.h"
#include "Imgui/PhysicsConfig.h"
#include "Imgui/WorldConfig.h"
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
    WorldSettings world;
    world.autoCleanup=false;
    click(1,[&]{WorldConfig::draw(world);});
    require(world.autoCleanup,"World cleanup checkbox reset");
    const auto treeHeight=[&](const char* panel,const char* tree,bool expanded,auto draw){
        ImGui::NewFrame();ImGui::SetNextWindowSize({460,420});
        ImGui::Begin(panel,nullptr,ImGuiWindowFlags_NoSavedSettings);
        ImGui::PushID(panel);
        ImGui::GetStateStorage()->SetInt(ImGui::GetID(tree),expanded);
        ImGui::PopID();
        const float start=ImGui::GetCursorPosY();
        ImGui::SetNextItemOpen(true,ImGuiCond_Always);draw();
        const float height=ImGui::GetCursorPosY()-start;
        ImGui::End();ImGui::Render();return height;
    };
    const auto worldHeight=[&](bool enabled,bool open){
        world.autoCleanup=enabled;
        return treeHeight("WorldConfig","清理参数",open,[&]{WorldConfig::draw(world);});
    };
    world.minimumY=-123;
    const float hidden=worldHeight(false,true);
    const float collapsed=worldHeight(true,false);
    const float expanded=worldHeight(true,true);
    require(hidden<collapsed&&collapsed<expanded&&world.minimumY==-123,"Cleanup tree visibility or range retention failed");
    click(3,[&]{WorldConfig::draw(world);});
    require(world.minimumY==-100.f,"Minimum Y right-click reset failed");
    std::cout<<"PASS cleanup tree hidden, collapsed, expanded and retained values"<<std::endl;
    DuplicateScene sandbox;
    particles::Generators generators;generators.install(sandbox);gas::install(sandbox);
    const auto edge=sandbox.createBatchGenerator("edge",{2000,-100,-2000}).id();
    sandbox.createBatchGenerator("outside",{0,-100.01f,0});
    sandbox.createParticleGenerator("particles.fluid",{0,-100.01f,0});
    sandbox.createParticleGenerator("particles.solid",{0,-100.01f,0});
    sandbox.createParticleGenerator(gas::typeId,{0,-100.01f,0});
    auto& eye=sandbox.createObject("camera");eye.camera=std::make_unique<SceneCamera>();
    eye.camera->position={0,-100.01f,0};
    Prefab cube;cube.name=cube.modelName="Cube";cube.initializeParameters();
    auto& falling=sandbox.addObject(std::make_unique<Object>(cube.instantiate(sandbox.physics,{0,-100.01f,0},glm::vec3(1))));
    sandbox.selectObject(&falling);
    world.autoCleanup=false;world.cleanup(sandbox);
    require(sandbox.objectCount()==7,"Disabled cleanup removed objects");
    world.autoCleanup=true;sandbox.setEditing(true);world.cleanup(sandbox);
    require(sandbox.objectCount()==7,"Cleanup ran in edit mode");
    sandbox.setEditing(false);sandbox.setDebugOptions(false,true);world.cleanup(sandbox);
    require(sandbox.objectCount()==7,"Cleanup ran while paused");
    sandbox.setDebugOptions(false,false);world.cleanup(sandbox);
    require(sandbox.objectCount()==2&&sandbox.findObject(edge)&&!sandbox.selectedObject()&&sandbox.camera()==eye.camera.get(),"World cleanup removed active camera");
    const auto oldId=eye.id();
    auto& next=sandbox.createCamera("Next");
    next.camera->position={0,-200,0};
    require(sandbox.setActiveCamera(next.id()),"Switch below threshold");
    world.cleanup(sandbox);
    require(!sandbox.findObject(oldId)&&sandbox.camera()==next.camera.get(),"Protection did not follow active camera");
    auto& rig=sandbox.createBatchGenerator("rig",{0,-300,0});
    const auto nextId=next.id(),rigId=rig.id();
    auto lens=EditorState::object(next,1,false);lens.parentId=rigId;
    EditorState::restoreObject(sandbox,nextId,lens);
    const auto view=sandbox.camera()->position;
    world.cleanup(sandbox);
    auto* kept=sandbox.findObject(nextId);
    require(!sandbox.findObject(rigId)&&kept&&!kept->parentId()&&sandbox.camera()==kept->camera.get()&&sandbox.camera()->position==view,"Recursive cleanup removed or moved live camera");
    require(sandbox.destroyObject(nextId)&&!sandbox.camera(),"Manual camera deletion blocked");
    std::cout<<"PASS scene camera cleanup exemption, switching, parent removal and manual deletion"<<std::endl;
    world.minimumY=-99;world.cleanup(sandbox);
    require(!sandbox.objectCount(),"Changed world range ignored");
    auto& parent=sandbox.createBatchGenerator("root",{0,-100,0});
    auto& child=sandbox.createObject("child");const auto childId=child.id();
    auto state=EditorState::object(child,1,false);state.parentId=parent.id();
    EditorState::restoreObject(sandbox,childId,state);world.cleanup(sandbox);
    require(!sandbox.objectCount(),"World cleanup left orphan");
    sandbox.createBatchGenerator("high",{-5000,6000,5000});world.cleanup(sandbox);
    require(sandbox.objectCount()==1,"Unexpected X/Z limit or upper Y limit");
    std::cout<<"PASS minimum Y only: endpoints, generators, camera, rigid, selection, children, disabled, edit and pause"<<std::endl;
    PhysicsSettings physics;physics.useGpu=false;physics.softIterations=16;
    auto simulation=[&]{PhysicsConfig::draw(physics,false);};
    click(1,simulation);
    require(physics.useGpu==PhysicsSettings{}.useGpu&&physics.softIterations==16,"Physics compute mode reset");
    click(3,simulation);
    require(physics.softIterations==PhysicsSettings{}.softIterations,"Physics choice reset");

    physics.launchSpeed=37.f;
    physics.middleLaunch=false;
    const float launchHidden=treeHeight("PhysicsConfig","发射参数",true,simulation);
    physics.middleLaunch=true;
    const float launchClosed=treeHeight("PhysicsConfig","发射参数",false,simulation);
    const float launchOpen=treeHeight("PhysicsConfig","发射参数",true,simulation);
    require(launchHidden<launchClosed&&launchClosed<launchOpen,"Launch tree visibility failed");
    physics.particleLimit=12345;
    click(5,simulation);
    require(physics.particleLimit==PhysicsSettings{}.particleLimit&&physics.middleLaunch,"Global particle limit reset isolation");
    click(6,simulation);
    require(!physics.middleLaunch&&physics.launchSpeed==37.f,"Middle launch checkbox reset or retained speed failed");
    std::cout<<"PASS launch parameters hidden, collapsed, expanded and retained speed"<<std::endl;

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
