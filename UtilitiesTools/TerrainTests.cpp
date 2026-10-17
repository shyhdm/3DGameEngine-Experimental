#include "Core/Window.h"
#include "Editor/EditorHistory.h"
#include "Scripting/SceneBindings.h"
#include "Scripting/LuaScript.h"
#include "Scripting/LuaGameConfig.h"
#include "Imgui/ImGuiSystem.h"
#include "Imgui/TerrainPanel.h"
#include "Scene/StandardScene.h"
#include <iostream>
#include <filesystem>

using namespace engine;
static bool terrainTestsGpu=false;
static void check(bool value,const char* message){if(!value)throw std::runtime_error(message);}
static bool approx(float a,float b,float epsilon=.001f){return std::abs(a-b)<epsilon;}
class TerrainTestScene final:public Scene {
public:
    PhysicsWorld physics{terrainTestsGpu};
    ~TerrainTestScene(){objects_.clear();}
    void render(float,int,int)override{}
    PhysicsWorld* editorPhysicsWorld()noexcept override{return &physics;}
    Object* spawnPrefab(std::string_view name,glm::vec3 position,float size,bool collision=true)override {
        Prefab p;p.name=std::string(name);p.model=name=="Ground"?ModelType::Plane:(name=="Sphere"?ModelType::Sphere:ModelType::Box);p.collision=name=="Sphere"?BodyShape::Sphere:BodyShape::Box;p.modelName=Object::ModelName(p.model);
        p.physics.collision.mode=CollisionMode::Primitive;
        p.groundSlab=name=="Ground";p.isStatic=p.groundSlab;p.physics.isStatic=p.isStatic;
        if(!collision)p.physics.collision.mode=CollisionMode::None;
        return &addObject(std::make_unique<Object>(p.instantiate(physics,position,glm::vec3(size))));
    }
};
static void dataTests() {
    TerrainData terrain(33);TerrainBrush brush;brush.radius=2;brush.strength=3;
    check(terrain.brush({0,.5f,0},{20,1,30},brush,1),"Raise changes terrain");
    check(approx(terrain.sample(0,0),3),"Raise world height");check(approx(terrain.sample(.5f,.5f),0),"Brush does not affect distant vertices");
    terrain.brush({0,.5f,0},{20,1,30},brush,1,true);check(approx(terrain.sample(0,0),0),"Shift reverses raise");
    brush.tool=TerrainTool::Lower;terrain.brush({0,.5f,0},{20,1,30},brush,1);check(approx(terrain.sample(0,0),-3),"Lower allows depressions");
    brush.tool=TerrainTool::Flatten;brush.targetHeight=5;
    for(int i=0;i<60;++i)terrain.brush({0,.5f,0},{20,1,30},brush,1.f/60);
    check(terrain.sample(0,0)>4,"Flatten approaches target");
    const float peak=terrain.sample(0,0);brush.tool=TerrainTool::Smooth;terrain.brush({0,.5f,0},{20,1,30},brush,1);
    check(terrain.sample(0,0)<peak,"Smooth reduces a spike");
    brush.tool=TerrainTool::Paint;const auto heights=terrain.heights;
    terrain.brush({0,.5f,0},{20,1,30},brush,1);check(terrain.colors[terrain.index(16,16)].g<1,"Color brush paints");check(heights==terrain.heights,"Color paint preserves geometry");
    const auto paint=terrain.colors[terrain.index(16,16)];terrain.brush({0,.5f,0},{20,1,30},brush,1,true);
    check(terrain.colors[terrain.index(16,16)].g>paint.g,"Shift erases paint");
    TerrainData plane(33);for(int z=0;z<33;++z)for(int x=0;x<33;++x)plane.heights[plane.index(x,z)]=float(x)/32+2.f*z/32;
    const auto resampled=plane.resampled(65);check(approx(resampled.sample(.1f,.2f),2),"Resampling preserves planar heights");
    const auto points=plane.positions();const auto indices=plane.indices();
    for(std::size_t i=0;i<indices.size();i+=3)check(glm::cross(points[indices[i+1]]-points[indices[i]],points[indices[i+2]]-points[indices[i]]).y>0,"Terrain winding faces upwards");
    TerrainData fast(33),slow(33);brush.tool=TerrainTool::Raise;
    fast.brush({0,.5f,0},{20,2,30},brush,1);
    for(int i=0;i<100;++i)slow.brush({0,.5f,0},{20,2,30},brush,.01f);
    check(approx(fast.sample(0,0),slow.sample(0,0)),"Raise rate independent of frame rate");check(approx(fast.sample(0,0),1.5f),"Height respects Y scale");
    check(!fast.brush({0,.5f,0},{0,1,1},brush,1),"Reject zero scale");
}
static void runLua(lua_State* L,const std::string& source){if(luaL_dostring(L,source.c_str())!=LUA_OK)throw std::runtime_error(lua_tostring(L,-1));}
static void heightfieldTests() {
    TerrainTestScene scene;auto* ground=scene.spawnPrefab("Ground",{0,0,0},20);
    auto data=std::make_shared<TerrainData>(33);
    for(int z=0;z<33;++z)for(int x=0;x<33;++x)
        data->heights[data->index(x,z)]=std::sin(float(x)*.31f)*2.f+std::cos(float(z)*.19f)*.7f-float(z)*.08f;
    ground->setTerrain(data,true);
    const physx::PxQueryFilterData staticOnly(physx::PxQueryFlag::eSTATIC);
    for(float x:{-.49f,-.271f,-.013f,.157f,.483f})for(float z:{-.487f,-.193f,.007f,.233f,.479f}) {
        physx::PxRaycastBuffer hit;
        check(scene.physics.GetScene().raycast({20*x,30,20*z},{0,-1,0},100,hit,physx::PxHitFlag::eDEFAULT,staticOnly)&&hit.hasBlock,"Heightfield raycast covers terrain");
        check(approx(hit.block.position.y,data->sample(x,z),.001f),"Heightfield rows, columns, diagonal and negative heights match visible terrain");
    }
    auto transform=ground->transform();transform.scale={13,2,37};transform.rotationDegrees={8,29,4};ground->setTransform(transform);
    const auto matrix=ground->matrix();const auto up=glm::normalize(glm::vec3(matrix[1]));
    for(glm::vec2 uv:{glm::vec2(-.2f,.13f),glm::vec2(.31f,-.27f)}) {
        const auto point=glm::vec3(matrix*glm::vec4(uv.x,.5f+data->sample(uv.x,uv.y),uv.y,1));const auto origin=point+up*20.f;
        physx::PxRaycastBuffer hit;
        check(scene.physics.GetScene().raycast({origin.x,origin.y,origin.z},{-up.x,-up.y,-up.z},100,hit,physx::PxHitFlag::eDEFAULT,staticOnly)&&approx(hit.block.distance,20,.002f),"Heightfield offset follows all transform axes");
    }
    for(float height:{0.f,-3.f,5.f}) {
        auto flat=std::make_shared<TerrainData>(65);std::fill(flat->heights.begin(),flat->heights.end(),height);ground->setTerrain(flat,true);
        physx::PxShape* shape=nullptr;ground->body->GetActor()->getShapes(&shape,1);
        const auto& geometry=static_cast<const physx::PxHeightFieldGeometry&>(shape->getGeometry());
        check(geometry.isValid()&&geometry.heightField->getNbRows()==65,"Flat heightfields and resolution changes remain valid");
    }
    const auto* actor=ground->body->GetActor();auto invalid=std::make_shared<TerrainData>(33);invalid->heights[0]=std::numeric_limits<float>::quiet_NaN();
    bool rejected=false;try{ground->setTerrain(invalid,true);}catch(...){rejected=true;}
    check(rejected&&ground->body->GetActor()==actor&&ground->meshRenderer->terrain!=invalid,"Invalid heightfield replacement is transactional");
}
static void localHeightfieldTests() {
    using namespace physx;
    TerrainTestScene scene;auto* ground=scene.spawnPrefab("Ground",{0,0,0},20);
    auto data=std::make_shared<TerrainData>(65);ground->setTerrain(data,true);
    PxShape* shape=nullptr;ground->body->GetActor()->getShapes(&shape,1);
    auto* field=static_cast<const PxHeightFieldGeometry&>(shape->getGeometry()).heightField;
    std::vector<PxHeightFieldSample> original(65*65);field->saveCells(original.data(),PxU32(original.size()*sizeof(PxHeightFieldSample)));
    auto timestamp=field->getTimestamp();
    for(int frame=1;frame<=20;++frame) {
        auto next=std::make_shared<TerrainData>(*data);
        for(int x=20;x<=24;++x)for(int z=38;z<=45;++z)next->heights[next->index(x,z)]=float(frame)*.1f+float(x-20)*.03f;
        ground->meshRenderer->terrain=next;ground->syncTerrainCollision();
        PxShape* current=nullptr;ground->body->GetActor()->getShapes(&current,1);
        check(current==shape&&static_cast<const PxHeightFieldGeometry&>(current->getGeometry()).heightField==field,"Brush updates reuse native shape and heightfield");
        check(field->getTimestamp()==++timestamp,"Each edited frame updates collision without throttling");
        PxRaycastBuffer hit;
        check(scene.physics.GetScene().raycast({(22.f/64-.5f)*20,30,(41.f/64-.5f)*20},{0,-1,0},100,hit,PxHitFlag::eDEFAULT,PxQueryFilterData(PxQueryFlag::eSTATIC))&&approx(hit.block.position.y,next->heights[next->index(22,41)],.002f),"Local collision is immediately queryable with correct axes");
        data=next;
    }
    for(int x=0;x<65;++x)for(int z=0;z<65;++z)if(x<20||x>24||z<38||z>45)
        check(field->getSample(PxU32(x),PxU32(z)).height==original[std::size_t(x)*65+z].height,"Samples outside edited rectangle remain unchanged");
    auto single=std::make_shared<TerrainData>(*data);single->heights[single->index(0,64)]=-2;
    ground->setTerrain(single,true);check(field->getTimestamp()==++timestamp&&field->getSample(0,64).height<0,"One-sample edge edits work");
    auto painted=std::make_shared<TerrainData>(*single);painted->colors[0]={.2f,.3f,.4f};ground->setTerrain(painted,true);
    check(field->getTimestamp()==timestamp,"Color edits do not update collision samples");
    auto invalid=std::make_shared<TerrainData>(*painted);invalid->heights[0]=std::numeric_limits<float>::quiet_NaN();bool rejected=false;
    try{ground->setTerrain(invalid,true);}catch(...){rejected=true;}
    check(rejected&&field->getTimestamp()==timestamp&&ground->meshRenderer->terrain==painted,"Invalid local updates preserve collision and data");
    auto high=std::make_shared<TerrainData>(*painted);high->heights[high->index(32,32)]=100;
    ground->setTerrain(high,true);PxRaycastBuffer highHit;
    check(scene.physics.GetScene().raycast({0,150,0},{0,-1,0},200,highHit,PxHitFlag::eDEFAULT,PxQueryFilterData(PxQueryFlag::eSTATIC))&&approx(highHit.block.position.y,100,.01f),"Quantization overflow rebuilds without clipping terrain");
    auto flat=std::make_shared<TerrainData>(65);ground->setTerrain(flat,true);
    RigidBodyDesc ball;ball.shape=BodyShape::Sphere;ball.size=glm::vec3(1);ball.position={0,.5f,0};RigidBody sphere(scene.physics,ball);
    auto* dynamic=const_cast<PxRigidActor*>(sphere.GetActor())->is<PxRigidDynamic>();dynamic->putToSleep();
    auto lowered=std::make_shared<TerrainData>(*flat);for(int x=28;x<=36;++x)for(int z=28;z<=36;++z)lowered->heights[lowered->index(x,z)]=-1;
    ground->setTerrain(lowered,true);check(!dynamic->isSleeping(),"Terrain editing wakes resting dynamic bodies in affected region");
    for(int i=0;i<30;++i)scene.physics.Update(1.f/60);
    check(sphere.GetPosition().y<0,"Resting body follows lowered terrain");
}

