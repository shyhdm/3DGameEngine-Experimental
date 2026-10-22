#include "Imgui/TerrainPanel.h"
#include "Scene/TerrainStreaming.h"
#include <iostream>
#include <set>
#include <tuple>

using namespace engine;
static void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
class ResolutionScene final:public Scene {
public:
    PhysicsWorld physics{false};
    std::unique_ptr<TerrainStreaming> terrain;
    int applications=0;
    ~ResolutionScene(){terrain.reset();objects_.clear();}
    void render(float,int,int)override{}
    PhysicsWorld* editorPhysicsWorld()noexcept override{return &physics;}
    Object* spawnPrefab(std::string_view name,glm::vec3 position,float size,bool collision=true)override {
        Prefab p;p.name=std::string(name);p.model=ModelType::Plane;p.modelName=Object::ModelName(p.model);p.collision=BodyShape::Box;
        p.groundSlab=true;p.isStatic=true;p.physics.isStatic=true;p.physics.collision.mode=collision?CollisionMode::Primitive:CollisionMode::None;
        return &addObject(std::make_unique<Object>(p.instantiate(physics,position,glm::vec3(size))));
    }
    int terrainWorldResolution(Object::Id)const override{return terrain->resolution();}
    void setTerrainResolution(Object::Id,int value,const std::function<void(Object&)>& capture={})override{++applications;terrain->setResolution(value,capture);}
    void configureTerrain(Object& object,std::shared_ptr<const TerrainData> data,bool enabled)override{++applications;object.setTerrain(std::move(data),enabled);}
};
static Object& tile(ResolutionScene& scene,Object& root){
    for(const auto& object:scene.objects())if(object.get()!=&root&&object->meshRenderer&&object->meshRenderer->terrainOwner==root.id())return *object;
    throw std::runtime_error("Missing internal terrain tile");
}
static void checkGeometry(Object& object,int resolution){
    const auto& data=*object.meshRenderer->terrain;
    require(data.resolution==resolution,"Render source did not apply the final resolution");
    const auto patch=buildTerrainPatch(data,0,0,resolution-1,resolution-1,1,{1,1,1,1});
    require(patch.vertices.size()==std::size_t(resolution)*resolution,"Render patch uses stale vertex density");
    physx::PxShape* shape=nullptr;const auto* actor=object.body->GetActor();
    require(actor->getNbShapes()==1&&actor->getShapes(&shape,1),"Expected one CPU terrain heightfield");
    if(data.visibleBounds!=glm::vec4(-.5f,-.5f,.5f,.5f)) {
        require(shape->getGeometry().getType()==physx::PxGeometryType::eTRIANGLEMESH,"Cropped terrain must retain its nonuniform edge cells");
        const auto grid=data.baseGrid();const auto* mesh=static_cast<const physx::PxTriangleMeshGeometry&>(shape->getGeometry()).triangleMesh;
        require(mesh->getNbTriangles()==grid.indices.size()/3,"Collision triangle count differs from the base render grid");
        using Point=std::tuple<int,int,int>;
        const auto key=[](glm::vec3 p){return Point{int(std::round(p.x*1000000)),int(std::round(p.y*1000000)),int(std::round(p.z*1000000))};};
        std::set<Point> expected,actual;for(auto p:grid.vertices)expected.insert(key(p));
        for(physx::PxU32 i=0;i<mesh->getNbVertices();++i){const auto p=mesh->getVertices()[i];actual.insert(key({p.x,p.y,p.z}));}
        require(expected==actual,"Collision vertices differ from the base render sampling positions");
        return;
    }
    require(shape->getGeometry().getType()==physx::PxGeometryType::eHEIGHTFIELD,"Full tiles must retain their heightfield");
    const auto& geometry=static_cast<const physx::PxHeightFieldGeometry&>(shape->getGeometry());
    require(geometry.heightField->getNbRows()==physx::PxU32(resolution)&&geometry.heightField->getNbColumns()==physx::PxU32(resolution),"Collision density differs from render data");
}
struct Ui {
    ImVec2 slider{};
    Ui(){ImGui::CreateContext();auto& io=ImGui::GetIO();io.IniFilename=nullptr;io.DisplaySize={600,200};io.DeltaTime=1.f/60;io.ConfigInputTrickleEventQueue=false;unsigned char* pixels;int width,height;io.Fonts->GetTexDataAsRGBA32(&pixels,&width,&height);}
    ~Ui(){ImGui::DestroyContext();}
    void frame(ResolutionScene& scene,Object& object,float x,float y,bool down){
        auto& io=ImGui::GetIO();io.AddMousePosEvent(x,y);io.AddMouseButtonEvent(0,down);
        ImGui::NewFrame();ImGui::SetNextWindowPos({0,0});ImGui::SetNextWindowSize({600,200});
        ImGui::Begin("Resolution",nullptr,ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoResize);
        ImGui::PushID(&object);ImGui::SetNextItemWidth(300);TerrainPanel::resolutionControl(scene,object);slider=ImGui::GetItemRectMin();
        ImGui::PopID();ImGui::End();ImGui::Render();
    }
    void drag(ResolutionScene& scene,Object& object,Object& geometry,bool managed){
        const int previous=managed?scene.terrain->resolution():object.meshRenderer->terrain->resolution;
        frame(scene,object,-100,-100,false);const auto start=slider;const float y=start.y+8;
        frame(scene,object,start.x+30,y,false);
        const auto original=geometry.meshRenderer->terrain;
        frame(scene,object,start.x+30,y,true);
        frame(scene,object,start.x+70,y,true);
        frame(scene,object,start.x+100,y,true);
        require(scene.applications==0,"Dragging rebuilt geometry before release");
        require(geometry.meshRenderer->terrain==original,"Dragging changed the render source");checkGeometry(geometry,previous);
        frame(scene,object,start.x+100,y,false);
        const int final=managed?scene.terrain->resolution():object.meshRenderer->terrain->resolution;
        std::cout<<"release managed="<<managed<<" before="<<previous<<" after="<<final<<" commits="<<scene.applications<<" status="<<scene.terrainEditor().status<<'\n';
        require(final>previous&&scene.applications==1,"Release did not apply the final value exactly once");checkGeometry(geometry,final);
        frame(scene,object,start.x+100,y,false);frame(scene,object,start.x+100,y,false);
        require(scene.applications==1,"Idle frames repeated the resolution update");
    }
};
int main()try{
    ResolutionScene scene;Ui ui;
    auto* root=scene.spawnPrefab("Ground",{0,0,0},20);
    scene.terrain=std::make_unique<TerrainStreaming>(scene,*root,std::make_shared<TerrainData>(33));
    scene.terrain->setResolution(33);auto& internal=tile(scene,*root);checkGeometry(internal,33);
    ui.drag(scene,*root,internal,true);
    const auto bounds=internal.meshRenderer->terrain->visibleBounds;
    scene.terrain->setResolution(17);checkGeometry(internal,17);
    scene.terrain->setResolution(129);checkGeometry(internal,129);
    require(internal.meshRenderer->terrain->visibleBounds==bounds&&root->terrainSize()==glm::vec2(20),"Resolution changed terrain dimensions or bounds");
    // The 8m POM surface is a crop of a 1280m tile, not a million-sample
    // heightfield squeezed into 8m. Validate the actual cooked PhysX mesh.
    scene.terrain->resize(root->id(),{8,8});scene.terrain->setResolution(1025);checkGeometry(internal,1025);
    const auto& data=*internal.meshRenderer->terrain;const auto grid=data.baseGrid();
    require(grid.vertices.size()==81&&grid.indices.size()/3==128,"8m/1025 crop should keep 8x8 rendered cells including its two partial edge cells");
    // Independently count nondegenerate triangles of the full-resolution
    // render lattice after applying the shader's clamp, excluding skirt faces.
    std::size_t rendered=0;
    for(int z=0;z<1024;++z)for(int x=0;x<1024;++x){const auto a=data.position(x,z),b=data.position(x+1,z),c=data.position(x,z+1),d=data.position(x+1,z+1);for(auto n:{glm::cross(c-a,b-a),glm::cross(c-b,d-b)})if(glm::dot(n,n)>1e-18f)++rendered;}
    require(rendered==grid.indices.size()/3,"Actual clamped render lattice has a different surface triangle count");
    physx::PxShape* original=nullptr;internal.body->GetActor()->getShapes(&original,1);
    for(bool enabled:{false,true,false}){root->meshRenderer->terrainLodEnabled=enabled;root->meshRenderer->terrainLodStrength=enabled?8.f:.25f;scene.terrain->synchronize();physx::PxShape* current=nullptr;internal.body->GetActor()->getShapes(&current,1);require(current==original,"Visual LOD change rebuilt collision");}
    auto color=std::make_shared<TerrainData>(data);color->colors[0]={.2f,.3f,.4f};internal.setTerrain(color,true);physx::PxShape* current=nullptr;internal.body->GetActor()->getShapes(&current,1);require(current==original,"Color-only change rebuilt collision");
    auto changed=std::make_shared<TerrainData>(*color);changed->heights[changed->index(512,512)]=.4f;internal.setTerrain(changed,true);checkGeometry(internal,1025);
    const auto matrix=internal.terrainMatrix();const auto point=glm::vec3(matrix*glm::vec4(0,.9f,0,1)),up=glm::normalize(glm::vec3(matrix[1]));
    const auto rayOrigin=point+up*10.f;physx::PxRaycastBuffer hit;
    require(scene.physics.GetScene().raycast({rayOrigin.x,rayOrigin.y,rayOrigin.z},{-up.x,-up.y,-up.z},20,hit)&&glm::length(glm::vec3(hit.block.position.x,hit.block.position.y,hit.block.position.z)-point)<.001f,"Height edits did not update the cropped collision");
    const auto edge=glm::vec3(matrix*glm::vec4(changed->visibleBounds.z+.0001f,.5f,0,1))+up*10.f;
    physx::PxRaycastBuffer outside;require(!scene.physics.GetScene().raycast({edge.x,edge.y,edge.z},{-up.x,-up.y,-up.z},20,outside),"Cropped collision extends outside the rendered surface");
    auto* raw=scene.spawnPrefab("Ground",{100,0,0},20);raw->setTerrain(std::make_shared<TerrainData>(33),true);scene.applications=0;
    ui.drag(scene,*raw,*raw,false);
    std::cout<<"PASS no-window drag/release, cropped render/collision vertices and triangles, full-tile heightfield, stable collision across LOD/color changes, height edits and exact bounds\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}
