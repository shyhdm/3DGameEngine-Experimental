#version 450
layout(local_size_x=256) in;
layout(std430,binding=0) readonly buffer Triangles {vec4 triangles[];};
layout(std430,binding=1) readonly buffer Instances {vec4 instances[];};
layout(std430,binding=2) buffer TextureData {uvec4 texels[];};
layout(std430,binding=3) buffer Scratch {vec4 scratch[];};
#ifdef VULKAN
layout(push_constant) uniform Config {uvec4 gpuConfig;};
#else
uniform uvec4 gpuConfig;
#endif
shared vec4 partial[256];
void main(){uint offset=gpuConfig.x,count=gpuConfig.y,phase=gpuConfig.z,lane=gl_LocalInvocationID.x,id=gl_GlobalInvocationID.x,blocks=(count+255)/256;
 if(phase==1){if(id!=0)return;vec4 total=vec4(0);for(uint i=0;i<blocks;++i){vec4 block=scratch[i];scratch[i]=vec4(total.w,0,0,0);total+=block;}vec3 center=total.w>0?total.xyz/total.w:vec3(0);scratch[blocks]=vec4(center,total.w);texels[offset-1]=floatBitsToUint(scratch[blocks]);return;}
 if(phase==2){if(id>=count)return;vec4 row=uintBitsToFloat(texels[offset+id]);float total=scratch[blocks].w;row.z=total>0?clamp((scratch[gl_WorkGroupID.x].x+row.z)/total,0,1):0;row.w=total>0?row.w/total:0;if(id+1==count&&total>0)row.z=1;texels[offset+id]=floatBitsToUint(row);return;}
 vec4 value=vec4(0);float weight=0;vec4 row=vec4(0);
 if(id<count){row=uintBitsToFloat(texels[offset+id]);uint t=uint(row.x)*16,i=uint(row.y)*10;mat4 model=mat4(instances[i+5],instances[i+6],instances[i+7],instances[i+8]);vec3 a=(model*vec4(triangles[t].xyz,1)).xyz,b=(model*vec4(triangles[t+1].xyz,1)).xyz,c=(model*vec4(triangles[t+2].xyz,1)).xyz;
  vec3 emission=uintBitsToFloat(texels[uint(triangles[t+9].w)+11]).xyz;weight=max(dot(emission,vec3(.2126,.7152,.0722)),0)*.5*length(cross(b-a,c-a));if(isnan(weight)||isinf(weight)||weight<=1e-12)weight=0;value=vec4((a+b+c)/3*weight,weight);}
 partial[lane]=value;barrier();for(uint step=1;step<256;step*=2){vec4 previous=lane>=step?partial[lane-step]:vec4(0);barrier();partial[lane]+=previous;barrier();}
 // Parallel sum rounding can make equal zero-weight prefixes differ by an ulp.
 for(uint step=1;step<256;step*=2){float previous=lane>=step?partial[lane-step].w:0;barrier();partial[lane].w=max(partial[lane].w,previous);barrier();}
 if(id<count){row.z=partial[lane].w;row.w=weight;texels[offset+id]=floatBitsToUint(row);}if(lane==255)scratch[gl_WorkGroupID.x]=partial[255];
}