static void terrainDemoTests() {
    const auto path=std::filesystem::path(__FILE__).parent_path().parent_path()/"Assets/Scripts/Scene/TerrainDemo.lua";
    const auto assets=path.parent_path().parent_path().parent_path();
    MaterialLibrary::replace(MaterialLibrary::read(assets/"Scripts/Config/Materials.lua",assets));
    const auto game=LuaGameConfig::load(assets/"Scripts/Config/Game.lua");
    check(std::any_of(game.scenes.begin(),game.scenes.end(),[&](const auto& entry){return entry.name=="TerrainDemo"&&std::filesystem::equivalent(entry.script,path);}),"Config folder resolves scene paths relative to Scripts");
    check(std::filesystem::is_regular_file(assets/"Scripts/Config/Prefabs.lua"),"Prefab configuration is in Config");
    std::vector<float> saved;
    for(int reload=0;reload<2;++reload) {
        TerrainTestScene scene;LuaScript script(scene);
        if(!script.load(path))throw std::runtime_error(script.error());
        Object* ground=nullptr;for(const auto& object:scene.objects())if(object->name=="Terrain Demo")ground=object.get();
        check(ground&&scene.objectCount()==12,"Terrain demo script creates terrain, summit markers, balls, camera and light");
        const auto& data=*ground->meshRenderer->terrain;
        check(data.resolution==33&&data.heights.size()==1089,"Lua scene restores explicit terrain samples");
        const auto [low,high]=std::minmax_element(data.heights.begin(),data.heights.end());
        check(*low<-.5f&&*high>6,"Demo includes valleys and raised hills");
        physx::PxRaycastBuffer hit;
        check(scene.physics.GetScene().raycast({-5,30,-4},{0,-1,0},100,hit,physx::PxHitFlag::eDEFAULT,physx::PxQueryFilterData(physx::PxQueryFlag::eSTATIC))&&approx(hit.block.position.y,data.sample(-5.f/40,-4.f/40),.002f),"Lua height data restores matching native terrain collision");
        if(reload==0)saved=data.heights;else check(saved==data.heights,"Reload restores identical saved Lua height data");
        for(int frame=0;frame<360;++frame)scene.physics.Update(1.f/60);
    }
}

