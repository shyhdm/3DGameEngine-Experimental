#pragma once
#include "Physics/SoftBody/SoftMaterialPreset.h"
#include <fstream>

// Uses the GPU cube fixture in SoftTerrainCollisionTest.h without a graphics context.
static void testSoftRebound(){
    PhysicsWorld world(true);
    check(world.UsesGpu(),"GPU PhysX required");
    world.GetScene().setGravity(PxVec3(0));
    std::ofstream csv("rebound.csv");
    csv<<"preset,trial,step,height_ratio,sleeping\n";
    int id=0;
    for(const auto& preset:softMaterialPresets){
        ++id;
        check(findSoftMaterial(preset.stiffness,preset.poisson,preset.damping)==&preset,"preset lookup");
        check(!findSoftMaterial(preset.stiffness+.001f,preset.poisson,preset.damping),"custom lookup");
        for(int trial=1;trial<=3;++trial){
            Soft cube(world,0);
            cube.material->setYoungsModulus(preset.stiffness*100000.f);
            cube.material->setPoissons(preset.poisson);
            cube.material->setElasticityDamping(preset.damping);
            cube.actor->setLinearDamping(0);
            cube.actor->setDeformableBodyFlag(PxDeformableBodyFlag::eDISABLE_SELF_COLLISION,true);
            cube.actor->setMaxLinearVelocity(20.f);
            cube.actor->setMaxDepenetrationVelocity(10.f);
            const auto n=cube.actor->getSimulationMesh()->getNbVertices();
            std::vector<unsigned> top,bottom;
            float lo=cube.sim[0].y,hi=lo;
            for(unsigned i=0;i<n;++i){lo=std::min(lo,cube.sim[i].y);hi=std::max(hi,cube.sim[i].y);}
            for(unsigned i=0;i<n;++i){
                if(cube.sim[i].y==lo)bottom.push_back(i);
                if(cube.sim[i].y==hi)top.push_back(i);
                cube.sim[i].y*=.70f;
            }
            PxDeformableVolumeExt::copyToDevice(*cube.actor,PxDeformableVolumeDataFlag::eALL,cube.sim,cube.vel,cube.coll,cube.rest);
            const auto mean=[&](const auto& nodes){double y=0;for(auto i:nodes)y+=cube.sim[i].y;return y/nodes.size();};
            for(int step=0;step<=240;++step){
                if(step)world.Update(1.f/60);
                PxScopedCudaLock lock(*cube.cuda);
                check(!cube.cuda->getCudaContext()->memcpyDtoH(cube.sim,reinterpret_cast<CUdeviceptr>(cube.actor->getSimPositionInvMassBufferD()),n*sizeof(PxVec4)),"readback");
                const auto h=(mean(top)-mean(bottom))/(hi-lo);
                check(std::isfinite(h)&&h>0&&h<2,"unstable cube");
                if(!step)check(std::abs(h-.70)<.0001,"compression");
                csv<<id<<','<<trial<<','<<step<<','<<h<<','<<cube.actor->isSleeping()<<'\n';
            }
        }
    }
    check(bool(csv),"write rebound.csv");
    std::cout<<"PASS: 4 presets x 3 GPU trials, 240 steps each.\n";
}
