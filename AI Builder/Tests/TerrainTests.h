#include "Core/Window.h"
#include "Editor/EditorHistory.h"
#include "Scripting/SceneBindings.h"
#include "Scripting/LuaScript.h"
#include "Scripting/LuaGameConfig.h"
#include "Imgui/ImGuiSystem.h"
#include "Imgui/TerrainPanel.h"
#include "Imgui/ObjectPanels.h"
#include "Rendering/Preview/PrefabCollisionPreview.h"
#include "Scene/StandardScene.h"
#include <iostream>
#include <filesystem>
#include <thread>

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
    {
        TerrainSamples<int> samples;samples.resize(300,2);auto snapshot=samples;samples[255]=7;
        check(std::as_const(snapshot)[255]==2&&samples.sharedPages(snapshot)==1,"Sample writes copy only one storage page");
        samples.resize(200);samples.resize(400,9);check(std::as_const(samples)[199]==2&&std::as_const(samples)[200]==9&&std::as_const(samples)[399]==9,"Paged sample resizing preserves prefix and initializes the grown tail");
        std::fill(samples.begin(),samples.end(),3);check(std::all_of(std::as_const(samples).begin(),std::as_const(samples).end(),[](int value){return value==3;}),"Paged iterators support Lua bulk writes and const traversal");
        const TerrainData original(1025);auto edited=original;TerrainBrush local;local.radius=5;local.strength=2;
        check(edited.brush({0,.5f,0},{1280,1,1280},local,.1f),"High resolution local brush changes samples");
        const auto dirty=edited.changedBounds(original);const auto pages=original.heights.sharedPages(original.heights);
        check(dirty.x>=508&&dirty.y>=508&&dirty.z<=516&&dirty.w<=516,"Brush differences track the exact local sample rectangle");
        check(edited.heights.sharedPages(original.heights)>pages-20&&edited.colors.sharesStorage(original.colors),"Undo snapshots retain untouched pages and height strokes share all color data");
        auto painted=edited;local.tool=TerrainTool::Paint;painted.brush({0,.5f,0},{1280,1,1280},local,.1f);
        check(painted.heights.sharesStorage(edited.heights)&&painted.colors.sharedPages(edited.colors)>pages-20,"Color strokes preserve height storage and copy only touched color pages");
        check(original.sample(0,0)==0&&edited.sample(0,0)>.1f,"Paged history preserves immutable stroke snapshots");
    }
    {
        TerrainData source(1025);auto clipped=source;clipped.visibleBounds={-.4f,-.5f,.3f,.5f};
        check(source.heights.sharesStorage(clipped.heights)&&source.colors.sharesStorage(clipped.colors),"Bounds-only edits share immutable terrain samples");
        clipped.heights[0]=4;check(!source.heights.sharesStorage(clipped.heights)&&source.heights[0]==0,"Height edit detaches storage without changing snapshots");
        check(source.colors.sharesStorage(clipped.colors),"Height edits preserve shared color storage");
    }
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
    const auto matrix=ground->terrainMatrix();const auto up=glm::normalize(glm::vec3(matrix[1]));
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
static void terrainGpuPatchTests() {
    using namespace physx;terrainTestsGpu=true;TerrainTestScene scene;auto* ground=scene.spawnPrefab("Ground",{0,0,0},256);
    auto data=std::make_shared<TerrainData>(257);ground->setTerrain(data,true);auto* actor=ground->body->GetActor();check(actor->getNbShapes()==4,"GPU terrain collision uses bounded native heightfield patches");
    std::vector<PxShape*> shapes(actor->getNbShapes());actor->getShapes(shapes.data(),PxU32(shapes.size()));
    const auto stamps=[&]{std::vector<PxU32> result;for(auto* shape:shapes){const auto& geometry=static_cast<const PxHeightFieldGeometry&>(shape->getGeometry());check(geometry.heightField->getNbRows()<=129&&geometry.heightField->getNbColumns()<=129,"GPU terrain collision patches retain the original sample spacing");result.push_back(geometry.heightField->getTimestamp());}return result;};
    const auto verify=[&](const TerrainData& terrain){for(glm::vec2 uv:{glm::vec2(-.375f),glm::vec2(-.001f,.001f),glm::vec2(0),glm::vec2(.15f,-.1f)}){if(uv.x<terrain.visibleBounds.x||uv.y<terrain.visibleBounds.y||uv.x>terrain.visibleBounds.z||uv.y>terrain.visibleBounds.w)continue;const auto point=glm::vec3(ground->terrainMatrix()*glm::vec4(uv.x,.5f+terrain.sample(uv.x,uv.y),uv.y,1));PxRaycastBuffer hit;const bool found=scene.physics.GetScene().raycast({point.x,point.y+10,point.z},{0,-1,0},30,hit,PxHitFlag::eDEFAULT,PxQueryFilterData(PxQueryFlag::eSTATIC));if(!found||!hit.hasBlock||!approx(hit.block.distance,10,.002f))std::cerr<<"collision uv="<<uv.x<<","<<uv.y<<" distance="<<hit.block.distance<<" expectedY="<<point.y<<" bounds="<<terrain.visibleBounds.x<<","<<terrain.visibleBounds.y<<","<<terrain.visibleBounds.z<<","<<terrain.visibleBounds.w<<std::endl;check(found&&hit.hasBlock&&approx(hit.block.distance,10,.002f),"Patched terrain collision matches source heights across internal seams and cropped bounds");}};
    verify(*data);const auto before=stamps();auto edited=std::make_shared<TerrainData>(*data);edited->heights[edited->index(32,32)]=1;ground->setTerrain(edited,true);auto after=stamps();std::size_t changed=0;for(std::size_t i=0;i<before.size();++i)changed+=before[i]!=after[i];check(changed==1&&ground->body->GetActor()==actor,"A local brush changes only one native collision patch without replacing the actor");verify(*edited);
    auto seam=std::make_shared<TerrainData>(*edited);seam->heights[seam->index(128,128)]=2;const auto seamBefore=stamps();ground->setTerrain(seam,true);after=stamps();changed=0;for(std::size_t i=0;i<after.size();++i)changed+=seamBefore[i]!=after[i];check(changed==4,"A brush on a collision-patch corner updates all four shared boundary samples");verify(*seam);
    auto cropped=std::make_shared<TerrainData>(*seam);for(int z=0;z<257;++z)for(int x=0;x<257;++x)cropped->heights[cropped->index(x,z)]=x*.02f+z*.03f;cropped->visibleBounds={-.4f,-.3f,.45f,.4f};ground->setTerrain(cropped,true);verify(*cropped);
    auto croppedEdit=std::make_shared<TerrainData>(*cropped);for(std::size_t i=0;i<croppedEdit->heights.size();++i)croppedEdit->heights[i]+=.25f;ground->setTerrain(croppedEdit,true);verify(*croppedEdit);scene.physics.Update(1.f/60);
    auto restored=std::make_shared<TerrainData>(257);ground->setTerrain(restored,true);RigidBodyDesc desc;desc.shape=BodyShape::Sphere;desc.position={-96,.5f,-96};RigidBody resting(scene.physics,desc);auto* body=const_cast<PxRigidActor*>(resting.GetActor())->is<PxRigidDynamic>();body->putToSleep();desc.position={-96.4f,.05f,-96};desc.size=glm::vec3(.1f);RigidBody adjacent(scene.physics,desc);auto* adjacentBody=const_cast<PxRigidActor*>(adjacent.GetActor())->is<PxRigidDynamic>();adjacentBody->putToSleep();
    auto lowered=std::make_shared<TerrainData>(*restored);lowered->heights[lowered->index(32,32)]=-2;ground->setTerrain(lowered,true);check(!body->isSleeping()&&!adjacentBody->isSleeping(),"Local terrain collision edits wake resting bodies on all affected triangles");scene.physics.Update(1.f/60);
    auto odd=std::make_shared<TerrainData>(130);ground->setTerrain(odd,true);check(actor->getNbShapes()==4,"Continuous terrain resolutions support narrow collision edge patches");verify(*odd);scene.physics.Update(1.f/60);
    terrainTestsGpu=false;std::cout<<"PASS: native GPU terrain collision patches, sparse updates, seams, cropping, waking and continuous resolution"<<std::endl;
}
static void terrainSupportWakeTests() {
    using namespace physx;
    for(bool terrain:{false,true})for(int operation=0;operation<3;++operation) {
        TerrainTestScene scene;auto* ground=scene.spawnPrefab("Ground",{0,0,0},20);
        if(terrain)ground->setTerrain(std::make_shared<TerrainData>(65),true);
        RigidBodyDesc desc;desc.shape=BodyShape::Sphere;desc.position={8,.5f,0};RigidBody resting(scene.physics,desc);
        desc.position={100,.5f,0};RigidBody distant(scene.physics,desc);
        auto* sleeper=const_cast<PxRigidActor*>(resting.GetActor())->is<PxRigidDynamic>();
        auto* unrelated=const_cast<PxRigidActor*>(distant.GetActor())->is<PxRigidDynamic>();
        sleeper->putToSleep();unrelated->putToSleep();
        ground->body->SetPose({0,0,0},{0,0,0});check(sleeper->isSleeping(),"Unchanged terrain pose preserves sleep");
        if(operation==0)ground->body->SetPose({0,-2,0},{0,0,0});
        else if(operation==1){ground->body->BeginEditorMove();ground->body->SetEditorPosition({40,0,0});ground->body->EndEditorMove();}
        else if(terrain)ground->resizeTerrain({4,4});
        else {auto transform=ground->transform();transform.scale={4,1,4};ground->setTransform(transform);}
        check(!sleeper->isSleeping(),"Moving or shrinking terrain wakes bodies that lose support");
        check(unrelated->isSleeping(),"Terrain changes preserve unrelated sleeping bodies");
        for(int frame=0;frame<30;++frame)scene.physics.Update(1.f/60);
        check(resting.GetPosition().y<0,"Unsupported sleeping body resumes falling");
        check(unrelated->isSleeping(),"Unrelated body remains asleep after terrain movement");
    }
    std::cout<<"PASS terrain movement, editor dragging and resizing wake unsupported bodies\n";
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
    ground->setTerrain(flat,true);ground->body->GetActor()->getShapes(&shape,1);field=static_cast<const PxHeightFieldGeometry&>(shape->getGeometry()).heightField;
    auto clipped=std::make_shared<TerrainData>(*flat);clipped->visibleBounds={-.4f,-.5f,.37f,.5f};ground->setTerrain(clipped,true);
    PxShape* resized=nullptr;ground->body->GetActor()->getShapes(&resized,1);
    check(resized->getGeometry().getType()==PxGeometryType::eTRIANGLEMESH,"Fractional boundaries retain the original render grid using triangle collision");
    auto smaller=std::make_shared<TerrainData>(*clipped);smaller->visibleBounds.z=.31f;ground->setTerrain(smaller,true);ground->body->GetActor()->getShapes(&resized,1);
    check(resized->getGeometry().getType()==PxGeometryType::eTRIANGLEMESH,"Committed boundary edits use the cropped base mesh");
    PxRaycastBuffer edge;check(scene.physics.GetScene().raycast({6.19f,10,0},{0,-1,0},20,edge)&&edge.hasBlock,"Reused heightfield reaches precise boundary");
    edge=PxRaycastBuffer{};check(!scene.physics.GetScene().raycast({6.21f,10,0},{0,-1,0},20,edge),"Reused heightfield removes collision outside boundary");
    auto relief=std::make_shared<TerrainData>(65);
    for(int z=0;z<65;++z)for(int x=0;x<65;++x)relief->heights[relief->index(x,z)]=std::sin(x*.37f)*std::cos(z*.29f)*.4f;
    ground->setTerrain(relief,true);ground->body->GetActor()->getShapes(&shape,1);
    const auto geometry=static_cast<const PxHeightFieldGeometry&>(shape->getGeometry());field=geometry.heightField;
    const float step=geometry.heightScale/ground->body->GetProperties().scale.y;
    const float offset=shape->getLocalPose().p.y/ground->body->GetProperties().scale.y-.5f-ground->body->GetCollisionOffset().y;
    for(int frame=0;frame<12;++frame) {
        auto next=std::make_shared<TerrainData>(*relief);next->visibleBounds={-.49f+frame*.007f,-.43f+frame*.009f,.48f-frame*.011f,.47f-frame*.005f};
        std::vector<PxHeightFieldSample> prepared;check(HeightFieldCollision::resample(*next,step,offset,prepared),"Boundary sampling fits existing native quantization");
        for(int x=0;x<65;++x)for(int z=0;z<65;++z) {
            const auto p=glm::mix(glm::vec2(next->visibleBounds),glm::vec2(next->visibleBounds.z,next->visibleBounds.w),glm::vec2(x,z)/64.f);
            const auto& sample=prepared[std::size_t(x)*65+z];
            check(sample.height==PxI16(std::round((next->sample(p.x,p.y)-offset)/step))&&sample.materialIndex0==0&&sample.materialIndex1==0,"Prepared boundary samples match reference interpolation and signed rounding");
        }
        ground->setTerrain(next,true,prepared);PxShape* current=nullptr;ground->body->GetActor()->getShapes(&current,1);
        check(current->getGeometry().getType()==PxGeometryType::eTRIANGLEMESH,"Clipped terrain ignores obsolete stretched heightfield samples");
        const auto* triangles=static_cast<const PxTriangleMeshGeometry&>(current->getGeometry()).triangleMesh;
        check(triangles->getNbTriangles()==next->baseGrid().indices.size()/3,"Committed boundary collision uses the rendered grid triangle count");
    }
    const auto cropped=ground->meshRenderer->terrain;auto sculpted=std::make_shared<TerrainData>(*cropped);sculpted->heights[sculpted->index(32,32)]+=.02f;
    std::vector<PxHeightFieldSample> reference;check(HeightFieldCollision::resample(*sculpted,step,offset,reference),"Clipped brush reference samples fit native quantization");
    ground->setTerrain(sculpted,true);PxShape* sculptedShape=nullptr;ground->body->GetActor()->getShapes(&sculptedShape,1);
    check(sculptedShape->getGeometry().getType()==PxGeometryType::eTRIANGLEMESH,"Clipped brush updates the base triangle collision immediately");
    const auto point=glm::vec3(ground->terrainMatrix()*glm::vec4(0,.5f+sculpted->sample(0,0),0,1));
    PxRaycastBuffer sculptHit;check(scene.physics.GetScene().raycast({point.x,point.y+10,point.z},{0,-1,0},20,sculptHit)&&approx(sculptHit.block.position.y,point.y,.001f),"Sculpted clipped collision matches the render sample height");
}