static void terrainJsonTests(const std::filesystem::path& directory) {
    const auto assets=directory/"JsonAssets";std::filesystem::create_directories(assets/"Data/Terrains");
    TerrainTestScene scene;SceneBindings bindings(scene);bindings.setScriptPath(assets/"Scripts/Scene/test.lua");
    std::unique_ptr<lua_State,decltype(&lua_close)> state(luaL_newstate(),lua_close);auto* L=state.get();luaL_openlibs(L);bindings.registerAll(L);
    nlohmann::json data{{"version",1},{"enabled",true},{"resolution",17},{"heights",std::vector<float>(289,2.25f)}};
    data["colors"]=nlohmann::json::array();for(int i=0;i<289;++i)data["colors"].push_back({.2,.4,.6});
    const auto file=assets/"Data/Terrains/test.json";
    const auto write=[&]{std::ofstream output(file,std::ios::binary|std::ios::trunc);output<<data.dump();};write();
    runLua(L,"local t=scene.read_terrain('Data/Terrains/test.json'); assert(t.resolution==17 and #t.heights==289); g=assert(scene.spawn('Ground',0,0,0,20,{terrain=t})); assert(math.abs(scene.terrain_height(g,.5,.5)-2.25)<.0001)");
    auto* ground=scene.objectAt(0);check(glm::length(ground->meshRenderer->terrain->colors[0]-glm::vec3(.2f,.4f,.6f))<.0001f,"JSON restores terrain colors");
    data["heights"][0]="invalid";write();runLua(L,"assert(not pcall(function() scene.read_terrain('Data/Terrains/test.json') end))");
    data["heights"][0]=1;data["colors"][0][1]=2;write();runLua(L,"assert(not pcall(function() scene.read_terrain('Data/Terrains/test.json') end))");
    data["colors"][0][1]=.4;data["heights"].erase(data["heights"].end()-1);write();runLua(L,"assert(not pcall(function() scene.read_terrain('Data/Terrains/test.json') end))");
    runLua(L,"assert(not pcall(function() scene.read_terrain('Data/Terrains/missing.json') end)); assert(math.abs(scene.terrain_height(g,.5,.5)-2.25)<.0001)");
}

