#include "Editor/SceneArchiveCodec.h"
#include <iostream>
using namespace engine;
static void require(bool v,const char* m){if(!v)throw std::runtime_error(m);}
static void checkNear(float a,float b,const char* m){require(std::abs(a-b)<1e-4f,m);}
static void check(Object& object,glm::vec3 scale){
 auto t=object.transform();t.scale=scale;object.setTransform(t);
 const auto& model=*object.meshRenderer->importedModel;
 glm::vec2 uvLo(1e9f),uvHi(-1e9f);
 for(auto& v:model.parts[0].mesh->vertices){uvLo=glm::min(uvLo,v.texCoord);uvHi=glm::max(uvHi,v.texCoord);}
 checkNear((uvHi-uvLo).x,1.5f*scale.x,"Length must increase UV repeat");checkNear((uvHi-uvLo).y,scale.z,"Width must increase UV repeat");
 for(int i=1;i<3;++i){float lo=1e9f,hi=-1e9f;for(auto& v:model.parts[i].mesh->vertices){lo=std::min(lo,v.position.z*scale.z);hi=std::max(hi,v.position.z*scale.z);}
  checkNear(hi-lo,.12f,"Border world width changed");checkNear((hi+lo)*.5f,(i==1?-4.f:4.f)*scale.z,"Border did not follow road edge");}
 const auto* actor=object.body->GetActor();require(actor->getNbShapes()==1,"Road must have one collider");physx::PxShape* shape=nullptr;actor->getShapes(&shape,1);
 require(shape->getGeometry().getType()==physx::PxGeometryType::eBOX,"Must be native PhysX box");
 const auto& box=static_cast<const physx::PxBoxGeometry&>(shape->getGeometry());checkNear(box.halfExtents.x,6*scale.x,"Box length");checkNear(box.halfExtents.y,.03f*scale.y,"Box slab thickness");checkNear(box.halfExtents.z,4*scale.z,"Borders included in collider");checkNear(shape->getLocalPose().p.y,-.03f*scale.y,"Collider center");
 require(model.vertices.size()==72&&model.nodes[0].mesh->vertices.size()==72,"Aggregate geometry differs from parts");
}
class RoadScene final:public Scene{public:PhysicsWorld& world;explicit RoadScene(PhysicsWorld& w):world(w){}void render(float,int,int)override{}PhysicsWorld* editorPhysicsWorld()noexcept override{return &world;}};
int main(int argc,char** argv)try{
 require(argc==2,"Expected asset path");PhysicsWorld world(false);Prefab p;p.name="Road";p.modelName="Models/SpongeBobRoad/SpongeBobRoad.glb";p.model=ModelType::Imported;p.isStatic=true;p.imported=std::make_shared<ModelData>(GlbImporter::Load(argv[1]));p.initializeParameters();
 auto a=p.instantiate(world,{},glm::vec3(1));auto b=p.instantiate(world,{},glm::vec3(1));
 for(auto scale:{glm::vec3(1),glm::vec3(3,1,1),glm::vec3(1,1,2),glm::vec3(.5f,2,.5f),glm::vec3(2,1,3),glm::vec3(1)})check(a,scale);
 require(b.meshRenderer->importedModel->parts[1].mesh==b.meshRenderer->roadDerived->parts[1].mesh,"Second instance changed");
 checkNear(p.imported->parts[0].mesh->vertices[2].texCoord.x,1.5f,"Shared source mutated");
 check(a,{2,1,3});auto saved=*a.meshRenderer;
 check(a,{4,1,5});a.meshRenderer=std::make_unique<MeshRenderer>(saved);check(a,{2,1,3});
 SceneArchiveCodec writer;auto json=writer.encode(*a.meshRenderer);
 SceneArchiveCodec reader;auto restored=reader.decode<MeshRenderer>(json);
 require(!restored.roadSource,"Derived mesh cache persisted");checkNear(restored.importedModel->parts[0].mesh->vertices[2].texCoord.x,1.5f,"Archive must store original UVs");
 a.meshRenderer=std::make_unique<MeshRenderer>(std::move(restored));check(a,{2,1,3});check(a,{1,1,1});
 RoadScene scene(world);auto& placed=scene.addObject(std::make_unique<Object>(p.instantiate(world,{},glm::vec3(1))));check(placed,{2,1,3});
 auto state=EditorState::object(placed,0,false);SceneArchiveCodec stateWriter;auto document=stateWriter.encode(state);SceneArchiveCodec stateReader;auto decoded=stateReader.decode<EditorState::ObjectData>(document);
 EditorState::restoreObject(scene,placed.id(),decoded);auto* loaded=scene.findObject(decoded.id);require(bool(loaded),"Saved road missing");
 checkNear(loaded->meshRenderer->importedModel->parts[0].mesh->vertices[2].texCoord.x,3.f,"Scene restore must rebuild scaled UVs before first draw");check(*loaded,{2,1,3});check(*loaded,{1,1,1});
 Prefab ordinary;ordinary.model=ModelType::Box;ordinary.modelName="Box";ordinary.initializeParameters();auto c=ordinary.instantiate(world,{},glm::vec3(2));require(!c.meshRenderer->roadSource,"Ordinary prefab affected");
 std::cout<<"PASS: native slab-only box collider, independent X/Z UV repeats, fixed border width, repeated resize, per-instance isolation, snapshot restore, archive round trip, ordinary prefab unchanged; no engine window.\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