static void terrainDemoTests() {
    const auto path=std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"Assets/Scripts/Scene/Test/TerrainDemo/data/scene.json";
    const auto assets=LuaPaths::scripts(path).parent_path();
    MaterialLibrary::replace(MaterialLibrary::read(assets/"Scripts/Config/Materials.lua",assets));
    const auto game=LuaGameConfig::load(assets/"Scripts/Config/Game.lua");
    check(std::any_of(game.scenes.begin(),game.scenes.end(),[&](const auto& entry){return entry.name=="TerrainDemo"&&std::filesystem::equivalent(entry.script,path);}),"Config folder resolves scene paths relative to Scripts");
    check(std::filesystem::is_regular_file(assets/"Scripts/Config/Prefabs.lua"),"Prefab configuration is in Config");
    check(std::count_if(game.scenes.begin(),game.scenes.end(),[](const auto& entry){return entry.name.find("TerrainDemo")!=std::string::npos;})==1,"Only one terrain demo is registered");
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

static void terrainLodTests() {
    TerrainData surface(130);
    for(int z=0;z<130;++z)for(int x=0;x<130;++x)surface.heights[surface.index(x,z)]=std::sin(float(x)*.13f)+std::cos(float(z)*.19f)*2;
    const auto fine=buildTerrainPatch(surface,0,0,64,64,1,{1,8,1,1});
    const auto coarse=buildTerrainPatch(surface,64,0,128,64,8,{8,8,8,8});
    for(int z=0;z<=64;++z) {
        const auto& edge=fine.vertices[std::size_t(z)*65+64];const int row=z/8,upper=std::min(8,row+1);
        const auto expected=glm::mix(coarse.vertices[std::size_t(row)*9].position,coarse.vertices[std::size_t(upper)*9].position,float(z-row*8)/8);
        check(glm::length(edge.position-expected)<.00001f,"Different LOD edges meet without cracks");
    }
    const auto corner=buildTerrainPatch(surface,128,128,129,129,1,{1,1,1,1});
    check(corner.vertices.size()==4&&corner.indices.size()==6,"Irregular resolution retains final terrain cells");
    for(std::size_t i=0;i<fine.indices.size();i+=3){const auto a=fine.vertices[fine.indices[i]].position,b=fine.vertices[fine.indices[i+1]].position,c=fine.vertices[fine.indices[i+2]].position;check(glm::cross(b-a,c-a).y>0,"LOD triangles face upward");}
    auto data=std::make_shared<TerrainData>(257);TerrainLodMesh lod;
    const auto matrix=glm::scale(glm::mat4(1),glm::vec3(8192,1,8192));
    const auto triangles=[&]{std::uint64_t count=0;for(const auto& patch:lod.patches())count+=patch.mesh->indexCount()/3;return count;};
    lod.prepare(data,matrix,{0,10,0},true);const auto nearCount=triangles();
    lod.prepare(data,matrix,{0,20000,50000},true);const auto farCount=triangles();check(farCount<nearCount/16,"Distant terrain significantly reduces triangle count");
    const auto* cached=lod.patches().front().mesh.get();lod.prepare(data,matrix,{0,20000.1f,50000},true);check(lod.patches().front().mesh.get()==cached,"Small camera motion reuses LOD meshes");
    lod.prepare(data,matrix,{0,20000,50000},false);check(triangles()==std::uint64_t(256)*256*2,"Disabling LOD restores every full-resolution triangle");
    const auto* unchanged=lod.patches().back().mesh.get();const auto changed=lod.patches().front().mesh;
    auto edited=std::make_shared<TerrainData>(*data);edited->heights[edited->index(5,5)]=2;lod.prepare(edited,matrix,{0,20000,50000},false);
    check(lod.patches().front().mesh.get()==changed.get()&&lod.patches().back().mesh.get()==unchanged&&approx(changed->vertices()[5*33+5].position.y,2.5f),"Editing refreshes affected vertices while retaining all LOD mesh objects");
    check(data->heights[data->index(5,5)]==0,"LOD preparation preserves immutable source data");
    std::cout<<"LOD triangles nearCount="<<nearCount<<" farCount="<<farCount<<std::endl;
    {
        Shader shader;shader.loadSource("#version 330 core\n#ifdef VERTEX_SHADER\nlayout(location=0) in vec3 p;void main(){gl_Position=vec4(p,1);}\n#else\nout vec4 color;void main(){color=vec4(1);}\n#endif\n");
        GLint active=0,program=0,pack=0;glGetIntegerv(0x84E0,&active);glGetIntegerv(gl::CurrentProgram,&program);glGetIntegerv(0x88ED,&pack);gl::BindBuffer(0x88EB,0);shader.use();
        std::array<GLint,2> previousTextures{};for(int i=0;i<2;++i){gl::ActiveTexture(gl::Texture0+35+i);glGetIntegerv(GL_TEXTURE_BINDING_2D,&previousTextures[i]);}
        TerrainLodMesh dynamic;auto source=std::make_shared<TerrainData>(33);std::set<GLuint> slots;const Mesh* mesh=nullptr;
        for(int frame=0;frame<8;++frame) {
            auto next=std::make_shared<TerrainData>(*source);next->heights[next->index(16,16)]=float(frame);next->colors[next->index(16,16)]={frame*.1f,.2f,.3f};
            dynamic.prepare(next,glm::mat4(1),{0,0,0},false);const auto* current=dynamic.patches().front().mesh.get();if(mesh)check(mesh==current,"Repeated terrain edits reuse the same procedural mesh");mesh=current;current->bindSkin(shader);
            std::vector<float> heights(33*33);std::vector<glm::vec3> colors(33*33);
            gl::ActiveTexture(gl::Texture0+35);GLint texture=0;glGetIntegerv(GL_TEXTURE_BINDING_2D,&texture);slots.insert(GLuint(texture));glGetTexImage(GL_TEXTURE_2D,0,0x1903,GL_FLOAT,heights.data());
            gl::ActiveTexture(gl::Texture0+36);glGetTexImage(GL_TEXTURE_2D,0,GL_RGB,GL_FLOAT,colors.data());
            for(std::size_t i=0;i<heights.size();++i)check(heights[i]==std::as_const(next->heights)[i]&&colors[i]==std::as_const(next->colors)[i],"Rotating GPU textures contain the latest heights, colors and untouched samples");
            source=std::move(next);
        }
        check(slots.size()==3&&glGetError()==GL_NO_ERROR,"Terrain updates rotate three valid GPU texture versions");
        for(int i=0;i<2;++i){gl::ActiveTexture(gl::Texture0+35+i);glBindTexture(GL_TEXTURE_2D,GLuint(previousTextures[i]));}gl::ActiveTexture(active);gl::UseProgram(program);gl::BindBuffer(0x88EB,pack);
    }
}
static void collisionDebugCacheTests() {
    TerrainTestScene scene;auto* ground=scene.spawnPrefab("Ground",{0,0,0},8192);
    auto terrain=std::make_shared<TerrainData>(1025);ground->setTerrain(terrain,true);
    PhysicsDebugRenderer debug;
    const auto projection=glm::perspective(glm::radians(60.f),4.f/3,.5f,20000.f);
    const auto view=glm::lookAt(glm::vec3(900,520,1400),glm::vec3(200,0,100),glm::vec3(0,1,0));
    debug.Draw(scene.physics,projection*view);check(debug.heightfieldUploads()==256,"Collision wireframe builds heightfield chunks once");
    check(debug.heightfieldDrawnIndices()>0&&debug.heightfieldDrawnIndices()<std::size_t(1025)*1025*6,"Collision wireframe culls off-screen chunks");
    const auto start=std::chrono::steady_clock::now();
    for(int frame=0;frame<10;++frame){debug.Draw(scene.physics,projection*view);check(debug.heightfieldUploads()==0,"Unchanged collision wireframe does not rebuild or upload");}
    const auto milliseconds=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()/10;
    auto edited=std::make_shared<TerrainData>(*terrain);edited->heights[edited->index(5,5)]=1;ground->setTerrain(edited,true);
    debug.Draw(scene.physics,projection*view);check(debug.heightfieldUploads()==1,"Brush updates only affected cached collision chunk");
    auto boundary=std::make_shared<TerrainData>(*edited);boundary->heights[boundary->index(64,64)]=2;ground->setTerrain(boundary,true);
    debug.Draw(scene.physics,projection*view);check(debug.heightfieldUploads()==4,"Boundary edit refreshes all adjacent wireframe chunks");
    const auto away=glm::perspective(glm::radians(60.f),4.f/3,.1f,100.f)*glm::lookAt(glm::vec3(20000,1000,20000),glm::vec3(21000,1000,20000),glm::vec3(0,1,0));
    debug.Draw(scene.physics,away);check(debug.heightfieldUploads()==0&&debug.heightfieldDrawnIndices()==0,"Off-screen heightfield submits no collision lines");
    auto resized=std::make_shared<TerrainData>(129);ground->setTerrain(resized,true);debug.Draw(scene.physics,projection*view);
    check(debug.heightfieldUploads()==4,"Replacing heightfield refreshes wireframe cache");
    ground->setTerrain(resized,false);debug.Draw(scene.physics,projection*view);check(glGetError()==GL_NO_ERROR,"Collision cache preserves OpenGL state across terrain disable");
    std::cout<<"Cached collision wireframe CPU milliseconds="<<milliseconds<<std::endl;
}

static void terrainMorphSeamTests() {
    auto data=std::make_shared<TerrainData>(513);
    for(int z=0;z<513;++z)for(int x=0;x<513;++x)data->heights[data->index(x,z)]=180*std::sin(x*.035f)*std::cos(z*.027f)+500*std::exp(-std::pow((x-270)/80.f,2)-std::pow((z-190)/50.f,2));
    TerrainLodMesh lod;const auto model=glm::scale(glm::mat4(1),glm::vec3(8192,1,8192));float worst=0;
    struct Segment {glm::vec3 a,b;std::size_t owner;};
    for(auto camera:{glm::vec3(0,50,0),glm::vec3(900,520,1400),glm::vec3(4000,5,3000),glm::vec3(0,5000,8000)}) {
        lod.prepare(data,model,camera,true);std::map<std::pair<int,int>,std::vector<Segment>> lines;
        for(std::size_t owner=0;owner<lod.patches().size();++owner){const auto& mesh=*lod.patches()[owner].mesh;const auto indices=mesh.indices();const auto vertices=mesh.vertices();std::map<std::pair<std::uint32_t,std::uint32_t>,int> edges;
            for(std::size_t i=0;i<indices.size();i+=3)for(int j=0;j<3;++j){auto a=indices[i+j],b=indices[i+(j+1)%3];if(a>b)std::swap(a,b);++edges[{a,b}];}
            for(const auto& [edge,count]:edges)if(count==1){auto a=vertices[edge.first].position,b=vertices[edge.second].position;const bool vertical=approx(a.x,b.x,.000001f);if(!vertical&&!approx(a.z,b.z,.000001f))continue;const int axis=vertical?2:0;if(std::abs(a[axis]-b[axis])<.000001f)continue;if(a[axis]>b[axis])std::swap(a,b);const int fixed=int(std::round(((vertical?a.x:a.z)+.5f)*512));lines[{axis,fixed}].push_back({a,b,owner});}
        }
        for(const auto& [key,segments]:lines)for(std::size_t i=0;i<segments.size();++i)for(std::size_t j=i+1;j<segments.size();++j){const auto& a=segments[i];const auto& b=segments[j];if(a.owner==b.owner)continue;const int axis=key.first;const float low=std::max(a.a[axis],b.a[axis]),high=std::min(a.b[axis],b.b[axis]);if(high-low<.000001f)continue;for(float t:{low,high}){const float ay=glm::mix(a.a.y,a.b.y,(t-a.a[axis])/(a.b[axis]-a.a[axis])),by=glm::mix(b.a.y,b.b.y,(t-b.a[axis])/(b.b[axis]-b.a[axis]));worst=std::max(worst,std::abs(ay-by));}}
    }
    std::cout<<"Terrain morph seam maximum="<<worst<<std::endl;check(worst<.005f,"Mixed quadtree LOD boundaries remain watertight during morphing");
}


static void terrainQuadtreeTests() {
    auto data=std::make_shared<TerrainData>(257);TerrainLodMesh lod;const auto model=glm::scale(glm::mat4(1),glm::vec3(8192,1,8192));
    lod.prepare(data,model,{1300,50,1700},true);
    std::vector<int> coverage(256*256);
    for(const auto& patch:lod.patches())for(int q=0;q<4;++q)if(patch.mask&(1<<q)) {
        const int half=(patch.x1-patch.x0)/2,x0=patch.x0+(q%2)*half,z0=patch.z0+(q/2)*half;
        for(int z=z0;z<z0+half;++z)for(int x=x0;x<x0+half;++x)++coverage[z*256+x];
    }
    check(std::all_of(coverage.begin(),coverage.end(),[](int count){return count==1;}),"Quadtree covers terrain once without overlapping parent quadrants");
    const auto* first=lod.patches().front().mesh.get();
    lod.prepare(data,model,{1300.1f,50,1700},true);check(lod.patches().front().mesh.get()==first,"Continuous morph reuses GPU grid and mesh allocation");
    check(lod.statistics().created==0&&lod.statistics().textureSamples==0,"Camera motion uploads no terrain vertices or height samples");
    const auto away=glm::perspective(glm::radians(60.f),1.f,.1f,100.f)*glm::lookAt(glm::vec3(20000,1000,20000),glm::vec3(21000,1000,20000),glm::vec3(0,1,0));
    lod.prepare(data,model,{20000,1000,20000},true,std::span(&away,1));check(lod.patches().empty(),"Quadtree culls an entirely invisible terrain at the root");check(lod.statistics().visited==1,"Invisible terrain does not traverse every leaf");
    lod.prepare(data,model,{0,20,0},false);std::set<GLint> buffers;
    for(const auto& patch:lod.patches())buffers.insert(patch.mesh->positionInputState()[1]);
    check(buffers.size()==1,"All full-detail terrain patches share one GPU vertex grid");
    auto edited=std::make_shared<TerrainData>(*data);edited->heights[edited->index(5,5)]=2;lod.prepare(edited,model,{0,20,0},false);
    check(lod.statistics().textureSamples==1,"A one-sample edit uploads one texel instead of the entire height map");
    auto sampleData=std::make_shared<TerrainData>(33);std::fill(sampleData->heights.begin(),sampleData->heights.end(),2);TerrainLodMesh raster;
    const auto world=glm::translate(glm::mat4(1),glm::vec3(0,-.5f,0))*glm::scale(glm::mat4(1),glm::vec3(20,1,20));
    const auto assets=std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"Assets";Shader shader(ShaderAssets::lighting(assets/"Shaders"),{"selection"});
    const auto vp=glm::ortho(-10.f,10.f,-10.f,10.f,1.f,50.f)*glm::lookAt(glm::vec3(0,20,0),glm::vec3(0),glm::vec3(0,0,-1));
    const auto depth=[&](std::shared_ptr<const TerrainData> source){raster.prepare(source,world,{0,20,0},false);glViewport(0,0,320,240);glEnable(GL_DEPTH_TEST);glDepthMask(GL_TRUE);glDisable(GL_CULL_FACE);glClearDepth(1);glClear(GL_DEPTH_BUFFER_BIT|GL_COLOR_BUFFER_BIT);shader.usePass("selection");shader.setBool("indexedTransforms",false);shader.setMatrix4("mvp",vp*world);for(const auto& patch:raster.patches()){patch.mesh->bindSkin(shader);patch.mesh->draw();}float value=0;glReadPixels(160,120,1,1,GL_DEPTH_COMPONENT,GL_FLOAT,&value);return value;};
    const auto expected=[&](float height){auto p=vp*glm::vec4(0,height,0,1);return p.z/p.w*.5f+.5f;};
    check(approx(depth(sampleData),expected(2),.0001f),"Selection shader displaces shared grid from GPU height texture");
    auto raised=std::make_shared<TerrainData>(*sampleData);std::fill(raised->heights.begin(),raised->heights.end(),5);
    check(approx(depth(raised),expected(5),.0001f),"GPU terrain follows height texture edits");
    auto clipped=std::make_shared<TerrainData>(*raised);clipped->visibleBounds={-.5f,-.5f,.12345f,.5f};
    check(approx(depth(clipped),expected(5),.0001f),"Clipped GPU terrain retains interior height");
    float inside=0,outside=0;glReadPixels(196,120,1,1,GL_DEPTH_COMPONENT,GL_FLOAT,&inside);glReadPixels(201,120,1,1,GL_DEPTH_COMPONENT,GL_FLOAT,&outside);
    check(approx(inside,expected(5),.0001f)&&approx(outside,1),"GPU raster edge follows fractional dimensions");
    check(glGetError()==GL_NO_ERROR,"GPU terrain shader and shared geometry preserve valid OpenGL state");
    std::cout<<"PASS: quadtree coverage, GPU grid sharing, partial uploads and shader depth"<<std::endl;
}

static void terrainRaycastTests() {
    TerrainData data(33);for(int z=0;z<33;++z)for(int x=0;x<33;++x)data.heights[data.index(x,z)]=std::sin(x*.2f)*std::cos(z*.3f);
    const auto model=glm::translate(glm::mat4(1),glm::vec3(5,2,-4))*glm::rotate(glm::mat4(1),.2f,glm::vec3(1,0,0))*glm::scale(glm::mat4(1),glm::vec3(80,2,100));
    const auto mesh=buildTerrainMesh(data);
    for(int i=0;i<60;++i){const glm::vec3 origin{float((i*17)%120)-55,12,float((i*29)%140)-65};const auto direction=glm::normalize(glm::vec3(.13f,-1,.17f));float a=1000,b=1000;glm::vec3 na,nb;const bool hit=mesh->raycast(model,origin,direction,a,na),fast=raycastTerrain(data,model,origin,direction,b,nb);check(hit==fast&&(!hit||approx(a,b,.002f)),"Terrain grid traversal matches full precision triangle picking");}
    float distance=1000;glm::vec3 normal;check(raycastTerrain(data,glm::mat4(1),{0,100,0},{0,-1,0},distance,normal),"Vertical brush ray traverses a single grid cell");
    std::cout<<"PASS: fast terrain picking"<<std::endl;
}

static float worldSeamError(Scene& scene) {
    struct Segment {glm::vec3 a,b;Object::Id owner;};std::map<std::pair<int,int>,std::vector<Segment>> lines;
    for(const auto& object:scene.objects())if(object->meshRenderer&&object->meshRenderer->terrainEnabled&&object->meshRenderer->terrainOwner!=object->id()) {
        const auto& data=object->meshRenderer->terrain;TerrainLodMesh lod;const auto model=object->terrainMatrix();lod.prepare(data,model,scene.camera()->position,true);
        for(const auto& patch:lod.patches()){const auto vertices=patch.mesh->vertices();const auto indices=patch.mesh->indices();
            for(std::size_t i=0;i<indices.size();i+=3)for(int j=0;j<3;++j){const auto ia=indices[i+j],ib=indices[i+(j+1)%3];if(ia>=1089||ib>=1089)continue;
                int axis=-1;if((patch.x0==0&&ia%33==0&&ib%33==0)||(patch.x1==data->resolution-1&&ia%33==32&&ib%33==32))axis=2;
                else if((patch.z0==0&&ia/33==0&&ib/33==0)||(patch.z1==data->resolution-1&&ia/33==32&&ib/33==32))axis=0;
                if(axis<0)continue;auto a=glm::vec3(model*glm::vec4(vertices[ia].position,1)),b=glm::vec3(model*glm::vec4(vertices[ib].position,1));if(std::abs(a[axis]-b[axis])<.001f)continue;if(a[axis]>b[axis])std::swap(a,b);
                lines[{axis,int(std::round(a[axis==2?0:2]))}].push_back({a,b,object->id()});
            }
        }
    }
    float error=0;
    for(const auto& [key,segments]:lines)for(std::size_t i=0;i<segments.size();++i)for(std::size_t j=i+1;j<segments.size();++j){const auto& a=segments[i];const auto& b=segments[j];if(a.owner==b.owner)continue;const int axis=key.first;const float low=std::max(a.a[axis],b.a[axis]),high=std::min(a.b[axis],b.b[axis]);if(high-low<.001f)continue;for(float t:{low,high}){const float ay=glm::mix(a.a.y,a.b.y,(t-a.a[axis])/(a.b[axis]-a.a[axis])),by=glm::mix(b.a.y,b.b.y,(t-b.a[axis])/(b.b[axis]-b.a[axis]));error=std::max(error,std::abs(ay-by));}}
    return error;
}


static float globalSeamError(const TerrainWorldLod& world) {
    struct Segment{glm::vec3 a,b;std::size_t owner;};
    std::map<std::pair<int,int>,std::vector<Segment>> lines;
    std::size_t owner=0;
    for(const auto& patch:world.patches()){
        const auto vertices=patch.mesh->vertices();
        for(int edge=0;edge<4;++edge)for(int i=0;i<32;++i){
            const int a=edge<2?i*33+(edge==1?32:0):(edge==3?32*33:0)+i,b=a+(edge<2?33:1),axis=edge<2?2:0;
            auto pa=glm::vec3(patch.matrix*glm::vec4(vertices[a].position,1)),pb=glm::vec3(patch.matrix*glm::vec4(vertices[b].position,1));
            if(std::abs(pa[axis]-pb[axis])<.0001f)continue;if(pa[axis]>pb[axis])std::swap(pa,pb);
            lines[{axis,int(std::round(pa[axis==2?0:2]))}].push_back({pa,pb,owner});
        }
        ++owner;
    }
    float error=0;std::size_t shared=0;
    for(const auto& [key,segments]:lines)for(std::size_t i=0;i<segments.size();++i)for(std::size_t j=i+1;j<segments.size();++j){
        const auto& a=segments[i];const auto& b=segments[j];if(a.owner==b.owner)continue;const int axis=key.first;
        const float low=std::max(a.a[axis],b.a[axis]),high=std::min(a.b[axis],b.b[axis]);if(high-low<.0001f)continue;++shared;
        for(float t:{low,high}){const float ay=glm::mix(a.a.y,a.b.y,(t-a.a[axis])/(a.b[axis]-a.a[axis])),by=glm::mix(b.a.y,b.b.y,(t-b.a[axis])/(b.b[axis]-b.a[axis]));error=std::max(error,std::abs(ay-by));}
    }
    check(shared>0,"Global seam test covers neighboring rendered patches");return error;
}
static void localWorldLodTests() {
    {
        const nlohmann::json config={{"type","rolling_hills"},{"seed",37},{"sample_spacing",1.25},{"layers",nlohmann::json::array({{{"wavelength",200},{"amplitude",5}}})}};
        auto generator=std::make_shared<TerrainGenerator>(config);std::vector<TerrainWorldLod::Source> sources;
        for(int z=0;z<2;++z)for(int x=0;x<2;++x){auto data=generator->generate(x,z,1280,65);sources.push_back({x,z,std::uint64_t(z*2+x+1),true,data,data,0});}
        TerrainWorldLod cached(1280,4,generator);cached.sources(sources);const glm::vec3 eye{1280,30,1280};
        for(float inset:{0.f,.25f,.5f,39.9f,40.f,40.1f,639.9f,640.f,640.1f,2.f,.1f}){
            const glm::vec4 bounds{inset,inset,2560-inset,2560-inset};cached.setBounds(bounds);cached.prepare(eye);
            TerrainWorldLod reference(1280,4,generator);reference.sources(sources);reference.setBounds(bounds);reference.prepare(eye);
            std::map<std::tuple<int,int,int>,std::pair<glm::vec4,glm::vec4>> expected,actual;
            for(const auto& patch:reference.patches()){const auto* draw=patch.mesh->terrainDraw();expected[{patch.x,patch.z,patch.span}]={draw->bounds,draw->edges};}
            for(const auto& patch:cached.patches()){const auto* draw=patch.mesh->terrainDraw();actual[{patch.x,patch.z,patch.span}]={draw->bounds,draw->edges};}
            check(actual==expected,"Continuous terrain bounds match a fresh LOD selection across cell boundaries");
            if(inset==.25f||inset==.5f)check(cached.statistics().neighborQueries==0,"Sub-cell resizing updates clipping without repeating LOD neighbor selection");
        }
        const auto region=[&](int low,int high){std::vector<TerrainWorldLod::Source> result;for(int z=low;z<=high;++z)for(int x=low;x<=high;++x){auto data=generator->generate(x,z,1280,65);result.push_back({x,z,std::uint64_t((z+32)*128+x+32),true,data,data,0});}return result;};
        TerrainWorldLod expanding(1280,4,generator);expanding.sources(region(-1,2));expanding.setBounds({-1280,-1280,3840,3840});expanding.prepare(eye);
        std::map<std::tuple<int,int,int>,const Mesh*> previous;for(const auto& patch:expanding.patches())previous[{patch.x,patch.z,patch.span}]=patch.mesh;
        expanding.sources(region(-2,3));expanding.setBounds({-2560,-2560,5120,5120});expanding.prepare(eye);std::size_t retained=0;
        for(const auto& patch:expanding.patches())if(auto found=previous.find({patch.x,patch.z,patch.span});found!=previous.end()&&found->second==patch.mesh)++retained;
        check(retained>0,"Terrain expansion retains interior LOD meshes with a stable quadtree origin");
    }
    {
        auto data=std::make_shared<TerrainData>(129);
        for(int z=0;z<129;++z)for(int x=0;x<129;++x)data->heights[data->index(x,z)]=std::sin(x*.1f)*std::cos(z*.1f)*4;
        TerrainWorldLod cached(160,4,nullptr,{},128);cached.sources({{0,0,1,true,data,data,0}});
        const glm::vec3 start{80,31,80};cached.prepare(start);const auto builds=cached.selectionBuilds();
        const std::array<glm::mat4,1> views{glm::mat4(1)};cached.prepare(start,views);
        check(cached.selectionBuilds()==builds,"Camera rotation retains the distance-selected terrain tree");
        cached.prepare(start+glm::vec3(.0001f,0,0));
        check(cached.selectionBuilds()==builds,"Small camera translations retain selection within exact threshold margins");
        const auto patchRevision=cached.patchRevision();const auto* patchStorage=cached.patches().data();
        std::map<const Mesh*,std::uint64_t> geometry;
        for(const auto& patch:cached.patches()){geometry[patch.mesh]=patch.mesh->geometryRevision();patch.mesh->vertices();}
        for(float offset:{.001f,.2f,1.f,12.f,60.f,180.f,-20.f}) {
            const auto camera=start+glm::vec3(offset,offset*.13f,offset*.2f);cached.prepare(camera);
            if(offset==.001f)check(cached.patchRevision()==patchRevision&&cached.patches().data()==patchStorage,"Small camera motion reuses unchanged terrain patch membership and storage");
            TerrainWorldLod reference(160,4,nullptr,{},128);reference.sources({{0,0,1,true,data,data,0}});reference.prepare(camera);
            check(cached.patches().size()==reference.patches().size(),"Incremental terrain selection matches a fresh quadtree");
            for(std::size_t i=0;i<cached.patches().size();++i){const auto& a=cached.patches()[i];const auto& b=reference.patches()[i];
                check(a.x==b.x&&a.z==b.z&&a.span==b.span,"Cached terrain patch coordinates preserve original LOD decisions");
                const auto& actual=a.mesh->vertices();const auto& expected=b.mesh->vertices();check(actual.size()==expected.size(),"Camera pose preserves terrain vertex counts");
                for(std::size_t v=0;v<actual.size();++v)check(glm::length(actual[v].position-expected[v].position)<.0001f,"Camera pose refresh matches fresh terrain morph geometry");
                if(offset==.001f&&geometry.contains(a.mesh))check(a.mesh->geometryRevision()==geometry.at(a.mesh),"Camera motion preserves terrain topology revisions");
            }
        }
        const auto transform=glm::rotate(glm::translate(glm::mat4(1),glm::vec3(-60,4,-70)),.3f,glm::vec3(0,1,0));cached.setTransform(transform);
        for(float angle:{0.f,.4f,1.f,2.f}){
            const auto eye=glm::vec3(80+std::sin(angle)*120,50,80+std::cos(angle)*120);
            const auto view=glm::perspectiveRH_NO(glm::radians(50.f),1.5f,.1f,1000.f)*glm::lookAtRH(eye,glm::vec3(-20,0,0),glm::vec3(0,1,0));
            cached.prepare(eye);std::set<std::tuple<int,int,int>> expected;
            for(const auto& patch:cached.patches())if(patch.mesh->visible(view,patch.matrix))expected.emplace(patch.x,patch.z,patch.span);
            cached.prepare(eye,std::span(&view,1));std::set<std::tuple<int,int,int>> actual;for(const auto& patch:cached.patches())actual.emplace(patch.x,patch.z,patch.span);
            check(actual==expected,"Early terrain visibility filtering matches individual transformed mesh bounds");
        }
        const glm::vec3 awayEye{500,50,500};const auto away=glm::perspectiveRH_NO(glm::radians(50.f),1.5f,.1f,1000.f)*glm::lookAtRH(awayEye,glm::vec3(1000,50,1000),glm::vec3(0,1,0));cached.prepare(awayEye,std::span(&away,1));
        check(cached.patches().empty()&&cached.statistics().culledNodes>0&&cached.statistics().preparedNodes==0,"World frustum filtering skips all terrain preparation when the camera faces away");
    }
    auto original=std::make_shared<TerrainData>(1025);TerrainWorldLod world(1280,4,nullptr);
    world.sources({{0,0,1,true,original,original,0}});const glm::vec3 camera{640,20,640};world.prepare(camera);
    std::map<std::tuple<int,int,int>,const Mesh*> previous;for(const auto& patch:world.patches())previous[{patch.x,patch.z,patch.span}]=patch.mesh;
    auto edited=std::make_shared<TerrainData>(*original);edited->heights[edited->index(512,512)]=1;
    const std::array<TerrainWorldLod::Update,2> stale{{{0,0,1,edited,original},{1,0,2,edited,original}}};
    check(!world.updateSources(stale),"Stale local update batches reject missing regions before publishing changes");
    const std::array<TerrainWorldLod::Update,1> updates{{{0,0,1,edited,original}}};
    check(world.updateSources(updates),"Brush data publishes only changed terrain regions");world.prepare(camera);
    std::size_t retained=0;bool raised=false;
    for(const auto& patch:world.patches()) {
        if(patch.x+patch.span<500||patch.x>524||patch.z+patch.span<500||patch.z>524) {
            const auto found=previous.find({patch.x,patch.z,patch.span});if(found!=previous.end()){check(found->second==patch.mesh,"Local terrain changes retain unaffected world LOD meshes");++retained;}
        }
        for(const auto& vertex:patch.mesh->vertices()){const auto p=glm::vec3(patch.matrix*glm::vec4(vertex.position,1));if(approx(p.x,640)&&approx(p.z,640)&&approx(p.y,1))raised=true;}
    }
    check(retained>0&&raised,"Local world LOD updates display changed heights while retaining distant patches");
    check(globalSeamError(world)<.001f,"Local world LOD updates preserve watertight patch transitions");
    const auto detailedCount=world.patches().size();world.setStrength(4);world.prepare(camera);
    check(world.patches().size()<detailedCount&&globalSeamError(world)<.001f,"Increasing LOD strength simplifies terrain at a fixed camera while preserving seams");
    world.setStrength(1);world.prepare(camera);check(world.patches().size()==detailedCount,"Restoring LOD strength restores detail without moving the camera");
    world.sources({{0,0,1,true,original,original,0}});world.prepare(camera);
    for(const auto& patch:world.patches())for(const auto& vertex:patch.mesh->vertices())check(approx(vertex.position.y,.5f),"Undo restores cached LOD heights through sparse page differences");
    for(int frame=0;frame<260;++frame){const float padding=frame%2?.01f:.02f;world.setBounds({-padding,-padding,1280+padding,1280+padding});world.prepare(camera);}
    auto lowered=std::make_shared<TerrainData>(*original);std::fill(lowered->heights.begin(),lowered->heights.end(),-4000.f);world.sources({{0,0,1,true,lowered,original,0}});world.prepare(camera);
    TerrainWorldLod reference(1280,4,nullptr);reference.sources({{0,0,1,true,lowered,original,0}});reference.prepare(camera);
    check(world.patches().size()==reference.patches().size()&&world.patches().front().span==reference.patches().front().span,"Large height changes still cross LOD thresholds after cached-tree aging");
    world.sources({{0,0,1,true,original,original,0}});world.prepare(camera);reference.sources({{0,0,1,true,original,original,0}});reference.prepare(camera);
    std::set<std::tuple<int,int,int>> actual,expected;for(const auto& patch:world.patches())actual.emplace(patch.x,patch.z,patch.span);for(const auto& patch:reference.patches())expected.emplace(patch.x,patch.z,patch.span);
    check(actual==expected,"Undo reselects the same LOD tree as a fresh source rebuild");
}
static void globalTerrainLodTests(Scene& scene) {
    auto* world=scene.terrainWorldLod();check(world,"Streamed terrain exposes one world quadtree");
    std::uint64_t nearCount=0,farCount=0;
    for(float altitude:{2.f,500.f,4000.f,20000.f,100000.f}){
        world->prepare({0,altitude,0});
        if(altitude==2){std::cout<<"NEIGHBOR patches="<<world->patches().size()<<" queries="<<world->statistics().neighborQueries<<std::endl;check(world->statistics().neighborQueries<world->patches().size()*world->patches().size()/2,"Terrain neighbor indexing avoids pairwise scans on a large quadtree");}
        std::uint64_t count=0;double area=0;int largest=0;
        for(const auto& patch:world->patches()){count+=patch.mesh->indexCount()/3;const auto clip=patch.mesh->terrainDraw()->bounds;area+=double(patch.span)*patch.span*(clip.z-clip.x)*(clip.w-clip.y);largest=std::max(largest,patch.span);}
        check(std::abs(area-double(676)*1024*1024)<1,"Clipped global quadtree covers the exact world extent");
        const auto& patches=world->patches();
        for(const auto& a:patches){glm::vec4 edges(1);for(const auto& b:patches)if(b.span==a.span*2){const bool overlapZ=std::max(a.z,b.z)<std::min(a.z+a.span,b.z+b.span),overlapX=std::max(a.x,b.x)<std::min(a.x+a.span,b.x+b.span);if(overlapZ&&b.x+b.span==a.x)edges.x=2;if(overlapZ&&a.x+a.span==b.x)edges.y=2;if(overlapX&&b.z+b.span==a.z)edges.z=2;if(overlapX&&a.z+a.span==b.z)edges.w=2;}check(a.mesh->terrainDraw()->edges==edges,"Indexed terrain neighbors preserve the reference LOD edge transitions");}
        for(std::size_t i=0;i<patches.size();++i)for(std::size_t j=i+1;j<patches.size();++j){
            const auto& a=patches[i];const auto& b=patches[j];check(!(std::max(a.x,b.x)<std::min(a.x+a.span,b.x+b.span)&&std::max(a.z,b.z)<std::min(a.z+a.span,b.z+b.span)),"Global patches do not overlap");
        }
        const float seam=globalSeamError(*world);
        std::cout<<"GLOBAL altitude="<<altitude<<" patches="<<patches.size()<<" triangles="<<count<<" largest="<<largest*world->spacing()<<" seam="<<seam<<std::endl;
        check(seam<.02f,"Balanced world quadtree stitches all LOD boundaries");
        if(altitude==2)nearCount=count;if(altitude==100000)farCount=count;
    }
    check(farCount<nearCount/8,"Pulling the camera away removes more than seven eighths of global terrain triangles");
    world->prepare({3600,700,-2200});check(globalSeamError(*world)<.02f,"Moving the camera retains watertight global LOD");
}
static void globalTerrainEditTests(const nlohmann::json& settings) {
    auto generator=std::make_shared<TerrainGenerator>(settings);TerrainWorldLod world(1280,6,generator);
    std::vector<TerrainWorldLod::Source> sources;
    for(int z=0;z<2;++z)for(int x=0;x<2;++x){auto data=generator->generate(x,z,1280,65);sources.push_back({x,z,std::uint64_t(z*2+x+1),true,data,data});}
    world.sources(sources);world.prepare({1280,20000,1280});check(world.patches().size()==1&&world.patches()[0].span==2048,"Distant data regions merge into a single render patch");
    const auto before=world.patches()[0].mesh->vertices()[8*33+8].position.y;
    auto changed=std::make_shared<TerrainData>(*sources[0].data);changed->heights[changed->index(32,32)]+=10;changed->colors[changed->index(32,32)]={1,0,0};sources[0].data=changed;
    world.sources(sources);world.prepare({1280,20000,1280});
    const auto after=world.patches()[0].mesh->vertices()[8*33+8];
    check(approx(after.position.y-before,10)&&after.color.g<.001f,"Edits and painted colors invalidate merged parent data at a stationary camera");
    sources[3].group=4;world.sources(sources);world.prepare({1280,20000,1280});check(world.drawOwner(4)&&std::any_of(world.patches().begin(),world.patches().end(),[](const auto& patch){return patch.owner==4;}),"Distinct terrain materials retain their draw owner");
    sources[3].active=false;world.sources(sources);world.prepare({1280,20000,1280});
    std::uint64_t area=0;for(const auto& patch:world.patches())area+=std::uint64_t(patch.span)*patch.span;
    check(area==std::uint64_t(3)*1024*1024&&globalSeamError(world)<.02f,"Removed regions remain holes in the global quadtree");
}
static nlohmann::json terrainRegressionManifest(const std::filesystem::path& assets) {
    auto manifest=nlohmann::json::parse(std::ifstream(assets/"Scripts/Scene/Test/TerrainDemo/data/terrain-world-main.json"));
    manifest["generator"]=nlohmann::json::parse(R"({"type":"rolling_hills","seed":29417,"sample_spacing":1.25,"layers":[{"wavelength":800,"amplitude":24},{"wavelength":160,"amplitude":10},{"wavelength":40,"amplitude":4},{"wavelength":12,"amplitude":1},{"wavelength":4,"amplitude":0.2}]})");return manifest;
}
static void hugeTerrainTests(const std::filesystem::path& directory) {
    const auto assets=std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"Assets";const auto shader=ShaderAssets::lighting(assets/"Shaders");
    const auto manifest=terrainRegressionManifest(assets);
    globalTerrainEditTests(manifest.at("generator"));
    const TerrainGenerator generator(manifest.at("generator"));const float tileSize=manifest.at("tile_size").get<float>();
    const int resolution=generator.resolution(tileSize);const std::size_t tileCount=manifest.at("tiles").size();
    check(approx(float(generator.spacing()),1.25f)&&resolution==1025&&tileCount==676&&approx(tileSize*26,33280),"World grows by adding regions while retaining the original 1.25 meter sampling");
    auto left=generator.generate(-1,0,tileSize,resolution),right=generator.generate(0,0,tileSize,resolution);
    auto upper=generator.generate(0,-1,tileSize,resolution),preview=generator.generate(0,0,tileSize,65);
    for(int i=0;i<resolution;++i){check(left->heights[left->index(resolution-1,i)]==right->heights[right->index(0,i)],"Generated X boundaries match exactly");check(upper->heights[upper->index(i,resolution-1)]==right->heights[right->index(i,0)],"Generated Z boundaries match exactly");}
    for(int z=0;z<65;++z)for(int x=0;x<65;++x)check(preview->heights[preview->index(x,z)]==right->heights[right->index(x*16,z*16)],"Preview and detailed data use the same world-space samples");
    auto repeated=generator.generate(0,0,tileSize,resolution);check(repeated->heights==right->heights,"Regeneration restores exactly the same heights");
    auto enlarged=generator.generate(0,0,tileSize/2,513);
    for(int z=0;z<=512;++z)for(int x=0;x<=512;++x)check(enlarged->heights[enlarged->index(x,z)]==right->heights[right->index(x,z)],"Expanding terrain extent does not stretch existing hills");
    float localLow=1000,localHigh=-1000;
    for(int z=-16;z<=16;++z)for(int x=-16;x<=16;++x){const float h=generator.height(x*1.25,z*1.25);localLow=std::min(localLow,h);localHigh=std::max(localHigh,h);}
    check(localHigh-localLow>1&&localHigh-localLow<20,"Forty meter local terrain retains human-scale hills and valleys");
    for(int span=32;span<=1024;span*=2)for(int z=0;z<1024;z+=span)for(int x=0;x<1024;x+=span){float low=1e9f,high=-1e9f;for(int j=z;j<=z+span;++j)for(int i=x;i<=x+span;++i){const float h=right->heights[right->index(i,j)];low=std::min(low,h);high=std::max(high,h);}const float width=span*1.25f;check(glm::length(glm::vec3(width,high-low+8,width))<=width*2.4f,"Local terrain fits conservative shared LOD morph distances");}
    bool invalidSpacing=false;try{auto bad=manifest.at("generator");bad["sample_spacing"]=0;TerrainGenerator invalid(bad);}catch(const std::exception&){invalidSpacing=true;}check(invalidSpacing,"Invalid sampling intervals are rejected");
    left.reset();right.reset();upper.reset();preview.reset();repeated.reset();enlarged.reset();
    const auto fixture=directory/"procedural-world.json";{std::ofstream out(fixture);out<<manifest;}
    StandardScene scene(shader,{},terrainTestsGpu);scene.onEnter();scene.loadTerrainWorld(fixture);scene.camera()->position={0,2,0};scene.camera()->lookAt({0,2,-40});
    for(const auto& object:scene.objects())check(!object->meshRenderer||object->meshRenderer->terrainEnabled,"Terrain demo contains no non-terrain meshes");
    check(scene.terrainStreamingStatistics().tiles==tileCount&&scene.terrainStreamingStatistics().detailed==0,"Large world starts with bounded preview data");
    const auto settle=[&]{const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(60);for(;;){scene.update(0);auto stats=scene.terrainStreamingStatistics();check(stats.error.empty(),"Terrain generation and streaming succeed");if(!stats.pending)break;if(std::chrono::steady_clock::now()>deadline)throw std::runtime_error("Terrain streaming timed out");std::this_thread::sleep_for(std::chrono::milliseconds(1));}};
    settle();auto stats=scene.terrainStreamingStatistics();check(stats.detailed>0&&stats.detailed<=24,"Only nearby high resolution regions are resident");
    const auto findTile=[&](const char* name)->Object*{for(const auto& object:scene.objects())if(object->name==name)return object.get();return nullptr;};
    Object* edited=findTile("Terrain 0, 0");check(edited&&edited->meshRenderer->terrain->resolution==resolution,"Camera region streams the original sampling density");
    check(approx(edited->transform().scale.x/(resolution-1),1.25f)&&approx(edited->transform().scale.y,1),"Horizontal sample spacing and vertical world units are preserved");
    physx::PxRaycastBuffer origin;const auto query=physx::PxQueryFilterData(physx::PxQueryFlag::eSTATIC);
    check(scene.editorPhysicsWorld()->GetScene().raycast({0,100,0},{0,-1,0},200,origin,physx::PxHitFlag::eDEFAULT,query),"Camera starts above terrain");
    check(approx(scene.camera()->position.y-origin.block.position.y,2,.02f),"Initial camera uses a two meter eye height");
    auto* cube=scene.spawnPrefab("Cube",{0,origin.block.position.y+3,0},1);check(cube,"Unit cube spawns");const auto cubeId=cube->id();
    check(approx(cube->transform().scale.x,1)&&approx(cube->transform().scale.y,1)&&approx(cube->transform().scale.z,1),"Adding a cube preserves its normal dimensions on the large terrain");
    for(int i=0;i<240;++i)scene.editorPhysicsWorld()->Update(1.f/60);
    check(cube->transform().position.y>origin.block.position.y-.1f&&cube->transform().position.y<origin.block.position.y+1.5f,"Normal-size cube rests on native terrain collision");
    scene.destroyObject(cubeId);
    const auto count=scene.objectCount();auto invalid=manifest;
    invalid["tiles"][1]["x"]=invalid["tiles"][0]["x"];invalid["tiles"][1]["z"]=invalid["tiles"][0]["z"];
    const auto invalidPath=directory/"invalid-world.json";{std::ofstream out(invalidPath);out<<invalid;}
    bool rejected=false;try{scene.loadTerrainWorld(invalidPath);}catch(const std::exception&){rejected=true;}check(rejected&&scene.objectCount()==count,"Invalid world manifest preserves the active scene");
    globalTerrainLodTests(scene);
    const float worldSeam=worldSeamError(scene);std::cout<<"WORLD seam_error="<<worldSeam<<std::endl;check(worldSeam<.02f,"Generated regions share watertight world LOD transitions");
    const auto id=edited->id();auto changed=std::make_shared<TerrainData>(*edited->meshRenderer->terrain);changed->heights[changed->index(15,15)]+=1;edited->setTerrain(changed,true);
    physx::PxRaycastBuffer hit;const float x=15*1.25f,z=15*1.25f;
    check(scene.editorPhysicsWorld()->GetScene().raycast({x,100,z},{0,-1,0},200,hit,physx::PxHitFlag::eDEFAULT,query)&&approx(hit.block.position.y,changed->heights[changed->index(15,15)],.05f),"Detailed collision preserves meter-scale terrain edits");
    std::size_t samples=0;for(const auto& object:scene.objects())if(object->meshRenderer&&object->meshRenderer->terrain)samples+=object->meshRenderer->terrain->heights.size();
    const std::size_t full=tileCount*resolution*resolution;check(samples<full/20,"Streaming keeps resident samples below five percent of the full world");
    scene.camera()->position={14000,10,14000};settle();check(scene.findObject(id)->meshRenderer->terrain==changed,"Moving away retains edited region data");
    Object* farTile=findTile("Terrain 10, 10");check(farTile&&farTile->meshRenderer->terrain->resolution==resolution,"Teleporting camera streams new nearby terrain");
    const auto detailed=farTile->meshRenderer->terrain;auto* ball=scene.spawnPrefab("Sphere",{14000,100,14000},1);check(ball,"Physics test ball spawns");
    scene.camera()->position={-14000,10,-14000};settle();check(farTile->meshRenderer->terrain==detailed,"Active physics objects keep detailed terrain collision resident");
    check(scene.scriptError().empty(),"Terrain Lua scene remains running");
    for(int frame=0;frame<120;++frame)scene.update(1.f/60);
    auto settings=scene.renderSettings();settings.rayTracing=false;scene.setRenderSettings(settings);scene.camera()->lookAt({-13000,0,-13000});
    ImGui::NewFrame();scene.render(0,320,240);ImGui::Render();check(scene.triangleCount()>0&&glGetError()==GL_NO_ERROR,"Expanded terrain renders streamed quadtree patches");
    std::cout<<"WORLD resident_samples="<<samples<<" full_samples="<<full<<" local_relief="<<localHigh-localLow<<" triangles="<<scene.triangleCount()<<std::endl;
    scene.releaseRenderSceneResources();scene.onExit();
}
static void terrainDimensionsTests(const std::filesystem::path& directory) {
    {
        TerrainTestScene scene;auto* ground=scene.spawnPrefab("Ground",{0,0,0},40);auto data=std::make_shared<TerrainData>(33);
        for(int z=0;z<33;++z)for(int x=0;x<33;++x)data->heights[data->index(x,z)]=std::sin(float(x)*.2f)+z*.03f;
        ground->setTerrain(data,true);EditorHistory history;history.beginFrame(&scene);EditorHistory::touch(ground);ground->resizeTerrain({80,80});history.endFrame();
        check(ground->meshRenderer->terrain->resolution==65&&ground->terrainSize()==glm::vec2(80),"Dimensions grow sampling coverage without stretching cell spacing");
        for(int z=0;z<33;++z)for(int x=0;x<33;++x)check(approx(data->heights[data->index(x,z)],ground->meshRenderer->terrain->heights[ground->meshRenderer->terrain->index(x+16,z+16)]),"Existing terrain vertices retain heights and world coordinates");
        physx::PxRaycastBuffer hit;check(scene.physics.GetScene().raycast({30,100,0},{0,-1,0},200,hit)&&hit.hasBlock,"Resized native heightfield covers expanded ground");
        check(history.undo()&&ground->terrainSize()==glm::vec2(40),"Undo restores terrain dimensions and geometry");check(history.redo()&&ground->terrainSize()==glm::vec2(80),"Redo restores terrain dimensions");
        ground->resizeTerrain({40,40});check(ground->meshRenderer->terrain->heights==data->heights,"Cropping back preserves original terrain samples");
        for(int step=1;step<=100;++step)ground->resizeTerrain(glm::vec2(40+step*.01f),data.get(),{40,40});
        check(ground->meshRenderer->terrain->resolution==35,"Continuous dragging resamples from its starting snapshot without accumulating resolution");
    }
    const auto assets=std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"Assets";
    auto manifest=terrainRegressionManifest(assets);manifest["tiles"]=nlohmann::json::array();
    for(int z=0;z<2;++z)for(int x=0;x<2;++x)manifest["tiles"].push_back({{"x",x},{"z",z}});
    const auto path=directory/"dimensions-world.json";{std::ofstream out(path);out<<manifest;}
    StandardScene scene(ShaderAssets::lighting(assets/"Shaders"),{},terrainTestsGpu);scene.loadTerrainWorld(path);
    Object* root=nullptr;int visible=0;for(const auto& object:scene.objects())if(object->meshRenderer&&object->meshRenderer->terrainOwner==object->id()){root=object.get();++visible;}
    check(visible==1&&root&&scene.terrainWorldSize(root->id())==glm::vec2(2560),"One logical terrain object owns all internal regions");const auto rootId=root->id();
    {
        const glm::vec3 origin{1280,100,1280},direction{0,-1,0};float baseline=200;
        check(scene.raycastTerrainTarget(rootId,origin,direction,baseline),"Terrain-only picking hits the selected terrain");
        auto* blocker=scene.spawnPrefab("Cube",{1280,50,1280},10);check(blocker,"Create brush occluder");const auto blockerId=blocker->id();
        float ordinary=200;check(scene.raycastModel(origin,direction,ordinary)==blocker,"Ordinary selection still hits foreground objects");
        float through=200;check(scene.raycastTerrainTarget(rootId,origin,direction,through)&&approx(through,baseline),"Brush picking passes through foreground objects to the terrain surface");
        auto* other=scene.spawnPrefab("Ground",{1280,25,1280},200);const auto otherId=other->id();other->setTerrain(std::make_shared<TerrainData>(33),true);
        through=200;check(scene.raycastTerrainTarget(rootId,origin,direction,through)&&approx(through,baseline),"Brush picking ignores other terrain objects");
        through=200;check(scene.raycastTerrainTarget(otherId,origin,direction,through)&&through<baseline,"Standalone terrain uses the same target-only picking");
        through=200;check(!scene.raycastTerrainTarget(rootId,{100000,100,1280},direction,through),"Target-only picking does not paint outside terrain boundaries");
        scene.destroyObject(otherId);scene.destroyObject(blockerId);
    }
    check(root->transform().position==glm::vec3(1280,0,1280)&&root->transform().scale==glm::vec3(1)&&root->body->GetActor()->getNbShapes()==0,"Terrain has an independent centered root without phantom collision");
    const auto centered=[&]{glm::vec2 low(1e9f),high(-1e9f);for(const auto& object:scene.objects())if(object->meshRenderer&&object->meshRenderer->terrainOwner==rootId&&object->id()!=rootId){const auto p=object->transform().position;low=glm::min(low,glm::vec2(p.x,p.z)-640.f);high=glm::max(high,glm::vec2(p.x,p.z)+640.f);}const auto p=scene.findObject(rootId)->transform().position;check(glm::length((low+high)*.5f-glm::vec2(p.x,p.z))<.001f,"Terrain bounds remain symmetric around the root");};centered();
    Object* other=nullptr;for(const auto& object:scene.objects())if(object->meshRenderer&&object->id()!=rootId){other=object.get();break;}
    scene.selectObject(other);check(scene.selectedObject()==root,"Selecting an internal region selects the unified terrain");
    const auto original=root->meshRenderer->terrain;const auto matrix=root->matrix();EditorHistory dimensions;
    dimensions.beginFrame(&scene);for(const auto& object:scene.objects())EditorHistory::touch(object.get());scene.resizeTerrainWorld(rootId,{3840,2560});dimensions.endFrame();
    check(scene.terrainStreamingStatistics().tiles==8&&root->matrix()==matrix&&root->meshRenderer->terrain==original,"World dimensions add internal tiles without scaling existing terrain");
    centered();
    check(dimensions.undo()&&scene.terrainStreamingStatistics().tiles==4,"Undo removes automatically added terrain tiles");
    check(dimensions.redo()&&scene.terrainStreamingStatistics().tiles==8,"Redo restores automatic terrain subdivision");
    float oldHeight=0;check(scene.sampleTerrainWorld(rootId,{1280,1280},oldHeight),"World height query crosses data regions");
    TerrainBrush brush;brush.radius=8;brush.strength=3;const std::array<glm::vec3,3> points{{{1278,0,1278},{1280,0,1280},{1282,0,1282}}};EditorHistory stroke;
    stroke.beginFrame(&scene);scene.brushTerrainWorld(rootId,points,brush,1,false,[](Object& object){EditorHistory::touch(&object);});stroke.endFrame();
    float raised=0;scene.sampleTerrainWorld(rootId,{1280,1280},raised);check(raised>oldHeight+1,"One stroke raises terrain across a four-tile junction");
    const auto seams=[&]{std::vector<Object*> tiles;for(const auto& object:scene.objects())if(object->meshRenderer&&object->meshRenderer->terrainOwner&&object->meshRenderer->terrain->resolution==1025)tiles.push_back(object.get());
        for(auto* a:tiles)for(auto* b:tiles){const auto delta=b->transform().position-a->transform().position;const auto& ad=*a->meshRenderer->terrain;const auto& bd=*b->meshRenderer->terrain;
            if(approx(delta.x,1280)&&approx(delta.z,0))for(int i=0;i<1025;++i)check(ad.heights[ad.index(1024,i)]==bd.heights[bd.index(0,i)]&&ad.colors[ad.index(1024,i)]==bd.colors[bd.index(0,i)],"World brush keeps X seams exact");
            if(approx(delta.z,1280)&&approx(delta.x,0))for(int i=0;i<1025;++i)check(ad.heights[ad.index(i,1024)]==bd.heights[bd.index(i,0)]&&ad.colors[ad.index(i,1024)]==bd.colors[bd.index(i,0)],"World brush keeps Z seams exact");
        }
    };seams();
    physx::PxRaycastBuffer hit;check(scene.editorPhysicsWorld()->GetScene().raycast({1280,100,1280},{0,-1,0},200,hit)&&hit.hasBlock&&approx(hit.block.position.y,raised,.02f),"Cross-tile brush updates native terrain collision");
    check(stroke.undo(),"Undo unified stroke");float undone=0;scene.sampleTerrainWorld(rootId,{1280,1280},undone);check(approx(undone,oldHeight,.01f),"Single undo restores every affected tile");check(stroke.redo(),"Redo unified stroke");seams();
    for(auto tool:{TerrainTool::Smooth,TerrainTool::Flatten,TerrainTool::Paint}){brush.tool=tool;scene.brushTerrainWorld(rootId,points,brush,.1f,false,[](Object&){});seams();}
    const std::array<glm::vec3,5> pathPoints{{{1260,0,1260},{1277,0,1280},{1280,0,1280},{1283,0,1280},{1300,0,1300}}};
    for(auto tool:{TerrainTool::Raise,TerrainTool::Smooth,TerrainTool::Flatten,TerrainTool::Paint}){
        auto pathBrush=brush;pathBrush.tool=tool;EditorHistory merged;std::map<Object::Id,int> captures;
        merged.beginFrame(&scene);scene.brushTerrainWorld(rootId,pathPoints,pathBrush,.2f,false,[&](Object& object){++captures[object.id()];EditorHistory::touch(&object);});merged.endFrame();
        std::map<Object::Id,std::shared_ptr<const TerrainData>> expected;for(const auto& [id,count]:captures){check(count==1,"A multi-point stroke captures each affected tile only once per frame");expected.emplace(id,scene.findObject(id)->meshRenderer->terrain);}check(merged.undo(),"Undo multi-point reference stroke");
        EditorHistory sequential;sequential.beginFrame(&scene);for(const auto& point:pathPoints)scene.brushTerrainWorld(rootId,std::span(&point,1),pathBrush,.2f/pathPoints.size(),false,[](Object& object){EditorHistory::touch(&object);});sequential.endFrame();
        for(const auto& [id,data]:expected){const auto& actual=*scene.findObject(id)->meshRenderer->terrain;check(actual.heights==data->heights&&actual.colors==data->colors,"Merged stroke preserves ordered dab results across tile boundaries");}seams();check(sequential.undo(),"Undo sequential reference stroke");
    }
    float distance=200;check(scene.raycastModel({1281,100,1281},{0,-1,0},distance)==scene.findObject(rootId),"Terrain picking returns unified owner across region boundaries");
    EditorHistory crop;crop.beginFrame(&scene);for(const auto& object:scene.objects())EditorHistory::touch(object.get());scene.resizeTerrainWorld(rootId,{1280,1280});crop.endFrame();check(scene.terrainStreamingStatistics().tiles==4,"Reducing dimensions crops internal coverage");check(crop.undo()&&scene.terrainStreamingStatistics().tiles==8,"Undo restores cropped terrain regions and brush data");seams();
    scene.resetTerrainWorld(rootId,[](Object&){});float reset=1;check(scene.sampleTerrainWorld(rootId,{1280,1280},reset)&&reset==0,"Reset applies to entire unified terrain");
    {
        RigidBodyDesc desc;desc.shape=BodyShape::Sphere;desc.position={1280,.5f,1280};RigidBody resting(*scene.editorPhysicsWorld(),desc);
        auto* sleeper=const_cast<physx::PxRigidActor*>(resting.GetActor())->is<physx::PxRigidDynamic>();sleeper->putToSleep();
        auto transform=scene.findObject(rootId)->transform();const auto original=transform;transform.position.y-=2;scene.findObject(rootId)->setTransform(transform);scene.update(0);
        check(!sleeper->isSleeping(),"Moving unified terrain root wakes supported bodies across hidden tiles");
        for(int frame=0;frame<30;++frame)scene.editorPhysicsWorld()->Update(1.f/60);
        check(resting.GetPosition().y<0,"Body falls when unified terrain moves down");
        scene.findObject(rootId)->setTransform(original);scene.update(0);
    }
    scene.resizeTerrainWorld(rootId,{3000.25f,2100.5f});
    const auto tileCount=scene.terrainStreamingStatistics().tiles;
    scene.resizeTerrainWorld(rootId,{3000.5f,2100.75f});
    check(scene.terrainWorldSize(rootId)==glm::vec2(3000.5f,2100.75f)&&scene.terrainStreamingStatistics().tiles==tileCount,"Fractional dimensions update without adding whole tiles");
    const float boundary=1280+1500.25f;
    hit=physx::PxRaycastBuffer{};check(scene.editorPhysicsWorld()->GetScene().raycast({boundary-.1f,100,1280},{0,-1,0},200,hit)&&hit.hasBlock,"Native heightfield reaches fractional terrain edge");
    hit=physx::PxRaycastBuffer{};check(!scene.editorPhysicsWorld()->GetScene().raycast({boundary+.1f,100,1280},{0,-1,0},200,hit),"No phantom collision outside fractional terrain edge");
    distance=200;check(!scene.raycastModel({boundary+.1f,100,1280},{0,-1,0},distance),"Picking excludes cropped terrain");
    scene.terrainWorldLod()->prepare({1280,200,1280});
    for(const auto& patch:scene.terrainWorldLod()->patches())for(const auto& vertex:patch.mesh->vertices()) {
        const auto p=glm::vec3(patch.matrix*glm::vec4(vertex.position,1));
        check(std::abs(p.x-1280)<=1500.251f&&std::abs(p.z-1280)<=1050.376f,"LOD geometry follows exact fractional boundaries");
    }
    {
        const auto* cached=scene.terrainWorldLod()->patches().front().mesh;
        scene.resizeTerrainWorld(rootId,{3000.75f,2100.9f});scene.terrainWorldLod()->prepare({1280,200,1280});
        check(scene.terrainWorldLod()->patches().front().mesh==cached,"Bounds-only world edits retain cached LOD meshes");
        const auto before=scene.terrainWorldSize(rootId);const auto oldTiles=scene.terrainStreamingStatistics().tiles;EditorHistory drag;
        std::map<Object::Id,std::uint64_t> collisionRevisions;for(const auto& object:scene.objects())if(object->body)collisionRevisions.emplace(object->id(),object->body->poseRevision());
        for(int frame=0;frame<3;++frame) {
            ImGui::NewFrame();ImGui::SetActiveID(0x6f3a101,nullptr);ImGui::KeepAliveID(0x6f3a101);drag.beginFrame(&scene);EditorHistory::beginTerrainResize(*root);
            scene.resizeTerrainWorld(rootId,{5100.f+frame*50,2600.f+frame*50},[](Object& object){EditorHistory::touchTerrainResize(object);});
            scene.update(0);scene.terrainWorldLod()->prepare({1280,200,1280});
            check(!scene.terrainWorldLod()->patches().empty(),"Resize preview updates render geometry while dragging");
            for(const auto& object:scene.objects())if(object->body){if(const auto found=collisionRevisions.find(object->id());found!=collisionRevisions.end())check(object->body->poseRevision()==found->second,"Dragging preserves existing collision geometry");else check(object->body->GetActor()->getNbShapes()==0,"New resize tiles defer collision creation until release");}
            if(frame==2)ImGui::ClearActiveID();drag.endFrame();ImGui::Render();
        }
        check(scene.terrainWorldSize(rootId)==glm::vec2(5200,2700),"Dragging applies world dimensions every frame");
        for(const auto& object:scene.objects())if(object->meshRenderer&&object->meshRenderer->terrainOwner==rootId&&object->id()!=rootId)check(object->body->GetActor()->getNbShapes()>0,"Release creates final native terrain collisions");
        check(drag.undo()&&scene.terrainWorldSize(rootId)==before&&scene.terrainStreamingStatistics().tiles==oldTiles&&!drag.canUndo(),"One undo restores an entire cross-block dimension drag");
        check(drag.redo()&&scene.terrainWorldSize(rootId)==glm::vec2(5200,2700),"One redo restores expanded blocks and dimensions");
        Object* pending=nullptr;for(const auto& object:scene.objects())if(object->meshRenderer&&object->id()!=rootId&&object->meshRenderer->terrain->resolution==17){pending=object.get();break;}
        check(pending,"Expansion initially uses lightweight native collision previews");const auto pendingId=pending->id();
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(10);
        while(scene.findObject(pendingId)->meshRenderer->terrain->resolution<65){scene.update(0);check(scene.terrainStreamingStatistics().error.empty(),"Background previews complete successfully");check(std::chrono::steady_clock::now()<deadline,"Background preview completes within timeout");std::this_thread::sleep_for(std::chrono::milliseconds(1));}
        auto edited=std::make_shared<TerrainData>(*scene.findObject(pendingId)->meshRenderer->terrain);edited->heights[0]+=.25f;scene.findObject(pendingId)->setTerrain(edited,true);
        for(int frame=0;frame<10;++frame){scene.update(0);std::this_thread::sleep_for(std::chrono::milliseconds(1));}
        check(scene.findObject(pendingId)->meshRenderer->terrain==edited,"Background generation preserves intervening terrain edits");
        check(drag.undo()&&scene.terrainWorldSize(rootId)==before&&scene.terrainStreamingStatistics().tiles==oldTiles,"Undo remains correct after background preview publication");
    }
    {
        const auto oldSize=scene.terrainWorldSize(rootId);const auto oldCount=scene.objectCount();EditorHistory drag;
        ImGui::NewFrame();ImGui::SetActiveID(0x6f3a103,nullptr);ImGui::KeepAliveID(0x6f3a103);drag.beginFrame(&scene);EditorHistory::beginTerrainResize(*root);
        scene.resizeTerrainWorld(rootId,{1000,1000},[](Object& object){EditorHistory::touchTerrainResize(object);});
        check(scene.objectCount()==oldCount,"Shrinking retains old collision tiles until release");
        bool hidden=false;for(const auto& object:scene.objects())if(object->meshRenderer&&object->meshRenderer->terrainResizeHidden){hidden=true;check(object->body->GetActor()->getNbShapes()>0&&object->body->GetActor()->getScene(),"Hidden cropped tiles retain active collision during drag");}
        check(hidden,"Shrinking hides cropped render tiles immediately");
        const auto collisionOutside=[&]{physx::PxRaycastBuffer hit;return scene.editorPhysicsWorld()->GetScene().raycast({1880,10000,1280},{0,-1,0},20000,hit)&&hit.hasBlock;};
        check(collisionOutside(),"Old collision coverage remains while the shrunken surface is previewed");
        scene.update(0);ImGui::ClearActiveID();drag.endFrame();ImGui::Render();
        check(scene.objectCount()<oldCount,"Release removes cropped collision tiles");
        check(!collisionOutside(),"Release removes collision outside final terrain dimensions");
        for(const auto& object:scene.objects())if(object->meshRenderer)check(!object->meshRenderer->terrainResizeHidden,"Release leaves no hidden resize tiles");
        check(drag.undo()&&scene.terrainWorldSize(rootId)==oldSize&&scene.objectCount()==oldCount,"Undo restores deferred shrink geometry and collision tiles");
        check(drag.redo()&&scene.terrainWorldSize(rootId)==glm::vec2(1000),"Redo restores deferred shrink");check(drag.undo(),"Restore terrain after shrink regression");
    }
    scene.resizeTerrainWorld(rootId,{3840,2560});scene.terrainWorldLod()->prepare({1280,200,1280});check(!scene.terrainWorldLod()->patches().empty(),"Unified resized terrain keeps global quadtree LOD");
    centered();const auto start=scene.findObject(rootId)->transform();EditorHistory movement;movement.beginFrame(&scene);EditorHistory::touch(scene.findObject(rootId));auto moved=start;moved.position+=glm::vec3(120,7,-240);scene.findObject(rootId)->setTransform(moved);movement.endFrame();scene.update(0);centered();
    float movedHeight=0;check(scene.sampleTerrainWorld(rootId,{1400,1040},movedHeight)&&approx(movedHeight,7),"Height queries follow root translation");
    scene.terrainWorldLod()->prepare({1400,200,1040});const auto textureFrame=glm::inverse(scene.findObject(rootId)->matrix());
    for(const auto& patch:scene.terrainWorldLod()->patches())for(const auto& vertex:patch.mesh->vertices()) {
        const auto local=glm::vec3(textureFrame*patch.matrix*glm::vec4(vertex.position,1));
        check(glm::length(vertex.texCoord-terrainTextureCoordinate(local))<.0001f,"Unified terrain texture follows root across every LOD block");
    }
    distance=200;check(scene.raycastModel({1400,100,1040},{0,-1,0},distance)==scene.findObject(rootId)&&approx(distance,93,.01f),"Picking follows translated internal terrain");
    hit=physx::PxRaycastBuffer{};check(scene.editorPhysicsWorld()->GetScene().raycast({1400,100,1040},{0,-1,0},200,hit)&&approx(hit.block.position.y,7,.01f),"Native terrain collision follows root translation");
    brush.tool=TerrainTool::Raise;const std::array<glm::vec3,1> movedPoints{{{1400,7,1040}}};scene.brushTerrainWorld(rootId,movedPoints,brush,1,false,[](Object&){});check(scene.sampleTerrainWorld(rootId,{1400,1040},movedHeight)&&movedHeight>9,"Cross-tile brush follows moved root");
    check(movement.undo(),"Undo centered root movement");scene.update(0);centered();check(scene.sampleTerrainWorld(rootId,{1280,1280},movedHeight)&&movedHeight>2&&movedHeight<4,"Undo movement preserves local sculpting");
    scene.selectObject(scene.findObject(rootId));scene.camera()->farPlane=10000;scene.camera()->position={1280,1000,2600};scene.camera()->lookAt({1280,0,1280});auto settings=scene.renderSettings();settings.rayTracing=false;scene.setRenderSettings(settings);
    const auto priorError=glGetError();ImGui::NewFrame();scene.render(0,320,240);ImGui::Render();const auto renderError=glGetError();std::cout<<"CENTER triangles="<<scene.triangleCount()<<" prior_gl="<<priorError<<" render_gl="<<renderError<<std::endl;check(scene.triangleCount()>0&&renderError==GL_NO_ERROR,"Centered terrain and whole-world selection render correctly");
    scene.destroyObject(rootId);check(scene.terrainStreamingStatistics().tiles==0,"Deleting the logical terrain removes internal regions");
    std::cout<<"PASS: terrain dimensions, automatic subdivision, unified selection, cross-tile brushes and undo/redo"<<std::endl;
}
static void unifiedTerrainTests() {
    const auto assets=std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"Assets";
    StandardScene scene(ShaderAssets::lighting(assets/"Shaders"),{},terrainTestsGpu);
    auto* root=scene.spawnPrefab("Ground",{13,4,-27},200);const auto id=root->id();const auto material=root->meshRenderer->material;
    root->meshRenderer->terrainLodEnabled=false;
    scene.configureTerrain(*root,std::make_shared<TerrainData>(129),true);
    check(root->meshRenderer->terrainLodEnabled,"Enabling terrain enables LOD by default");
    check(root->id()==id&&root->transform().position==glm::vec3(13,4,-27)&&root->transform().scale==glm::vec3(1),"Unified terrain preserves the object and surface origin");
    check(root->terrainSize()==glm::vec2(200)&&root->meshRenderer->material==material&&root->body->GetActor()->getNbShapes()==0,"Unified terrain preserves dimensions and prefab material without duplicate root collision");
    auto* first=scene.terrainWorldLod(id);check(first&&scene.terrainWorldResolution(id)==1025,"Ordinary terrain uses the shared world LOD and sampling defaults");
    EditorHistory lod;lod.beginFrame(&scene);EditorHistory::touch(root);root->meshRenderer->terrainLodStrength=4;lod.endFrame();
    check(lod.undo()&&approx(root->meshRenderer->terrainLodStrength,1),"Terrain LOD strength supports undo");
    check(lod.redo()&&approx(root->meshRenderer->terrainLodStrength,4),"Terrain LOD strength supports redo");
    root->meshRenderer->terrainLodStrength=1;
    auto* second=scene.spawnPrefab("Ground",{5000,0,0},200);const auto secondId=second->id();auto elevated=std::make_shared<TerrainData>(33);std::fill(elevated->heights.begin(),elevated->heights.end(),7.f);
    scene.configureTerrain(*second,elevated,true);
    check(scene.terrainWorldLod(id)==first&&scene.terrainWorldLod(secondId)!=first&&approx(scene.terrainHeight(secondId,{.5f,.5f}),7),"Multiple ground objects have independent terrain components");
    scene.resizeTerrainWorld(id,{2600,1500});check(root->terrainSize()==glm::vec2(2600,1500)&&root->transform().position==glm::vec3(13,4,-27),"Resizing subdivides one centered terrain object");
    TerrainBrush brush;brush.radius=6;brush.strength=3;const std::array<glm::vec3,1> points{{{653,4,-27}}};
    EditorHistory stroke;stroke.beginFrame(&scene);scene.brushTerrainWorld(id,points,brush,1,false,[](Object& object){EditorHistory::touch(&object);});stroke.endFrame();
    float height=0;check(scene.sampleTerrainWorld(id,{653,-27},height)&&height>6.9f,"Unified brush crosses an internal tile seam");
    check(approx(scene.terrainHeight(secondId,{.5f,.5f}),7),"Brushing one terrain preserves another terrain");
    physx::PxRaycastBuffer hit;check(scene.editorPhysicsWorld()->GetScene().raycast({653,50,-27},{0,-1,0},100,hit)&&hit.hasBlock&&approx(hit.block.position.y,height,.03f),"Unified seam edits immediately update native terrain collision");
    check(stroke.undo(),"Unified terrain brush can be undone");scene.update(0);check(scene.sampleTerrainWorld(id,{653,-27},height)&&approx(height,4),"Undo restores all tiles touched by a unified brush");
    check(stroke.redo(),"Unified terrain brush can be redone");scene.update(0);
    root->meshRenderer->terrainLodEnabled=false;
    scene.configureTerrain(*root,root->meshRenderer->terrain,false);check(!scene.terrainWorldLod(id)&&scene.terrainWorldLod(secondId),"Disabling one terrain leaves other worlds active");
    hit=physx::PxRaycastBuffer{};check(scene.editorPhysicsWorld()->GetScene().raycast({653,50,-27},{0,-1,0},100,hit)&&approx(hit.block.position.y,4,.01f),"Disabled terrain restores ordinary ground collision and hides internal heightfields");
    scene.configureTerrain(*root,root->meshRenderer->terrain,true);check(scene.sampleTerrainWorld(id,{653,-27},height)&&height>6.9f,"Re-enabling terrain retains sculpted tile data");
    check(root->meshRenderer->terrainLodEnabled,"Re-enabling terrain restores default LOD even after LOD was manually disabled");
    scene.resizeTerrainWorld(id,{200,200});EditorHistory resolution;resolution.beginFrame(&scene);scene.setTerrainResolution(id,130,[](Object& object){EditorHistory::touch(&object);});resolution.endFrame();
    check(scene.terrainWorldResolution(id)==130,"Unified terrain supports arbitrary integer resolutions");
    hit=physx::PxRaycastBuffer{};check(!scene.editorPhysicsWorld()->GetScene().raycast({113.1f,50,-27},{0,-1,0},100,hit),"Resolution changes retain exact clipped terrain boundaries");
    check(resolution.undo(),"Resolution changes can be undone");scene.update(0);check(scene.terrainWorldResolution(id)==1025,"Undo restores the terrain sampling definition");
    check(resolution.redo(),"Resolution changes can be redone");scene.update(0);check(scene.terrainWorldResolution(id)==130,"Redo restores the terrain sampling definition");
    lua_State* L=luaL_newstate();luaL_openlibs(L);SceneBindings bindings(scene);bindings.registerAll(L);
    runLua(L,"g=assert(scene.spawn('Ground',-5000,0,0,200,{terrain={height=2,resolution=130}})); assert(math.abs(scene.terrain_height(g,0,0)-2)<.001); assert(math.abs(scene.terrain_height(g,1,1)-2)<.001); assert(scene.set_terrain_size(g,1500,1700)); assert(scene.set_terrain(g,false)); assert(scene.set_terrain(g,true)); assert(math.abs(scene.terrain_height(g,.5,.5)-2)<.001)");
    lua_getglobal(L,"g");check(scene.terrainWorldResolution(static_cast<Object::Id>(lua_tointeger(L,-1)))==130,"Lua creation honors explicit resolution in the unified component");lua_pop(L,1);
    runLua(L,"assert(scene.set_terrain(g,{lod=false})); assert(scene.set_terrain(g,false)); assert(scene.set_terrain(g,true))");
    lua_getglobal(L,"g");auto* luaTerrain=scene.findObject(static_cast<Object::Id>(lua_tointeger(L,-1)));lua_pop(L,1);
    check(luaTerrain&&luaTerrain->meshRenderer->terrainLodEnabled,"Lua terrain re-enabling defaults to LOD");
    runLua(L,"assert(scene.set_terrain(g,{lod=false}))");check(!luaTerrain->meshRenderer->terrainLodEnabled,"Lua explicit LOD override remains available");
    lua_close(L);
    check(scene.loadScript(assets/"Scripts/Scene/Test/Default/data/scene.json"),"Default scene loads through the unified Ground factory");
    Object* defaultGround=nullptr;for(const auto& object:scene.objects())if(object->meshRenderer&&object->meshRenderer->groundSlab)defaultGround=object.get();
    check(defaultGround&&!defaultGround->meshRenderer->terrainEnabled&&scene.terrainStreamingStatistics().tiles==0,"Default scene retains ordinary ground until terrain is explicitly enabled");
    scene.configureTerrain(*defaultGround,std::make_shared<TerrainData>(),true);
    check(defaultGround->terrainSize()==glm::vec2(200),"Explicitly enabling terrain preserves default ground dimensions");
    const auto defaults=*defaultGround->meshRenderer->terrainDefinition;const auto defaultMaterial=defaultGround->meshRenderer->material;
    check(scene.loadScript(assets/"Scripts/Scene/Test/TerrainDemo/data/scene.json"),"Demo scene loads through the unified Ground factory");
    Object* demo=nullptr;for(const auto& object:scene.objects())if(object->meshRenderer&&object->meshRenderer->terrainOwner==object->id())demo=object.get();
    check(demo&&demo->terrainSize()==glm::vec2(33280)&&demo->meshRenderer->material==defaultMaterial,"Demo uses the same Ground prefab material at a larger terrain size");
    const auto& definition=*demo->meshRenderer->terrainDefinition;
    check(definition.tileSize==defaults.tileSize&&definition.resolution==defaults.resolution&&definition.lodScale==defaults.lodScale&&definition.loadRadius==defaults.loadRadius,"Default and Demo share chunking, LOD, resolution and streaming settings");
    scene.setTerrainResolution(demo->id(),130);scene.setTerrainResolution(demo->id(),1025);std::size_t resident=0;
    for(const auto& object:scene.objects())if(object->meshRenderer&&object->meshRenderer->terrainOwner==demo->id()&&object->id()!=demo->id())resident+=object->meshRenderer->terrain->heights.size();
    check(resident<4000000,"Changing huge terrain resolution preserves lazy tile allocation");
    std::cout<<"PASS: unified Ground terrain creation, multiple worlds, seam editing, toggling, resolution history and Lua scenes"<<std::endl;
}
static void integrationTests(const std::filesystem::path& directory) {
    WindowConfig config;config.visible=false;config.width=320;config.height=240;Window window(config);
    ImGuiSystem ui(window);
    {
        TerrainTestScene scene;SceneRenderer renderer(scene,ShaderAssets::lighting(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"Assets/Shaders"));
        const glm::vec3 position{3,5,-7};auto* ground=scene.spawnPrefab("Ground",position,20);
        check(ground->transform().position==position&&ground->body->GetPosition()==position,"Ground origin is the center of its top surface");
        physx::PxShape* shape=nullptr;ground->body->GetActor()->getShapes(&shape,1);
        check(shape&&approx(shape->getLocalPose().p.y,-.5f),"Ground box extends below the surface origin");
        const auto verify=[&]{
            const auto matrix=ground->matrix();const auto up=glm::normalize(glm::vec3(matrix[1]));const auto origin=ground->transform().position+up*10.f;
            float distance=20;glm::vec3 normal;const bool visualHit=renderer.raycastObject(*ground,origin,-up,distance,normal);std::cout<<"PIVOT visual="<<visualHit<<" distance="<<distance<<" terrain="<<ground->meshRenderer->terrainEnabled<<" rotation="<<ground->transform().rotationDegrees.x<<std::endl;check(visualHit&&approx(distance,10,.002f),"Ground visual surface stays on the rotation pivot");
            physx::PxRaycastBuffer hit;check(scene.physics.GetScene().raycast({origin.x,origin.y,origin.z},{-up.x,-up.y,-up.z},20,hit)&&hit.hasBlock&&approx(hit.block.distance,10,.002f),"Ground collision and surface pivot agree after rotation and resize");
        };
        verify();auto transform=ground->transform();transform.rotationDegrees={25,40,10};transform.scale={36,1,22};ground->setTransform(transform);verify();
        ground->setTerrain(std::make_shared<TerrainData>(33),true);check(ground->transform().position==position,"Enabling terrain preserves the surface origin");verify();
        ground->setTerrain(ground->meshRenderer->terrain,false);verify();
        Prefab preview;preview.name="Ground";preview.modelName="Plane";preview.model=ModelType::Plane;preview.collision=BodyShape::Box;preview.groundSlab=true;preview.isStatic=true;
        preview.physics.collision.mode=CollisionMode::Primitive;PrefabCollisionPreview collision;collision.update(preview);check(collision.error().empty()&&collision.triangles()==12,"Ground prefab preview retains the downward collision box");
        std::cout<<"PASS ground surface pivot and collision alignment\n";
    }
    {
        TerrainTestScene scene;SceneRenderer renderer(scene,ShaderAssets::lighting(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"Assets/Shaders"));
        auto* ground=scene.spawnPrefab("Ground",{0,0,0},200);
        for(float size:{200.f,400.f,1000.f}) {
            auto transform=ground->transform();transform.scale={size,1,size};ground->setTransform(transform);
            const auto& mesh=renderer.objectMesh(*ground);const auto vertices=mesh.vertices();
            check(approx(vertices[1].texCoord.x-vertices[0].texCoord.x,size/200.f),"Ground dimensions preserve texture density");
            check(&renderer.objectMesh(*ground)==&mesh,"Unchanged ground reuses texture-coordinate mesh");
            std::vector<glm::vec2> coordinates;for(const auto& vertex:vertices)coordinates.push_back(vertex.texCoord);
            transform.position+=glm::vec3(73,2,-119);transform.rotationDegrees={12,37,8};ground->setTransform(transform);
            const auto moved=renderer.objectMesh(*ground).vertices();
            for(std::size_t i=0;i<moved.size();++i)check(glm::length(moved[i].texCoord-coordinates[i])<.00001f,"Ground texture follows translation and rotation");
        }
        auto data=std::make_shared<TerrainData>(129);TerrainLodMesh lod;
        for(float width:{200.f,1280.f,5120.f})for(float distance:{10.f,10000.f}) {
            const auto matrix=glm::translate(glm::mat4(1),glm::vec3(720,0,-840))*glm::rotate(glm::mat4(1),.7f,glm::vec3(0,1,0))*glm::scale(glm::mat4(1),glm::vec3(width,1,width));
            lod.prepare(data,matrix,{720,distance,-840},true);
            for(const auto& patch:lod.patches())for(const auto& vertex:patch.mesh->vertices()) {
                const auto local=vertex.position*glm::vec3(width,1,width);
                check(approx(vertex.texCoord.x,local.x/200.f+.5f)&&approx(vertex.texCoord.y,.5f-local.z/200.f),"Terrain LOD texture stays anchored to local dimensions");
            }
        }
        std::cout<<"PASS ground and terrain LOD texture density\n";
    }
    {
        TerrainTestScene scene;auto* ground=scene.spawnPrefab("Ground",{0,0,0},20);scene.selectObject(ground);
        auto data=std::make_shared<TerrainData>(33);TerrainBrush brush;brush.strength=3;brush.radius=4;data->brush({0,.5f,0},{20,1,20},brush,1);
        const auto* actor=ground->body->GetActor();ground->setTerrain(data,true);check(actor==ground->body->GetActor(),"Terrain preserves actor identity");
        physx::PxShape* terrainShape=nullptr;ground->body->GetActor()->getShapes(&terrainShape,1);
        check(terrainShape&&terrainShape->getGeometry().getType()==physx::PxGeometryType::eHEIGHTFIELD,"Terrain uses native PhysX heightfield geometry");
        check(terrainShape->getSimulationFilterData().word3==HeightFieldCollision::filterTag,"Heightfield contacts use compatible contact generation");
        const auto& mesh=ground->meshRenderer->terrainMesh();float visualDistance=100;glm::vec3 normal;
        check(mesh.raycast(ground->terrainMatrix(),{0,20,0},{0,-1,0},visualDistance,normal),"Visible terrain is pickable");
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
        const auto worldTop=glm::vec3(ground->terrainMatrix()*glm::vec4(0,6.5f,0,1));const auto worldUp=glm::normalize(glm::vec3(ground->terrainMatrix()[1]));
        const auto origin=worldTop+worldUp*20.f;hit=physx::PxRaycastBuffer{};
        check(scene.physics.GetScene().raycast({origin.x,origin.y,origin.z},{-worldUp.x,-worldUp.y,-worldUp.z},100,hit,physx::PxHitFlag::eDEFAULT,staticOnly)&&approx(hit.block.distance,20,.02f),"Collision follows ground rotation and nonuniform scale");
        lua_State* L=luaL_newstate();luaL_openlibs(L);SceneBindings bindings(scene);bindings.registerAll(L);
        runLua(L,"g=assert(scene.spawn('Ground',30,0,0,20,{terrain=true,resolution=65,height=2})); assert(math.abs(scene.terrain_height(g,.5,.5)-2)<.001); assert(scene.set_terrain(g,false)); assert(scene.set_terrain(g,{enabled=true,resolution=33,height=4})); assert(math.abs(scene.terrain_height(g,.5,.5)-4)<.001)");
        runLua(L,"assert(scene.save_terrain==nil and scene.load_terrain==nil); assert(scene.set_terrain(g,{height=1})); assert(math.abs(scene.terrain_height(g,.5,.5)-1)<.001)");
        runLua(L,"assert(not pcall(function() scene.set_terrain(g,{resolution=9999}) end)); assert(not pcall(function() scene.set_static(g,false) end)); assert(not pcall(function() scene.spawn('Cube',0,0,0,1,{terrain=true}) end))");
        runLua(L,"local h={}; for i=1,17*17 do h[i]=i*.001 end; assert(scene.set_terrain(g,{resolution=17,heights=h})); assert(math.abs(scene.terrain_height(g,0,0)-.001)<.00001); assert(math.abs(scene.terrain_height(g,1,1)-.289)<.00001); h[2]=0/0; assert(not pcall(function() scene.set_terrain(g,{resolution=17,heights=h}) end)); assert(math.abs(scene.terrain_height(g,0,0)-.001)<.00001); assert(not pcall(function() scene.set_terrain(g,{resolution=17,heights={1}}) end))");
        const auto count=scene.objectCount();runLua(L,"assert(not pcall(function() scene.spawn('Ground',0,0,0,1,{terrain=true,resolution=9999}) end))");check(scene.objectCount()==count,"Failed Lua spawn does not leave an object");
        runLua(L,"g2=assert(scene.spawn('Ground',60,0,0,20,{terrain={enabled=true,resolution=33,height=2}})); assert(math.abs(scene.terrain_height(g2,.5,.5)-2)<.001); g3=assert(scene.spawn('Ground',90,0,0,20,true,true)); assert(scene.terrain_height(g3,.5,.5)==0); assert(not pcall(function() scene.spawn('Ground',0,0,0,20,{terrain='invalid'}) end))");
        for(float width:{250.f,450.f,900.f})for(int tool=0;tool<5;++tool) {
            ui.beginFrame();ImGui::SetNextWindowSize({width,680});ImGui::Begin("Terrain parameters");
            scene.terrainEditor().brush.tool=static_cast<TerrainTool>(tool);TerrainPanel::draw(scene,*ground);
            ImGui::End();ui.render();check(glGetError()==GL_NO_ERROR,"Terrain parameter panel renders for all tools and widths");
        }
        unifiedTerrainTests();terrainDimensionsTests(directory);heightfieldTests();
        localHeightfieldTests();terrainSupportWakeTests();
        terrainDemoTests();
        terrainJsonTests(directory);
        terrainLodTests();terrainQuadtreeTests();terrainMorphSeamTests();terrainRaycastTests();collisionDebugCacheTests();localWorldLodTests();hugeTerrainTests(directory);
        lua_close(L);
    }
}
static void standardSceneGpuTests() {
    WindowConfig config;config.visible=false;config.width=320;config.height=240;Window window(config);ImGuiSystem ui(window);
    const auto assets=std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"Assets";
    const auto shader=ShaderAssets::lighting(assets/"Shaders");
    auto resources=std::make_shared<SceneRenderResources>();
    for(int round=0;round<3;++round)for(const char* name:{"Default","TerrainDemo"}) {
        std::cout<<"SCENE "<<name<<" round "<<round<<std::endl;
        StandardScene scene(shader,assets/"Scripts/Scene/Test"/name/"data/scene.json",true,resources);scene.onEnter();
        check(scene.editorPhysicsWorld()->UsesGpu(),"Scene switching retains GPU dynamics");
        for(int frame=0;frame<240;++frame)scene.update(1.f/60);
        if(std::string_view(name)=="TerrainDemo") {
            auto settings=scene.renderSettings();settings.rayTracing=false;scene.setRenderSettings(settings);
            const auto draw=[&]{ui.beginFrame();scene.render(0,320,240);ui.render();};
            draw();const auto detailed=scene.triangleCount();
            scene.setDebugOptions(true,false);draw();draw();
            scene.camera()->position={0,12000,20000};scene.camera()->farPlane=50000;scene.camera()->lookAt({0,0,0});draw();
            check(scene.triangleCount()<detailed,"Rendered terrain reduces triangles as the camera moves away");
            check(glGetError()==GL_NO_ERROR,"Large LOD terrain renders without OpenGL errors");
        }
        scene.releaseRenderSceneResources();scene.onExit();
    }
}

static void importedTerrainTests(const std::filesystem::path& directory) {
    const auto assets=std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"Assets";const auto folder=assets/"Scripts/Scene/Test/TerrainDemo/data";
    const auto manifest=nlohmann::json::parse(std::ifstream(folder/"terrain-world-main.json"));const auto config=manifest.at("generator");TerrainGenerator generator(config,folder);
    auto baseConfig=config;baseConfig.erase("detail");TerrainGenerator base(baseConfig,folder);float smallest=1e9f,largest=-1e9f;
    for(int z=-40;z<=40;++z)for(int x=-40;x<=40;++x){const float delta=generator.height(x*1.25,z*1.25)-base.height(x*1.25,z*1.25);check(std::abs(delta)<=6.51f,"Added roughness stays within its meter-scale envelope");smallest=std::min(smallest,delta);largest=std::max(largest,delta);}
    check(largest-smallest>2,"Imported terrain gains visible small-scale relief");
    auto badDetail=config;badDetail["detail"]["layers"][0]["amplitude"]=-1;bool badRejected=false;try{TerrainGenerator broken(badDetail,folder);}catch(const std::exception&){badRejected=true;}check(badRejected,"Invalid roughness settings are rejected");
    check(generator.height(6568,6387)>3700&&generator.height(6568,6387)<3800,"Imported heightmap preserves Mount Fuji summit elevation");
    check(generator.height(-6169,-5122)>880&&generator.height(-6169,-5122)<920,"Imported heightmap preserves Lake Motosu elevation");
    auto a=generator.generate(-1,0,1280,65),b=generator.generate(0,0,1280,65);for(int i=0;i<65;++i)check(a->heights[a->index(64,i)]==b->heights[b->index(0,i)],"Imported heightmap tile boundaries agree");
    auto invalid=config;invalid["resolution"]=2048;bool rejected=false;try{TerrainGenerator broken(invalid,folder);}catch(const std::exception&){rejected=true;}check(rejected,"Incorrect heightmap byte count is rejected");
    WindowConfig windowConfig;windowConfig.visible=false;windowConfig.width=1280;windowConfig.height=720;Window window(windowConfig);ImGuiSystem ui(window);
    StandardScene scene(ShaderAssets::lighting(assets/"Shaders"),assets/"Scripts/Scene/Test/TerrainDemo/data/scene.json",true);scene.onEnter();check(scene.scriptError().empty(),"Imported terrain Lua demo loads");
    check(scene.camera()->position.x==0&&scene.camera()->position.z==0&&approx(scene.camera()->position.y,generator.height(0,0)+2,.01f),"Demo camera returns to its original horizontal origin at two meters above the roughened terrain");
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(60);do{scene.update(0);check(scene.terrainStreamingStatistics().error.empty(),"Imported terrain streams successfully");std::this_thread::sleep_for(std::chrono::milliseconds(1));}while(scene.terrainStreamingStatistics().pending&&std::chrono::steady_clock::now()<deadline);
    check(!scene.terrainStreamingStatistics().pending,"Imported terrain streaming completes");
    Object* root=nullptr;int terrainRoots=0;for(const auto& object:scene.objects())if(object->meshRenderer&&object->meshRenderer->terrainOwner==object->id()){root=object.get();++terrainRoots;}
    check(root&&terrainRoots==1&&root->terrainSize()==glm::vec2(33280),"Imported demo remains one automatically tiled terrain object");
    float height=0;check(scene.sampleTerrainWorld(root->id(),{-6169,-5122},height)&&approx(height,generator.height(-6169,-5122),.1f),"Scene samples imported lake height");
    float distance=10000;check(scene.raycastTerrainTarget(root->id(),{-6169,10000,-5122},{0,-1,0},distance)&&std::abs(10000-distance-height)<10,"Imported terrain supports brush picking");
    physx::PxRaycastBuffer hit;check(scene.editorPhysicsWorld()->GetScene().raycast({-6169,10000,-5122},{0,-1,0},10000,hit)&&hit.hasBlock&&std::abs(hit.block.position.y-height)<10,"Native heightfield collision matches the imported lake");
    auto settings=scene.renderSettings();settings.rayTracing=false;scene.setRenderSettings(settings);for(int i=0;i<8;++i){ui.beginFrame();scene.render(0,1280,720);ui.render();}glFinish();check(scene.triangleCount()>0&&glGetError()==GL_NO_ERROR,"Imported terrain demo renders");
    std::vector<unsigned char> pixels(1280*720*3);gl::BindBuffer(0x88EB,0);glReadPixels(0,0,1280,720,GL_RGB,GL_UNSIGNED_BYTE,pixels.data());std::ofstream output(directory/"FujiMotosuPreview.ppm",std::ios::binary);output<<"P6\n1280 720\n255\n";for(int y=719;y>=0;--y)output.write(reinterpret_cast<const char*>(pixels.data()+y*1280*3),1280*3);
    std::cout<<"PASS imported Fuji/Motosu heightmap, lake elevation, seams, GPU heightfield, picking and demo rendering"<<std::endl;scene.releaseRenderSceneResources();scene.onExit();
}
static void terrainBenchmark(bool huge,const std::filesystem::path& directory) {
    WindowConfig config;config.visible=false;config.width=1280;config.height=720;Window window(config);ImGuiSystem ui(window);
    const auto assets=std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"Assets";
    StandardScene scene(ShaderAssets::lighting(assets/"Shaders"),assets/"Scripts/Scene/Test/TerrainDemo/data/scene.json",false);scene.onEnter();
    {const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(60);do{scene.update(0);std::this_thread::sleep_for(std::chrono::milliseconds(1));}while(scene.terrainStreamingStatistics().pending&&std::chrono::steady_clock::now()<deadline);}
    auto settings=scene.renderSettings();settings.rayTracing=false;scene.setRenderSettings(settings);
    const auto draw=[&]{ui.beginFrame();scene.render(0,1280,720);ui.render();glFinish();};
    for(int i=0;i<8;++i)draw();
    if(huge) {
        std::vector<std::uint8_t> pixels(1280*720*4);glReadPixels(0,0,1280,720,0x80E1,GL_UNSIGNED_BYTE,pixels.data());
        std::array<std::uint8_t,54> header{};header[0]='B';header[1]='M';header[26]=1;header[28]=32;
        const auto put=[&](int at,std::uint32_t value){for(int i=0;i<4;++i)header[at+i]=std::uint8_t(value>>(i*8));};put(2,std::uint32_t(54+pixels.size()));put(10,54);put(14,40);put(18,1280);put(22,720);
        std::ofstream out(directory/"HugeTerrainPreview.bmp",std::ios::binary);out.write(reinterpret_cast<const char*>(header.data()),header.size());out.write(reinterpret_cast<const char*>(pixels.data()),pixels.size());
        const auto stats=scene.terrainStreamingStatistics();check(stats.error.empty(),"World benchmark streams without errors");std::cout<<"BENCH world_tiles="<<stats.tiles<<" detailed="<<stats.detailed<<std::endl;
    }
    for(bool moving:{false,true}) {
        std::vector<double> times;
        for(int i=0;i<60;++i) {
            if(moving){scene.camera()->position.x=900+float(i)*20;scene.camera()->lookAt({200,100,100});}
            const auto start=std::chrono::steady_clock::now();draw();
            times.push_back(std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count());
        }
        std::sort(times.begin(),times.end());
        std::cout<<"BENCH moving="<<moving<<" median_ms="<<times[30]<<" p95_ms="<<times[57]<<" triangles="<<scene.triangleCount()<<std::endl;
    }
    scene.releaseRenderSceneResources();scene.onExit();
}

static void worldLodPreview(const std::filesystem::path& directory) {
    WindowConfig config;config.visible=false;config.width=1280;config.height=720;Window window(config);ImGuiSystem ui(window);
    const auto assets=std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"Assets";
    StandardScene scene(ShaderAssets::lighting(assets/"Shaders"),assets/"Scripts/Scene/Test/TerrainDemo/data/scene.json",false);scene.onEnter();
    auto settings=scene.renderSettings();settings.wireframe=true;settings.rayTracing=false;scene.setRenderSettings(settings);
    for(int altitude:{100,4000,20000}) {
        scene.camera()->position={0,float(altitude),float(altitude)*.5f};scene.camera()->lookAt({0,0,0});
        for(int i=0;i<3;++i){ui.beginFrame();scene.render(0,1280,720);ui.render();glFinish();}
        check(glGetError()==GL_NO_ERROR,"Global wireframe renders without OpenGL errors");
        std::vector<std::uint8_t> pixels(1280*720*4);glReadPixels(0,0,1280,720,0x80E1,GL_UNSIGNED_BYTE,pixels.data());
        std::array<std::uint8_t,54> header{};header[0]='B';header[1]='M';header[26]=1;header[28]=32;
        const auto put=[&](int at,std::uint32_t value){for(int i=0;i<4;++i)header[at+i]=std::uint8_t(value>>(i*8));};put(2,std::uint32_t(54+pixels.size()));put(10,54);put(14,40);put(18,1280);put(22,720);
        std::ofstream out(directory/("GlobalLod-"+std::to_string(altitude)+".bmp"),std::ios::binary);out.write(reinterpret_cast<const char*>(header.data()),header.size());out.write(reinterpret_cast<const char*>(pixels.data()),pixels.size());
        std::cout<<"WIREFRAME altitude="<<altitude<<" triangles="<<scene.triangleCount()<<std::endl;
    }
    scene.releaseRenderSceneResources();scene.onExit();
}
static void terrainResizeBenchmark() {
    WindowConfig config;config.visible=false;config.width=320;config.height=240;Window window(config);ImGuiSystem ui(window);
    const auto assets=std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"Assets";
    StandardScene scene(ShaderAssets::lighting(assets/"Shaders"),assets/"Scripts/Scene/Test/TerrainDemo/data/scene.json",false);scene.onEnter();
    Object* root=nullptr;for(const auto& object:scene.objects())if(object->meshRenderer&&object->meshRenderer->terrainOwner==object->id())root=object.get();
    check(root,"Resize benchmark terrain root exists");scene.selectObject(root);EditorHistory history;
    scene.terrainWorldLod()->prepare({0,2,0});std::vector<double> times;
    for(int frame=0;frame<12;++frame) {
        ImGui::NewFrame();const auto start=std::chrono::steady_clock::now();history.beginFrame(&scene);
        ImGui::SetActiveID(0x6f3a100,nullptr);ImGui::KeepAliveID(0x6f3a100);EditorHistory::beginTerrainResize(*root);
        scene.resizeTerrainWorld(root->id(),{33260.f-frame*10,33267.f-frame*7},[](Object& object){EditorHistory::touchTerrainResize(object);});
        if(frame==11)ImGui::ClearActiveID();
        history.endFrame();scene.terrainWorldLod()->prepare({0,2,0});
        times.push_back(std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count());ImGui::Render();
    }
    std::sort(times.begin(),times.end());std::cout<<"RESIZE median_ms="<<times[times.size()/2]<<" max_ms="<<times.back()<<std::endl;
    const auto expansionStart=std::chrono::steady_clock::now();scene.resizeTerrainWorld(root->id(),{33300,33300});scene.terrainWorldLod()->prepare({0,2,0});
    std::cout<<"RESIZE expansion_ms="<<std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-expansionStart).count()<<" tiles="<<scene.terrainStreamingStatistics().tiles<<std::endl;
    scene.releaseRenderSceneResources();scene.onExit();
}
static void terrainResizeFrameBenchmark(bool gpu=false,float extent=33280) {
    WindowConfig config;config.visible=false;config.width=1280;config.height=720;Window window(config);ImGuiSystem ui(window);
    const auto assets=std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"Assets";
    StandardScene scene(ShaderAssets::lighting(assets/"Shaders"),assets/"Scripts/Scene/Test/TerrainDemo/data/scene.json",gpu);scene.onEnter();
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(60);
    do{scene.update(0);std::this_thread::sleep_for(std::chrono::milliseconds(1));}while(scene.terrainStreamingStatistics().pending&&std::chrono::steady_clock::now()<deadline);
    Object* root=nullptr;for(const auto& object:scene.objects())if(object->meshRenderer&&object->meshRenderer->terrainOwner==object->id())root=object.get();check(root,"Full-frame benchmark root exists");
    if(extent!=33280){scene.resizeTerrainWorld(root->id(),{extent,extent});const auto wait=std::chrono::steady_clock::now()+std::chrono::seconds(60);do{scene.update(0);std::this_thread::sleep_for(std::chrono::milliseconds(1));}while(scene.terrainStreamingStatistics().pending&&std::chrono::steady_clock::now()<wait);}
    for(int mode=0;mode<5;++mode) {
        scene.selectObject(mode?root:nullptr);scene.setDebugOptions(mode==4,false);EditorHistory history;std::vector<double> total,update,resize,render;
        for(int frame=-3;frame<15;++frame) {
            const auto start=std::chrono::steady_clock::now();scene.update(1.f/60);const auto updated=std::chrono::steady_clock::now();
            ui.beginFrame();history.beginFrame(&scene);
            if(mode>=2&&frame>=0) {
                ImGui::SetActiveID(0x6f3a102,nullptr);ImGui::KeepAliveID(0x6f3a102);EditorHistory::beginTerrainResize(*root);
                const float size=mode==3?extent+20.f+frame*170.f:extent-40.f-frame*7.f;
                scene.resizeTerrainWorld(root->id(),{size,size},[](Object& object){EditorHistory::touchTerrainResize(object);});
                if(frame==14)ImGui::ClearActiveID();
            }
            if(mode){ImGui::Begin("Properties");ObjectPanels::drawProperties(&scene);ImGui::End();}
            history.endFrame();const auto resized=std::chrono::steady_clock::now();
            scene.render(0,1280,720);ui.render();glFinish();const auto done=std::chrono::steady_clock::now();
            if(mode==3&&frame>=0)std::cout<<"RESIZE_STEP frame="<<frame<<" update="<<std::chrono::duration<double,std::milli>(updated-start).count()<<" edit="<<std::chrono::duration<double,std::milli>(resized-updated).count()<<" render="<<std::chrono::duration<double,std::milli>(done-resized).count()<<std::endl;
            if(frame>=0){total.push_back(std::chrono::duration<double,std::milli>(done-start).count());update.push_back(std::chrono::duration<double,std::milli>(updated-start).count());resize.push_back(std::chrono::duration<double,std::milli>(resized-updated).count());render.push_back(std::chrono::duration<double,std::milli>(done-resized).count());}
        }
        const auto median=[](std::vector<double> values){std::sort(values.begin(),values.end());return values[values.size()/2];};
        std::cout<<"RESIZE_FRAME mode="<<mode<<" total="<<median(total)<<" update="<<median(update)<<" edit="<<median(resize)<<" render="<<median(render)<<" max="<<*std::max_element(total.begin(),total.end())<<std::endl;
    }
    scene.releaseRenderSceneResources();scene.onExit();
}
static void terrainBatchSceneTests() {
    WindowConfig config;config.visible=false;config.width=640;config.height=360;Window window(config);ImGuiSystem ui(window);
    const auto assets=std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"Assets";
    {
        Shader shader(ShaderAssets::lighting(assets/"Shaders"),{"Shadow"});Material material(shader);Graphics graphics;TerrainBatchRenderer batch;Object object("Batch fixture");MaterialSettings settings;
        auto data=std::make_shared<TerrainData>(33);data->heights[data->index(16,16)]=8;
        TerrainLodMesh lod;const auto matrix=glm::scale(glm::mat4(1),glm::vec3(160,1,160));const glm::vec3 camera{0,25,0};lod.prepare(data,matrix,camera,true);
        auto vp=glm::orthoRH_NO(-100.f,100.f,-100.f,100.f,.1f,400.f)*glm::lookAtRH(glm::vec3(0,100,60),glm::vec3(0),glm::vec3(0,0,-1));material.set("lightSpaceMatrix",vp);
        std::vector<SceneMeshDraw> draws;for(const auto& patch:lod.patches())draws.push_back({&object,patch.mesh.get(),matrix,&settings,glm::vec3(1),{},"Terrain"});
        gl::BindFramebuffer(gl::Framebuffer,0);glViewport(0,0,640,360);glEnable(GL_DEPTH_TEST);glDepthMask(GL_TRUE);glDisable(GL_CULL_FACE);
        const auto depth=[&](bool batched){
            material.set("lightSpaceMatrix",vp);
            glClear(GL_DEPTH_BUFFER_BIT);batch.beginFrame();
            if(batched)batch.draw(draws,material,vp,"Shadow",[](const SceneMeshDraw&){});
            else for(const auto& draw:draws)graphics.DrawMesh(*draw.mesh,material,draw.matrix,vp,"Shadow");
            std::vector<float> result(640*360);glFinish();gl::BindBuffer(0x88EB,0);glReadPixels(0,0,640,360,GL_DEPTH_COMPONENT,GL_FLOAT,result.data());return result;
        };
        const auto original=depth(false),batched=depth(true);float error=0;std::size_t covered=0;
        for(std::size_t i=0;i<original.size();++i){error=std::max(error,std::abs(original[i]-batched[i]));covered+=original[i]<1;}
        check(covered>1000&&error<.000001f,"Batched shadow depth matches individual terrain draws");
        check(batch.statistics().textureSamples==33*33,"Terrain arrays upload each source once when first used");
        depth(true);check(batch.statistics().textureSamples==0&&batch.statistics().parameterUploads==0,"Static terrain batches reuse textures and parameter buffers");
        check(batch.statistics().planReuses==1&&batch.statistics().parameterRecords==0&&batch.statistics().clipRecords==0,"Static terrain drawing reuses the batch plan without regenerating parameter records");
        const auto initialVp=vp;vp=glm::translate(glm::mat4(1),glm::vec3(.01f,0,0))*vp;depth(true);
        check(batch.statistics().planReuses==1&&batch.statistics().parameterRecords==0&&batch.statistics().clipRecords==draws.size(),"Camera view changes update only cached terrain clip matrices");vp=initialVp;depth(true);
        auto edited=std::make_shared<TerrainData>(*data);edited->heights[edited->index(16,16)]+=2;lod.prepare(edited,matrix,camera,true);depth(true);
        check(batch.statistics().textureSamples==1&&batch.statistics().heightSamples==1&&batch.statistics().colorSamples==0&&batch.statistics().textureBytes==sizeof(float),"A terrain height edit uploads only one height texel");
        auto painted=std::make_shared<TerrainData>(*edited);painted->colors[painted->index(16,16)]={1,0,0};lod.prepare(painted,matrix,camera,true);depth(true);
        check(batch.statistics().textureSamples==1&&batch.statistics().heightSamples==0&&batch.statistics().colorSamples==1&&batch.statistics().textureBytes==sizeof(glm::vec3),"A terrain color edit uploads only one color texel");check(glGetError()==GL_NO_ERROR,"Terrain batch cache and shadow tests leave no OpenGL errors");
        auto mixed=std::make_shared<TerrainData>(*painted);mixed->heights[mixed->index(2,3)]+=1;mixed->colors[mixed->index(29,30)]={0,1,0};lod.prepare(mixed,matrix,camera,true);depth(true);
        check(batch.statistics().heightSamples==1&&batch.statistics().colorSamples==1&&batch.statistics().textureBytes==sizeof(float)+sizeof(glm::vec3),"Distant height and color edits upload separate minimal rectangles");
        batch.draw(draws,material,vp,"Shadow",[](const SceneMeshDraw&){});check(batch.statistics().textureBytes==sizeof(float)+sizeof(glm::vec3),"Multiple draws in one frame reuse the merged terrain upload");
        lod.prepare(painted,matrix,camera,true);depth(true);
        check(batch.statistics().planReuses==1,"Local terrain edits retain the existing batch membership");
        lod.prepare(painted,matrix,camera+glm::vec3(1,0,0),true);depth(true);check(batch.statistics().planReuses==1&&batch.statistics().textureSamples==0&&batch.statistics().parameterRecords==draws.size(),"Terrain camera movement updates parameters without reuploading heights or regrouping patches");
        auto withSkirt=std::make_shared<TerrainData>(*painted);withSkirt->skirtDepth=.5f;lod.prepare(withSkirt,matrix,camera+glm::vec3(1,0,0),true);depth(true);check(batch.statistics().planReuses==1&&batch.statistics().textureSamples==0&&batch.statistics().parameterRecords==draws.size(),"Terrain parameter-only edits refresh cached records without reuploading samples");
        for(int frame=0;frame<241;++frame)batch.beginFrame();depth(true);check(batch.statistics().planBuilds==1&&batch.statistics().textureSamples==33*33,"Expired terrain plans and texture slots rebuild safely after cache aging");
        TerrainLodMesh deferred;gl::ActiveTexture(gl::Texture0+35);glBindTexture(GL_TEXTURE_2D,0);deferred.prepare(data,matrix,camera,true,{},nullptr,1,true);check(deferred.statistics().textureSamples==0,"Batched world terrain defers independent height texture allocation");
        const auto* deferredMesh=deferred.patches().front().mesh.get();const auto* fixedIndices=deferredMesh->indices().data();std::vector<SceneMeshDraw> deferredDraws{{&object,deferredMesh,matrix,&settings,glm::vec3(1),{},"Terrain"}};
        batch.beginFrame();batch.draw(deferredDraws,material,vp,"Shadow",[](const SceneMeshDraw&){});gl::ActiveTexture(gl::Texture0+35);GLint legacy=0;glGetIntegerv(GL_TEXTURE_BINDING_2D,&legacy);check(legacy==0,"Terrain batching uploads its texture array without a duplicate independent texture");
        graphics.DrawMesh(*deferredMesh,material,matrix,vp,"Shadow");gl::ActiveTexture(gl::Texture0+35);glGetIntegerv(GL_TEXTURE_BINDING_2D,&legacy);check(legacy!=0,"Individual fallback drawing creates terrain textures on demand");
        auto deferredEdit=std::make_shared<TerrainData>(*data);deferredEdit->heights[deferredEdit->index(16,16)]+=1;deferred.prepare(deferredEdit,matrix,camera,true,{},nullptr,1,true);
        check(deferredMesh->indices().data()==fixedIndices&&deferred.statistics().textureSamples==0&&approx(deferredMesh->vertices()[16*33+16].position.y,9.5f),"Brush updates refresh heights while preserving fixed topology storage and deferring fallback uploads");graphics.DrawMesh(*deferredMesh,material,matrix,vp,"Shadow");check(glGetError()==GL_NO_ERROR,"Deferred terrain textures remain valid after brush edits and fallback drawing");
        std::cout<<"PASS: batched shadow depth, static buffer reuse and one-texel terrain updates"<<std::endl;
    }
    StandardScene scene(ShaderAssets::lighting(assets/"Shaders"),assets/"Scripts/Scene/Test/TerrainDemo/data/scene.json",false);scene.onEnter();
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(60);
    do{scene.update(0);std::this_thread::sleep_for(std::chrono::milliseconds(1));}while(scene.terrainStreamingStatistics().pending&&std::chrono::steady_clock::now()<deadline);
    auto settings=scene.renderSettings();settings.volumetricFog.enabled=false;settings.bloom.enabled=false;settings.lensFlare.enabled=false;settings.rayTracing=false;settings.skybox=false;scene.setRenderSettings(settings);
    struct Capture {std::vector<unsigned char> pixels;std::uint64_t triangles=0,draws=0,batches=0,instances=0,masks=0;};
    DrawCalls calls;
    const auto capture=[&](bool batch,bool wireframe){
        TerrainBatchRenderer::enabled=batch;auto options=scene.renderSettings();options.wireframe=wireframe;scene.setRenderSettings(options);
        for(int frame=0;frame<3;++frame){calls.beginFrame();ui.beginFrame();scene.render(0,640,360);ui.render();calls.endFrame();}
        Capture result;result.triangles=scene.triangleCount();
        for(const auto& event:calls.frame().events)if(event.stage==DrawCalls::Stage::Scene&&event.objectId&&event.pass==(wireframe?"Wireframe":"Lit")){++result.draws;if(event.mesh=="TerrainBatch"){++result.batches;result.instances+=event.instances;}}
        for(const auto& event:calls.frame().events)if(event.stage==DrawCalls::Stage::Outline&&(event.pass=="Mask"||event.pass=="selection"))++result.masks;
        result.pixels.resize(640*360*4);glFinish();gl::BindBuffer(0x88EB,0);glReadPixels(0,0,640,360,GL_RGBA,GL_UNSIGNED_BYTE,result.pixels.data());
        check(glGetError()==GL_NO_ERROR,"Batched terrain renders without OpenGL errors");return result;
    };
    const auto compare=[&](const char* label,bool wireframe){
        const auto original=capture(false,wireframe),batched=capture(true,wireframe);std::uint64_t difference=0,changed=0;int maximum=0;
        for(std::size_t i=0;i<original.pixels.size();++i){const int delta=std::abs(int(original.pixels[i])-int(batched.pixels[i]));difference+=delta;changed+=delta>0;maximum=std::max(maximum,delta);}
        const double mean=double(difference)/original.pixels.size();
        std::cout<<"TERRAIN_BATCH "<<label<<" original="<<original.draws<<" batched="<<batched.draws<<" instances="<<batched.instances<<" triangles="<<batched.triangles<<" original_masks="<<original.masks<<" batched_masks="<<batched.masks<<" mean_error="<<mean<<" changed="<<changed<<" max="<<maximum<<std::endl;
        check(original.triangles==batched.triangles,"Batching preserves terrain LOD triangle counts");
        check(original.draws>8&&batched.batches>0&&batched.draws<original.draws/4&&batched.instances==original.draws,"Terrain patches collapse into a small number of actual instanced draws");
        check(mean<.25,"Batched terrain preserves the reference rendered image");
        if(original.masks>8)check(batched.masks>0&&batched.masks<original.masks/4,"Selected terrain outlines share the batched geometry submission");
    };
    compare("static",false);scene.camera()->position+=glm::vec3(4,0,3);scene.camera()->yaw+=3;compare("camera",false);compare("wireframe",true);
    Object* root=nullptr;for(const auto& object:scene.objects())if(object->meshRenderer&&object->meshRenderer->terrainOwner==object->id())root=object.get();check(root,"Batch test root exists");
    TerrainBrush brush;brush.radius=12;brush.strength=6;const std::array<glm::vec3,1> points{{{0,0,-12}}};
    scene.brushTerrainWorld(root->id(),points,brush,1,false,[](Object&){});compare("brush",false);
    brush.tool=TerrainTool::Paint;brush.color={1,.1f,.1f};scene.brushTerrainWorld(root->id(),points,brush,1,false,[](Object&){});compare("paint",false);
    scene.selectObject(root);compare("selected",false);
    TerrainBatchRenderer::enabled=true;scene.releaseRenderSceneResources();scene.onExit();std::cout<<"PASS: terrain batch rendering, camera motion, wireframe and brush updates"<<std::endl;
}
static void terrainIdleBenchmark() {
    WindowConfig config;config.visible=false;config.width=1280;config.height=720;Window window(config);ImGuiSystem ui(window);
    const auto assets=std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"Assets";
    StandardScene scene(ShaderAssets::lighting(assets/"Shaders"),assets/"Scripts/Scene/Test/TerrainDemo/data/scene.json",false);scene.onEnter();
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(60);
    do{scene.update(0);std::this_thread::sleep_for(std::chrono::milliseconds(1));}while(scene.terrainStreamingStatistics().pending&&std::chrono::steady_clock::now()<deadline);
    Object* root=nullptr;for(const auto& object:scene.objects())if(object->meshRenderer&&object->meshRenderer->terrainOwner==object->id())root=object.get();check(root,"Idle benchmark terrain exists");
    const auto camera=*scene.camera();
    for(int mode=0;mode<4;++mode) {
        *scene.camera()=camera;scene.selectObject(mode==1?root:nullptr);std::vector<double> update,submit,wait,total;
        for(int frame=-12;frame<90;++frame) {
            if(mode==2)scene.camera()->yaw=camera.yaw+std::max(frame,0)*.15f;
            if(mode==3)scene.camera()->position=camera.position+glm::vec3(std::max(frame,0)*.1f,0,0);
            const auto start=std::chrono::steady_clock::now();scene.update(0);const auto updated=std::chrono::steady_clock::now();
            ui.beginFrame();scene.render(0,1280,720);ui.render();const auto submitted=std::chrono::steady_clock::now();glFinish();const auto finished=std::chrono::steady_clock::now();
            if(frame>=0){update.push_back(std::chrono::duration<double,std::milli>(updated-start).count());submit.push_back(std::chrono::duration<double,std::milli>(submitted-updated).count());wait.push_back(std::chrono::duration<double,std::milli>(finished-submitted).count());total.push_back(std::chrono::duration<double,std::milli>(finished-start).count());}
        }
        const auto median=[](auto values){std::sort(values.begin(),values.end());return values[values.size()/2];};
        std::cout<<"TERRAIN_FRAME mode="<<mode<<" total="<<median(total)<<" update="<<median(update)<<" submit="<<median(submit)<<" wait="<<median(wait)<<" triangles="<<scene.triangleCount()<<std::endl;
    }
    *scene.camera()=camera;scene.selectObject(nullptr);auto settings=scene.renderSettings();settings.volumetricFog.enabled=false;settings.bloom.enabled=false;settings.lensFlare.enabled=false;settings.rayTracing=false;scene.setRenderSettings(settings);
    for(int frame=0;frame<3;++frame){ui.beginFrame();scene.render(0,1280,720);ui.render();}
    std::vector<unsigned char> pixels(1280*720*4);glFinish();gl::BindBuffer(0x88EB,0);glReadPixels(0,0,1280,720,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());std::uint64_t hash=1469598103934665603ull;for(auto value:pixels){hash^=value;hash*=1099511628211ull;}
    std::cout<<"TERRAIN_FRAME image="<<hash<<" triangles="<<scene.triangleCount()<<std::endl;check(glGetError()==GL_NO_ERROR,"Camera benchmark renders without OpenGL errors");
    scene.releaseRenderSceneResources();scene.onExit();
}
static void terrainBrushFrameBenchmark(bool interaction=false,bool gpu=false) {
    WindowConfig config;config.visible=false;config.width=1280;config.height=720;Window window(config);ImGuiSystem ui(window);
    const auto assets=std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"Assets";
    StandardScene scene(ShaderAssets::lighting(assets/"Shaders"),assets/"Scripts/Scene/Test/TerrainDemo/data/scene.json",gpu);scene.onEnter();
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(60);
    do{scene.update(0);std::this_thread::sleep_for(std::chrono::milliseconds(1));}while(scene.terrainStreamingStatistics().pending&&std::chrono::steady_clock::now()<deadline);
    Object* root=nullptr;for(const auto& object:scene.objects())if(object->meshRenderer&&object->meshRenderer->terrainOwner==object->id())root=object.get();check(root,"Brush benchmark root exists");scene.selectObject(root);
    for(int mode=0;mode<(interaction?7:5);++mode) {
        EditorState::SceneData before;std::vector<double> edit,render,total,pick,ring;TerrainBrush brush;brush.radius=mode>=5?96:12;brush.strength=2;
        if(mode==2||mode==6)brush.tool=TerrainTool::Smooth;if(mode==3)brush.tool=TerrainTool::Paint;
        for(int frame=-3;frame<18;++frame) {
            const auto start=std::chrono::steady_clock::now();scene.update(1.f/60);ui.beginFrame();
            auto point=mode==4?glm::vec3(frame*.35f-3,0,0):glm::vec3(24+frame*.35f,0,-24);
            if(interaction){scene.sampleTerrainWorld(root->id(),{point.x,point.z},point.y);const auto ray=glm::normalize(point-scene.camera()->position);float distance=scene.camera()->farPlane;scene.raycastModel(scene.camera()->position,ray,distance);}
            const auto picked=std::chrono::steady_clock::now();
            if(mode&&frame>=0) {
                const std::array<glm::vec3,1> points{{point}};
                scene.brushTerrainWorld(root->id(),points,brush,1.f/60,false,[&](Object& object){if(!before.objects.contains(object.id())){auto snapshot=EditorHistory::captureInteraction(scene,object);before.objects.merge(snapshot.objects);}});
            }
            const auto brushed=std::chrono::steady_clock::now();
            if(interaction)for(float radius:{brush.radius,brush.radius*brush.hardness}) {
                glm::vec2 previous(0);bool valid=false;const auto vp=scene.camera()->projection(1280.f/720)*scene.camera()->view();
                for(int i=0;i<=96;++i){const float angle=float(i)*6.28318530718f/96;auto p=point+glm::vec3(std::cos(angle)*radius,0,std::sin(angle)*radius);glm::vec2 screen(0);const bool projected=scene.sampleTerrainWorld(root->id(),{p.x,p.z},p.y)&&TranslationGizmo::project(vp,p,{1280,720},screen);if(valid&&projected)ImGui::GetForegroundDrawList()->AddLine({previous.x,previous.y},{screen.x,screen.y},IM_COL32(60,195,255,240),2);previous=screen;valid=projected;}
            }
            const auto edited=std::chrono::steady_clock::now();scene.render(0,1280,720);ui.render();glFinish();const auto done=std::chrono::steady_clock::now();
            if(frame>=0){edit.push_back(std::chrono::duration<double,std::milli>(brushed-picked).count());pick.push_back(std::chrono::duration<double,std::milli>(picked-start).count());ring.push_back(std::chrono::duration<double,std::milli>(edited-brushed).count());render.push_back(std::chrono::duration<double,std::milli>(done-edited).count());total.push_back(std::chrono::duration<double,std::milli>(done-start).count());}
        }
        const auto median=[](auto values){std::sort(values.begin(),values.end());return values[values.size()/2];};
        std::cout<<"BRUSH_FRAME mode="<<mode<<" total="<<median(total)<<" pick_update="<<median(pick)<<" edit="<<median(edit)<<" ring="<<median(ring)<<" render="<<median(render)<<" max="<<*std::max_element(total.begin(),total.end())<<std::endl;
    }
    scene.releaseRenderSceneResources();scene.onExit();
}
static void cameraHistoryTests() {
    WindowConfig config;config.visible=false;config.width=320;config.height=240;Window window(config);
    ImGuiSystem ui(window);TerrainTestScene scene;
    auto& object=scene.createObject("Camera");object.camera=std::make_unique<SceneCamera>();
    auto& camera=*object.camera;EditorHistory history;
    const float originalSpeed=camera.moveSpeed;
    history.beginFrame(&scene);
    {
        EditorHistory::ObjectEdit objectEdit(&object);EditorHistory::ValueEdit valueEdit([]{});
        EditorHistory::touch();
        EditorHistory::setCameraValue(scene,object,"moveSpeed",&SceneCamera::moveSpeed,40.f);
    }
    history.endFrame();
    camera.position={12,34,56};camera.yaw=25;camera.pitch=15;
    check(history.undo()&&camera.moveSpeed==originalSpeed,"Undo restores only camera speed");
    check(camera.position==glm::vec3(12,34,56)&&camera.yaw==25&&camera.pitch==15,"Undo speed preserves subsequent navigation");
    camera.position={70,80,90};camera.yaw=35;
    check(history.redo()&&camera.moveSpeed==40,"Redo restores camera speed");
    check(camera.position==glm::vec3(70,80,90)&&camera.yaw==35,"Redo speed preserves subsequent navigation");
    const float originalFov=camera.fieldOfView;
    history.beginFrame(&scene);EditorHistory::setCameraValue(scene,object,"fieldOfView",&SceneCamera::fieldOfView,80.f);history.endFrame();
    camera.position={3,4,5};camera.pitch=22;
    check(history.undo()&&camera.fieldOfView==originalFov&&camera.position==glm::vec3(3,4,5)&&camera.pitch==22,"Undo FOV preserves navigation");
    history.beginFrame(&scene);EditorHistory::setCameraValue(scene,object,"position",&SceneCamera::position,glm::vec3(9,8,7));history.endFrame();
    camera.yaw=60;camera.moveSpeed=50;
    check(history.undo()&&camera.position==glm::vec3(3,4,5)&&camera.yaw==60&&camera.moveSpeed==50,"Explicit position edit remains undoable independently");
    check(history.redo()&&camera.position==glm::vec3(9,8,7),"Explicit position edit remains redoable");
    std::cout<<"PASS: camera parameter undo/redo preserves navigation\n";
}
static void terrainPreparedCollisionTests() {
    PhysicsWorld world(false);
    std::size_t compared=0;
    for(int n:{17,129,257,1025})for(bool clipped:{false,true})for(bool tiled:{false,true}) {
        TerrainData terrain(n);
        for(int z=0;z<n;++z)for(int x=0;x<n;++x)
            terrain.heights[terrain.index(x,z)]=std::sin(float(x)*.13f)*3.f+std::cos(float(z)*.09f)*7.f;
        if(clipped)terrain.visibleBounds={-.37f,-.21f,.43f,.32f};
        const float scale=clipped?17.f:.3f;
        auto future=std::async(std::launch::async,[&]{return HeightFieldCollision::prepare(terrain,scale,tiled);});
        const auto prepared=future.get();
        const int patch=tiled?128:n-1;std::size_t index=0;
        for(int x=0;x<n-1;x+=patch)for(int z=0;z<n-1;z+=patch) {
            const glm::ivec4 region{x,z,std::min(x+patch,n-1),std::min(z+patch,n-1)};
            HeightFieldCollision legacy(world.GetPhysics(),terrain,scale,region);
            HeightFieldCollision cooked(world.GetPhysics(),terrain,scale,region,prepared->encoding,prepared->patches.at(index++));
            check(legacy.offset()==cooked.offset()&&legacy.step()==cooked.step(),"Prepared collision preserves quantization");
            check(legacy.get()->getNbRows()==cooked.get()->getNbRows()&&legacy.get()->getNbColumns()==cooked.get()->getNbColumns(),"Prepared collision preserves dimensions");
            for(physx::PxU32 row=0;row<legacy.get()->getNbRows();++row)for(physx::PxU32 col=0;col<legacy.get()->getNbColumns();++col) {
                const auto a=legacy.get()->getSample(row,col),b=cooked.get()->getSample(row,col);
                check(a.height==b.height&&a.materialIndex0==b.materialIndex0&&a.materialIndex1==b.materialIndex1&&a.tessFlag()==b.tessFlag(),"Prepared collision preserves height, material and triangle diagonal");
                ++compared;
            }
        }
        check(index==prepared->patches.size(),"Prepared collision preserves patch count");
    }
    // Results prepared before an edit must fall back to the current terrain.
    TerrainData terrain(17);
    const auto stale=HeightFieldCollision::prepare(terrain,1,false);
    terrain.visibleBounds={-.25f,-.4f,.3f,.35f};
    CollisionLibrary library(world.GetPhysics());
    physics_detail::Owner<physx::PxRigidStatic> actor(world.GetPhysics().createRigidStatic(physx::PxTransform(physx::PxIdentity)));
    physics_detail::Owner<physx::PxMaterial> material(world.GetPhysics().createMaterial(.5f,.5f,.1f));
    library.AttachHeightField(*actor,{32,2,32},*material,terrain,false,stale.get());
    physx::PxShape* shape=nullptr;actor->getShapes(&shape,1);
    const auto& geometry=static_cast<const physx::PxHeightFieldGeometry&>(shape->getGeometry());
    check(approx(geometry.rowScale,32*(terrain.visibleBounds.z-terrain.visibleBounds.x)/16),"Stale prepared collision uses current bounds");
    check(approx(geometry.heightScale,HeightFieldCollision::quantization(terrain,2).y*2),"Stale prepared collision uses current scale");
    std::cout<<"PASS: asynchronous terrain cooking, "<<compared<<" exact samples and stale-result fallback\n";
}


