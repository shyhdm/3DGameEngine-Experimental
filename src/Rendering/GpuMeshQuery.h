#pragma once
#include "Rendering/GpuCompute.h"
#include <glm/gtc/type_ptr.hpp>
namespace engine {
// Read back one closest-hit record instead of a complete deforming mesh.
class GpuMeshQuery final {
public:
    ~GpuMeshQuery(){if(results_)gl::DeleteBuffers(1,&results_);}
    bool raycast(GLuint positions,GLuint indices,uint32_t count,const glm::mat4& model,glm::vec3 origin,glm::vec3 direction,float& distance,glm::vec3& normal){
        if(!count)return false;GpuCompute::State restore;
        if(!shader_.program())shader_.source(R"(#version 430
layout(local_size_x=256) in;
layout(std430,binding=0) readonly buffer Positions {vec4 positions[];};
layout(std430,binding=1) readonly buffer Indices {uint indices[];};
layout(std430,binding=2) buffer Results {vec4 results[];};
uniform uvec4 gpuConfig;uniform mat4 model;uniform vec4 origin,ray;
shared vec4 hits[256];
void main(){uint lane=gl_LocalInvocationID.x,i=gl_GlobalInvocationID.x;vec4 hit=vec4(origin.w,0,0,0);
 if(gpuConfig.y==0&&i<gpuConfig.x){uint j=i*3;vec3 a=(model*vec4(positions[indices[j]].xyz,1)).xyz,b=(model*vec4(positions[indices[j+1]].xyz,1)).xyz,c=(model*vec4(positions[indices[j+2]].xyz,1)).xyz;
  vec3 e1=b-a,e2=c-a,p=cross(ray.xyz,e2);float det=dot(e1,p);
  if(abs(det)>=1e-8){vec3 t=origin.xyz-a;float u=dot(t,p)/det;vec3 q=cross(t,e1);float v=dot(ray.xyz,q)/det,d=dot(e2,q)/det;
   if(u>=0&&u<=1&&v>=0&&u+v<=1&&d>0&&d<origin.w){vec3 n=normalize(cross(e1,e2));if(dot(n,ray.xyz)>0)n=-n;hit=vec4(d,n);}}}
 if(gpuConfig.y!=0)for(uint j=lane;j<gpuConfig.x;j+=256)if(results[j].x<hit.x)hit=results[j];
 hits[lane]=hit;barrier();for(uint step=128;step>0;step/=2){if(lane<step&&hits[lane+step].x<hits[lane].x)hits[lane]=hits[lane+step];barrier();}
 if(lane==0)results[gl_WorkGroupID.x]=hits[0];
})");
        const uint32_t groups=(count+255)/256;const auto bytes=std::size_t(groups)*sizeof(glm::vec4);
        if(!results_)gl::GenBuffers(1,&results_);if(bytes>capacity_){gl::BindBuffer(0x90D2,results_);gl::BufferData(0x90D2,std::ptrdiff_t(bytes),nullptr,0x88E8);capacity_=bytes;}
        shader_.use();gl::UniformMatrix4fv(gl::GetUniformLocation(shader_.program(),"model"),1,GL_FALSE,glm::value_ptr(model));glm::vec4 start(origin,distance),ray(direction,0);gl::Uniform4fv(gl::GetUniformLocation(shader_.program(),"origin"),1,&start.x);gl::Uniform4fv(gl::GetUniformLocation(shader_.program(),"ray"),1,&ray.x);
        GpuCompute::bind(0,positions);GpuCompute::bind(1,indices);GpuCompute::bind(2,results_);shader_.config({count,0,0,0});GpuCompute::dispatch(groups);GpuCompute::barrier();
        if(groups>1){shader_.config({groups,1,0,0});GpuCompute::dispatch(1);GpuCompute::barrier();}
        glm::vec4 result;gl::BindBuffer(0x90D2,results_);GpuCompute::load<void(APIENTRY*)(GLenum,std::ptrdiff_t,std::ptrdiff_t,void*)>("glGetBufferSubData")(0x90D2,0,sizeof(result),&result);
        if(!(result.x<distance))return false;distance=result.x;normal=glm::vec3(result.y,result.z,result.w);return true;
    }
private:GpuCompute shader_;GLuint results_=0;std::size_t capacity_=0;
};
}
