from pathlib import Path
import subprocess
import tempfile
import shutil
repo=Path(__file__).resolve().parents[2]
code=r'''
#include "Physics/PhysicsWorld/PhysicsWorld.h"
#include <iostream>
using namespace engine;
int main()try{
 for(int scene=0;scene<64;++scene){std::cout<<"GPU scene "<<scene<<" create"<<std::endl;
  PhysicsWorld world(true);auto& physics=world.GetPhysics();physics_detail::Owner<physx::PxMaterial> material(physics.createMaterial(.5f,.5f,.1f));physics_detail::Owner<physx::PxRigidStatic> floor(physics.createRigidStatic(physx::PxTransform(physx::PxVec3(0,-1,0))));auto* shape=physics.createShape(physx::PxBoxGeometry(20,.5f,20),*material);floor->attachShape(*shape);shape->release();world.GetScene().addActor(*floor);std::vector<physics_detail::Owner<physx::PxRigidDynamic>> bodies;
  for(int i=0;i<8;++i){bodies.emplace_back(physics.createRigidDynamic(physx::PxTransform(physx::PxVec3(float(i),3,0))));shape=physics.createShape(physx::PxBoxGeometry(.25f,.25f,.25f),*material);bodies.back()->attachShape(*shape);shape->release();bodies.back()->setMass(1);bodies.back()->setMassSpaceInertiaTensor(physx::PxVec3(.1f));world.GetScene().addActor(*bodies.back());}
  for(int frame=0;frame<4;++frame)world.Update(1.f/60);for(const auto& body:bodies){float y=body->getGlobalPose().p.y;if(!std::isfinite(y)||y>=3)throw std::runtime_error("GPU simulation did not advance after scene switch");}std::cout<<"GPU scene "<<scene<<" release"<<std::endl;
 }
 std::cout<<"GPU PhysX: 64 scene creation/simulation/destruction cycles; PASS\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
'''
vcpkg=repo/'out/build/windows-release/vcpkg_installed/x64-windows-static';cache=repo/'out/build/windows-release/CMakeCache.txt'
paths=dict(line.split('=',1) for line in cache.read_text(encoding='utf8').splitlines() if ':PATH=' in line)
physx=Path(paths.get('PHYSX_ROOT:PATH',cache.parent/'_deps/px510/physx'))
lib=Path(paths.get('PHYSX_BINARY_DIR:PATH',physx/'bin/win.x86_64.vc143.md/release'))
with tempfile.TemporaryDirectory(prefix='PhysX-') as directory:
    out=Path(directory)
    (out/'physics.h').write_text(code,encoding='utf-8')
    subprocess.run(['cl','/TP','/nologo','/std:c++20','/EHsc','/O2','/DNDEBUG','/MT','/utf-8',out/'physics.h','/I'+str(repo/'src'),'/I'+str(vcpkg/'include'),'/I'+str(physx/'include'),'/Fo'+str(out/'physics.obj'),'/Fe'+str(out/'physics.exe'),'/link',cache.parent/'engine_physx_drag.lib','/LIBPATH:'+str(lib),'PhysX_64.lib','PhysXCommon_64.lib','PhysXFoundation_64.lib','PhysXCooking_64.lib'],check=True)
    for name in ['PhysX','PhysXCommon','PhysXFoundation','PhysXCooking','PhysXGpu']:
        shutil.copy2(lib/(name+'_64.dll'),out/(name+'_64.dll'))
    result=subprocess.run([out/'physics.exe'],capture_output=True,text=True,encoding='utf-8',errors='replace');print(result.stdout,flush=True);print(result.stderr,flush=True);result.check_returncode();assert 'PhysX [32]' not in result.stderr,'GPU physics reported internal errors'