static void terrainProgressiveLodTests() {
    WindowConfig config;config.visible=false;config.width=320;config.height=240;Window window(config);
    const nlohmann::json settings={{"type","rolling_hills"},{"seed",37},{"sample_spacing",1.25},{"layers",nlohmann::json::array({{{"wavelength",200},{"amplitude",5}}})}};
    auto generator=std::make_shared<TerrainGenerator>(settings);
    std::vector<TerrainWorldLod::Source> sources;
    for(int z=0;z<2;++z)for(int x=0;x<2;++x){auto data=generator->generate(x,z,1280,65);sources.push_back({x,z,std::uint64_t(z*2+x+1),true,data,data,0});}
    TerrainWorldLod world(1280,4,generator);world.sources(sources);
    world.beginFrame(true);world.prepare({1280,100000,1280});
    bool deferred=false,settled=false;std::size_t frames=0;
    for(;frames<120;++frames){
        world.beginFrame(true);world.prepare({1280,10,1280});
        const auto stats=world.statistics();
        check(stats.newRefinements<=4,"Progressive terrain caps optional splits per frame");
        deferred|=stats.deferredRefinements>0;
        std::uint64_t area=0;
        const auto& patches=world.patches();
        for(std::size_t i=0;i<patches.size();++i){
            const auto& a=patches[i];area+=std::uint64_t(a.span)*a.span;
            for(std::size_t j=0;j<i;++j){const auto& b=patches[j];
                check(a.x+a.span<=b.x||b.x+b.span<=a.x||a.z+a.span<=b.z||b.z+b.span<=a.z,"Progressive terrain has no overlapping replacements");
            }
        }
        check(area==std::uint64_t(2048)*2048,"Progressive terrain retains complete coverage while refinement is pending");
        check(globalSeamError(world)<.002f,"Progressive terrain preserves neighboring patch seams");
        const auto revision=world.patchRevision();
        world.prepare({1280,10,1280});
        check(world.patchRevision()==revision,"Repeated render passes do not spend a second refinement budget");
        if(!stats.deferredRefinements){settled=true;break;}
    }
    check(deferred&&settled,"Progressive terrain queues work and converges with a stationary camera");
    TerrainWorldLod reference(1280,4,generator);reference.sources(sources);reference.prepare({1280,10,1280});
    std::set<std::tuple<int,int,int>> expected,actual;
    for(const auto& patch:reference.patches())expected.emplace(patch.x,patch.z,patch.span);
    for(const auto& patch:world.patches())actual.emplace(patch.x,patch.z,patch.span);
    check(actual==expected,"Stationary progressive terrain reaches the full requested detail, not just an empty work counter");
    for(int i=0;i<40;++i){
        world.beginFrame(true);world.prepare({float(i*60),10,1280});
        check(world.statistics().newRefinements<=4,"Moving terrain preserves its optional split budget");
        check(globalSeamError(world)<.002f,"Moving progressive terrain remains seamless");
    }
    world.beginFrame(false);world.prepare({1280,10,1280});
    check(globalSeamError(world)<.002f,"Disabling progressive updates preserves seams");
    std::cout<<"PASS: progressive terrain budget, complete coverage, atomic replacement, seams and convergence in "<<frames+1<<" frames\n";
}


