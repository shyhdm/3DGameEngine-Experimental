#include "Physics/PhysicsWorld/PhysicsWorld.h"
#include <extensions/PxDeformableVolumeExt.h>
#include <extensions/PxCudaHelpersExt.h>
#include <iostream>
using namespace engine;using namespace physx;
struct Soft {
 std::shared_ptr<physics_detail::Context> ctx=physics_detail::Context::Shared();PxCudaContextManager* cuda=ctx->gpuContext();
 physics_detail::Owner<PxDeformableVolumeMesh> mesh;physics_detail::Owner<PxDeformableVolume> actor;PxDeformableVolumeMaterial* material=nullptr;PxVec4 *sim=nullptr,*vel=nullptr,*coll=nullptr,*rest=nullptr;
 Soft(PhysicsWorld& world,float y){SoftMeshLibrary library(world.GetPhysics());mesh.reset(library.CreateInstance(ModelType::Box,4,1));material=ctx->acquireSoftMaterial();actor.reset(world.GetPhysics().createDeformableVolume(*cuda));physics_detail::Owner<PxShape> shape(world.GetPhysics().createShape(PxTetrahedronMeshGeometry(mesh->getCollisionMesh()),&material,1,true));if(!actor->attachShape(*shape)||!actor->attachSimulationMesh(*mesh->getSimulationMesh(),*mesh->getDeformableVolumeAuxData()))throw std::runtime_error("attach");PxDeformableVolumeExt::allocateAndInitializeHostMirror(*actor,cuda,sim,vel,coll,rest);PxDeformableVolumeExt::transform(*actor,PxTransform(PxVec3(0,y,0)),1,sim,vel,coll,rest);PxDeformableVolumeExt::setMass(*actor,10,50,sim);for(unsigned i=0;i<actor->getSimulationMesh()->getNbVertices();++i)vel[i]=PxVec4(0,0,0,0);PxDeformableVolumeExt::copyToDevice(*actor,PxDeformableVolumeDataFlag::eALL,sim,vel,coll,rest);actor->setSolverIterationCounts(8);actor->setDeformableBodyFlag(PxDeformableBodyFlag::eENABLE_SPECULATIVE_CCD,true);world.GetScene().addActor(*actor);}
 float y(){PxScopedCudaLock lock(*cuda);cuda->getCudaContext()->memcpyDtoH(sim,reinterpret_cast<CUdeviceptr>(actor->getSimPositionInvMassBufferD()),actor->getSimulationMesh()->getNbVertices()*sizeof(PxVec4));float sum=0;for(unsigned i=0;i<actor->getSimulationMesh()->getNbVertices();++i)sum+=sim[i].y;return sum/actor->getSimulationMesh()->getNbVertices();}
 ~Soft(){actor.reset();for(auto* p:{sim,vel,coll,rest})if(p)PX_EXT_PINNED_MEMORY_FREE(*cuda,p);ctx->returnSoftMaterial(material);}
};
static void check(bool v,const char* message){if(!v)throw std::runtime_error(message);}
#include "SoftReboundTest.h"
int main(int argc,char** argv)try{
 if(argc==2&&std::string_view(argv[1])=="--rebound"){testSoftRebound();return 0;}
 // Rigid terrain retains its CPU contact path; deformable contacts must stay on GPU.
 PxPairFlags flags;const PxFilterData terrainTag(0,0,0,HeightFieldCollision::filterTag);
 physics_detail::Filter(PxFilterObjectAttributes(PxFilterObjectType::eDEFORMABLE_VOLUME),{},PxFilterObjectAttributes(PxFilterObjectType::eRIGID_STATIC),terrainTag,flags,nullptr,0);check(!flags.isSet(PxPairFlag::eMODIFY_CONTACTS),"Soft terrain pair routed to CPU");
 physics_detail::Filter(PxFilterObjectAttributes(PxFilterObjectType::eRIGID_DYNAMIC),{},PxFilterObjectAttributes(PxFilterObjectType::eRIGID_STATIC),terrainTag,flags,nullptr,0);check(flags.isSet(PxPairFlag::eMODIFY_CONTACTS)&&flags.isSet(PxPairFlag::eDETECT_CCD_CONTACT),"Rigid terrain path changed");
 for(int kind=0;kind<8;++kind){PhysicsWorld world(true);CollisionLibrary collisions(world.GetPhysics());physics_detail::Owner<PxMaterial> mat(world.GetPhysics().createMaterial(.5f,.5f,0));float elevation=kind==5?1300.f:0.f;physics_detail::Owner<PxRigidStatic> floor(world.GetPhysics().createRigidStatic(PxTransform(PxVec3(0,elevation,0))));TerrainData terrain(kind==0?17:129);
 const bool cropped=kind==4||kind>=6;if(cropped)terrain.visibleBounds={-.37f,-.21f,.43f,.32f};
 collisions.AttachHeightField(*floor,{40,1,40},*mat,terrain,true);world.GetScene().addActor(*floor);
 // Raycasts check the actual clipped edge positions, not a stretched interior grid.
 if(cropped){for(float x:{terrain.visibleBounds.x*40+.001f,terrain.visibleBounds.z*40-.001f}){PxRaycastBuffer hit;check(world.GetScene().raycast(PxVec3(x,elevation+10,0),PxVec3(0,-1,0),20,hit)&&std::abs(hit.block.position.y-elevation-.5f)<.002f,"Clipped heightfield changed edge surface");}PxRaycastBuffer outside;check(!world.GetScene().raycast(PxVec3(terrain.visibleBounds.z*40+.01f,elevation+10,0),PxVec3(0,-1,0),20,outside),"Collision extends beyond clipped edge");}
 Soft body(world,elevation+4);float speed=(kind==2||kind==7)?100.f:kind==3?0.f:20.f;for(unsigned i=0;i<body.actor->getSimulationMesh()->getNbVertices();++i)body.vel[i]=PxVec4(0,-speed,0,0);PxDeformableVolumeExt::copyToDevice(*body.actor,PxDeformableVolumeDataFlag::eSIM_VELOCITY,body.sim,body.vel,body.coll,body.rest);float minY=1e10;
 for(int f=0;f<360;++f){world.Update(1.f/60);minY=std::min(minY,body.y()-elevation);}const float finalY=body.y()-elevation;std::cout<<"case="<<kind<<" cropped="<<cropped<<" speed="<<speed<<" finalY="<<finalY<<" minY="<<minY<<std::endl;check(std::isfinite(finalY)&&finalY>.65f&&finalY<1.4f&&minY>-.5f,"Soft projectile passed through terrain or failed to settle");
 }
 std::cout<<"PASS GPU FEM terrain contacts: low/dense grids, clipped borders, 1300m elevation, drop and 20/100m/s impacts; six simulated seconds per case, no graphics/window.\n";
}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
