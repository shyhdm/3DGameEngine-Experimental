#pragma once
#include "Rendering/RayTracing/RayMotionHistory.h"
#include "Rendering/ShaderAssets.h"
#include "Rendering/MaterialLibrary.h"
#include <iostream>
// Call with a current GL context. Uses the actual raster RayInputs program.
inline void testRayMotionGpu(const std::filesystem::path& assets){
    using namespace engine;
    auto check=[](bool ok,const char* why){if(!ok)throw std::runtime_error(why);};
    std::array<Vertex,3> vertices{};vertices[0].position={-1,-1,0};vertices[1].position={1,-1,0};vertices[2].position={0,1,0};
    for(auto& vertex:vertices){vertex.normal={0,0,1};vertex.weights={1,0,0,0};}
    Mesh mesh(vertices);Object object;MaterialSettings settings;settings.unlit=true;
    SceneMeshDraw draw;draw.object=&object;draw.mesh=&mesh;draw.settings=&settings;
    std::array<glm::mat4,1> joints{glm::mat4(1)};mesh.setJointPalette(joints,1);
    RayMotionHistory motion;std::span<SceneMeshDraw> draws(&draw,1);motion.prepare(draws);check(motion.records()[9].x==0,"New bone surface reused history");motion.commit();
    joints[0][3].x=.2f;mesh.setJointPalette(joints,2);motion.prepare(draws);
    check(motion.count()==2&&motion.records().size()==14&&motion.records()[9].x==1&&motion.records()[9].w==10,"Previous bone palette was not retained");
    GLuint framebuffer=0,textures[4]{};gl::GenFramebuffers(1,&framebuffer);glGenTextures(4,textures);gl::BindFramebuffer(gl::Framebuffer,framebuffer);
    const GLenum targets[]={0x8CE0,0x8CE1,0x8CE2,0x8CE3};
    for(int i=0;i<4;++i){glBindTexture(GL_TEXTURE_2D,textures[i]);glTexImage2D(GL_TEXTURE_2D,0,0x8814,32,32,0,GL_RGBA,GL_FLOAT,nullptr);gl::FramebufferTexture2D(gl::Framebuffer,targets[i],GL_TEXTURE_2D,textures[i],0);}
    gl::DrawBuffers(4,targets);check(gl::CheckFramebufferStatus(gl::Framebuffer)==gl::FramebufferComplete,"Motion test framebuffer incomplete");
    Shader shader(ShaderAssets::lighting(assets/"Shaders"),{"RayInputs"});Material material(shader);MaterialTextures maps;maps.apply(material,settings,{1,1,1},true);material.set("raySurfaceId",float(draw.raySurfaceId));material.set("rayMotionLookup",9);
    gl::ActiveTexture(gl::Texture0+9);glBindTexture(0x8C2A,motion.texture());gl::BindSampler(9,0);glViewport(0,0,32,32);glDisable(GL_DEPTH_TEST);glDisable(GL_CULL_FACE);glDisable(GL_BLEND);glDisable(GL_SCISSOR_TEST);glClearColor(0,0,0,0);glClear(GL_COLOR_BUFFER_BIT);
    Graphics graphics;graphics.DrawMesh(mesh,material,glm::mat4(1),glm::mat4(1),"RayInputs");
    glm::vec4 current,previous;glReadBuffer(targets[1]);glReadPixels(16,14,1,1,GL_RGBA,GL_FLOAT,&current);glReadBuffer(targets[3]);glReadPixels(16,14,1,1,GL_RGBA,GL_FLOAT,&previous);
    check(current.w==1&&previous.w>.99f&&std::abs((current.x-previous.x)-.2f)<1e-4f&&std::abs(current.y-previous.y)<1e-4f,"Raster previous bone position is incorrect");
    // A failed/unsubmitted prepare must not replace the committed pose.
    joints[0][3].x=.6f;mesh.setJointPalette(joints,3);motion.prepare(draws);check(motion.records()[13].x==0,"Uncommitted bone pose advanced history");
    motion.commit();settings.unlit=false;motion.prepare(draws);check(motion.records()[9].x==0,"Material change retained bone history");
    check(glGetError()==GL_NO_ERROR,"Motion guide generated GL error");gl::BindFramebuffer(gl::Framebuffer,0);glDeleteTextures(4,textures);gl::DeleteFramebuffers(1,&framebuffer);
    std::cout<<"PASS: previous bone pose, actual raster motion, committed submission history and material rejection\n";
}