int main(int argc,char** argv) {
    try{if(argc<2||argc>3)throw std::runtime_error("Expected test output directory and optional --gpu");terrainTestsGpu=argc==3&&std::string_view(argv[2])=="--gpu";const std::filesystem::path directory=argv[1];std::filesystem::create_directories(directory);
        if(argc==3&&std::string_view(argv[2])=="--progressive-lod"){terrainProgressiveLodTests();return 0;}
        if(argc==3&&std::string_view(argv[2])=="--prepared-collision"){terrainPreparedCollisionTests();return 0;}
        if(argc==3&&std::string_view(argv[2])=="--local-heightfield"){heightfieldTests();localHeightfieldTests();return 0;}
        if(argc==3&&std::string_view(argv[2])=="--camera-history"){cameraHistoryTests();return 0;}
        if(argc==3&&std::string_view(argv[2])=="--imported-terrain"){importedTerrainTests(directory);return 0;}
        if(argc==3&&std::string_view(argv[2])=="--world-lod-preview"){worldLodPreview(directory);return 0;}
        if(argc==3&&std::string_view(argv[2])=="--gpu-scenes"){standardSceneGpuTests();return 0;}
        if(argc==3&&std::string_view(argv[2])=="--terrain-benchmark"){terrainBenchmark(false,directory);return 0;}
        if(argc==3&&std::string_view(argv[2])=="--huge-benchmark"){terrainBenchmark(true,directory);return 0;}
        if(argc==3&&std::string_view(argv[2])=="--resize-benchmark"){terrainResizeBenchmark();return 0;}
        if(argc==3&&std::string_view(argv[2])=="--resize-frame-benchmark"){terrainResizeFrameBenchmark();return 0;}
        if(argc==3&&std::string_view(argv[2])=="--resize-gpu-benchmark"){terrainResizeFrameBenchmark(true);return 0;}
        if(argc==3&&std::string_view(argv[2])=="--resize-huge-gpu-benchmark"){terrainResizeFrameBenchmark(true,64000);return 0;}
        if(argc==3&&std::string_view(argv[2])=="--brush-frame-benchmark"){terrainBrushFrameBenchmark();return 0;}
        if(argc==3&&std::string_view(argv[2])=="--brush-ui-benchmark"){terrainBrushFrameBenchmark(true);return 0;}
        if(argc==3&&std::string_view(argv[2])=="--brush-gpu-benchmark"){terrainBrushFrameBenchmark(true,true);return 0;}
        if(argc==3&&std::string_view(argv[2])=="--terrain-idle-benchmark"){terrainIdleBenchmark();return 0;}
        if(argc==3&&std::string_view(argv[2])=="--terrain-batch-tests"){terrainBatchSceneTests();return 0;}
        if(argc==3&&std::string_view(argv[2])=="--terrain-collision-patches"){terrainGpuPatchTests();return 0;}
        dataTests();std::cout<<"PASS: brush, interpolation, resampling and winding\n";
        integrationTests(directory);std::cout<<"PASS: mesh picking, physics, undo/redo and Lua terrain API\n";return 0;
    }catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}
}