static void integrationTests(const std::filesystem::path& directory) {
    WindowConfig config;config.visible=false;config.width=320;config.height=240;Window window(config);
    ImGuiSystem ui(window);
    {
        TerrainTestScene scene;auto* ground=scene.spawnPrefab("Ground",{0,0,0},20);scene.selectObject(ground);
        auto data=std::make_shared<TerrainData>(33);TerrainBrush brush;brush.strength=3;brush.radius=4;data->brush({0,.5f,0},{20,1,20},brush,1);
        const auto* actor=ground->body->GetActor();ground->setTerrain(data,true);check(actor==ground->body->GetActor(),"Terrain preserves actor identity");
        physx::PxShape* terrainShape=nullptr;ground->body->GetActor()->getShapes(&terrainShape,1);
        check(terrainShape&&terrainShape->getGeometry().getType()==physx::PxGeometryType::eHEIGHTFIELD,"Terrain uses native PhysX heightfield geometry");
        check(terrainShape->getSimulationFilterData().word3==HeightFieldCollision::filterTag,"Heightfield contacts use compatible contact generation");
        const auto& mesh=ground->meshRenderer->terrainMesh();float visualDistance=100;glm::vec3 normal;
        check(mesh.raycast(ground->matrix(),{0,20,0},{0,-1,0},visualDistance,normal),"Visible terrain is pickable");
        physx::PxRaycastBuffer hit;const physx::PxQueryFilterData staticOnly(physx::PxQueryFlag::eSTATIC);
        check(scene.physics.GetScene().raycast({0,20,0},{0,-1,0},100,hit,physx::PxHitFlag::eDEFAULT,staticOnly)&&hit.hasBlock,"Terrain has collision");
        check(approx(hit.block.distance,visualDistance),"Visual and collision surfaces agree");check(normal.y>.9f,"Normals point upward");
        RigidBodyDesc ball;ball.shape=BodyShape::Sphere;ball.size=glm::vec3(1);ball.position={0,10,0};RigidBody sphere(scene.physics,ball);
        for(int i=0;i<300;++i)scene.physics.Update(1.f/60);
        check(sphere.GetPosition().y>data->sample(0,0)&&sphere.GetPosition().y<data->sample(0,0)+1,"Dynamic body rests on sculpted terrain");
        EditorHistory history;history.beginFrame(&scene);EditorHistory::touch(ground);
        auto raised=std::make_shared<TerrainData>(*data);raised->brush({0,.5f,0},{20,1,20},brush,1);ground->setTerrain(raised,true);history.endFrame();
        check(approx(data->sample(0,0),3),"Published terrain snapshot remains immutable");
        check(history.undo(),"Undo terrain edit");ground=scene.findObject(ground->id());check(approx(ground->meshRenderer->terrain->sample(0,0),3),"Undo restores heights");
        hit=physx::PxRaycastBuffer{};check(scene.physics.GetScene().raycast({0,20,0},{0,-1,0},100,hit,physx::PxHitFlag::eDEFAULT,staticOnly)&&approx(hit.block.position.y,3),"Undo restores terrain collision");
        check(history.redo(),"Redo terrain edit");check(approx(ground->meshRenderer->terrain->sample(0,0),6),"Redo restores heights");
        hit=physx::PxRaycastBuffer{};check(scene.physics.GetScene().raycast({0,20,0},{0,-1,0},100,hit,physx::PxHitFlag::eDEFAULT,staticOnly)&&approx(hit.block.position.y,6),"Redo restores terrain collision");
        ground->setTerrain(ground->meshRenderer->terrain,false);hit=physx::PxRaycastBuffer{};
        check(scene.physics.GetScene().raycast({0,20,0},{0,-1,0},100,hit,physx::PxHitFlag::eDEFAULT,staticOnly)&&approx(hit.block.position.y,0),"Disabling terrain restores ground collision");
        ground->setTerrain(ground->meshRenderer->terrain,true);check(approx(ground->meshRenderer->terrain->sample(0,0),6),"Re-enable retains sculpting");
        auto transform=ground->transform();transform.rotationDegrees={10,25,0};transform.scale={30,1,40};ground->setTransform(transform);
        const auto worldTop=glm::vec3(ground->matrix()*glm::vec4(0,6.5f,0,1));const auto worldUp=glm::normalize(glm::vec3(ground->matrix()[1]));
        const auto origin=worldTop+worldUp*20.f;hit=physx::PxRaycastBuffer{};
        check(scene.physics.GetScene().raycast({origin.x,origin.y,origin.z},{-worldUp.x,-worldUp.y,-worldUp.z},100,hit,physx::PxHitFlag::eDEFAULT,staticOnly)&&approx(hit.block.distance,20,.02f),"Collision follows ground rotation and nonuniform scale");
        lua_State* L=luaL_newstate();luaL_openlibs(L);SceneBindings bindings(scene);bindings.registerAll(L);
        runLua(L,"g=assert(scene.spawn('Ground',30,0,0,20,{terrain=true,resolution=65,height=2})); assert(math.abs(scene.terrain_height(g,.5,.5)-2)<.001); assert(scene.set_terrain(g,false)); assert(scene.set_terrain(g,{enabled=true,resolution=33,height=4})); assert(math.abs(scene.terrain_height(g,.5,.5)-4)<.001)");
        runLua(L,"assert(scene.save_terrain==nil and scene.load_terrain==nil); assert(scene.set_terrain(g,{height=1})); assert(math.abs(scene.terrain_height(g,.5,.5)-1)<.001)");
        runLua(L,"assert(not pcall(function() scene.set_terrain(g,{resolution=1000}) end)); assert(not pcall(function() scene.set_static(g,false) end)); assert(not pcall(function() scene.spawn('Cube',0,0,0,1,{terrain=true}) end))");
        runLua(L,"local h={}; for i=1,17*17 do h[i]=i*.001 end; assert(scene.set_terrain(g,{resolution=17,heights=h})); assert(math.abs(scene.terrain_height(g,0,0)-.001)<.00001); assert(math.abs(scene.terrain_height(g,1,1)-.289)<.00001); h[2]=0/0; assert(not pcall(function() scene.set_terrain(g,{resolution=17,heights=h}) end)); assert(math.abs(scene.terrain_height(g,0,0)-.001)<.00001); assert(not pcall(function() scene.set_terrain(g,{resolution=17,heights={1}}) end))");
        const auto count=scene.objectCount();runLua(L,"assert(not pcall(function() scene.spawn('Ground',0,0,0,1,{terrain=true,resolution=999}) end))");check(scene.objectCount()==count,"Failed Lua spawn does not leave an object");
        runLua(L,"g2=assert(scene.spawn('Ground',60,0,0,20,{terrain={enabled=true,resolution=33,height=2}})); assert(math.abs(scene.terrain_height(g2,.5,.5)-2)<.001); g3=assert(scene.spawn('Ground',90,0,0,20,true,true)); assert(scene.terrain_height(g3,.5,.5)==0); assert(not pcall(function() scene.spawn('Ground',0,0,0,20,{terrain='invalid'}) end))");
        for(float width:{250.f,450.f,900.f})for(int tool=0;tool<5;++tool) {
            ui.beginFrame();ImGui::SetNextWindowSize({width,680});ImGui::Begin("Terrain parameters");
            scene.terrainEditor().brush.tool=static_cast<TerrainTool>(tool);TerrainPanel::draw(scene,*ground);
            ImGui::End();ui.render();check(glGetError()==GL_NO_ERROR,"Terrain parameter panel renders for all tools and widths");
        }
        heightfieldTests();
        localHeightfieldTests();
        terrainDemoTests();
        terrainJsonTests(directory);
        lua_close(L);
    }
}
static void standardSceneGpuTests() {
    WindowConfig config;config.visible=false;config.width=320;config.height=240;Window window(config);ImGuiSystem ui(window);
    const auto assets=std::filesystem::path(__FILE__).parent_path().parent_path()/"Assets";
    const auto shader=ShaderAssets::lighting(assets/"Shaders");
    auto resources=std::make_shared<SceneRenderResources>();
    for(int round=0;round<3;++round)for(const char* name:{"Default","TerrainDemo"}) {
        std::cout<<"SCENE "<<name<<" round "<<round<<std::endl;
        StandardScene scene(shader,assets/"Scripts/Scene"/(std::string(name)+".lua"),true,resources);scene.onEnter();
        check(scene.editorPhysicsWorld()->UsesGpu(),"Scene switching retains GPU dynamics");
        for(int frame=0;frame<240;++frame)scene.update(1.f/60);
        scene.releaseRenderSceneResources();scene.onExit();
    }
}

int main(int argc,char** argv) {
    try{if(argc<2||argc>3)throw std::runtime_error("Expected test output directory and optional --gpu");terrainTestsGpu=argc==3&&std::string_view(argv[2])=="--gpu";const std::filesystem::path directory=argv[1];std::filesystem::create_directories(directory);
        if(argc==3&&std::string_view(argv[2])=="--gpu-scenes"){standardSceneGpuTests();return 0;}
        dataTests();std::cout<<"PASS: brush, interpolation, resampling and winding\n";
        integrationTests(directory);std::cout<<"PASS: mesh picking, physics, undo/redo and Lua terrain API\n";return 0;
    }catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}
}
