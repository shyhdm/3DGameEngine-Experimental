const uint worldSlots=65536u;
uint worldHash(vec3 position,vec3 normal){
    uvec3 p=uvec3(ivec3(floor(position*8.0))),n=uvec3(ivec3(round(normal*8.0)));
    return (p.x*73856093u^p.y*19349663u^p.z*83492791u^n.x*2654435761u^n.y*1597334677u^n.z*3812015801u)&(worldSlots-1u);
}
#if defined(HARDWARE_RAY_QUERY)
layout(local_size_x=8,local_size_y=8) in;
layout(rgba32f,set=0,binding=3) readonly uniform image2DArray surfaces;
layout(std430,set=0,binding=4) readonly buffer TextureData {uvec4 textureData[];};
struct WorldEntry {vec4 position,normal,radiance;uvec4 metadata;vec4 dependencyLow,dependencyHigh;};
layout(std430,set=0,binding=5) buffer WorldCache {WorldEntry worldEntries[];};
layout(std140,set=0,binding=6) uniform Parameters {
 mat4 inverseVP,viewProjection,previousVP,previousInverseVP;
 vec4 eye,sun,previousEye;ivec4 dimensions;vec4 material;ivec4 timing;ivec4 cascadePools[2];
};
vec4 header(int i){return uintBitsToFloat(textureData[i]);}
ivec3 probeAddress(ivec2 cell,int component){
 ivec2 grid=(dimensions.xy+3)/4,tiles=dimensions.xy/grid;
 int capacity=tiles.x*tiles.y,slot=timing.z*6+component,tile=slot%capacity;
 return ivec3(cell+ivec2(tile%tiles.x,tile/tiles.x)*grid,int(header(69).z)+slot/capacity);
}
bool dirty(vec4 low,vec4 high){
 if(low.w<.5||high.w<.5||any(isnan(low))||any(isnan(high))||any(isinf(low))||any(isinf(high))||any(greaterThan(low.xyz,high.xyz)))return true;
 for(int i=0;i<clamp(int(header(70).x),0,12);++i)if(all(lessThanEqual(low.xyz,header(72+i*2).xyz))&&all(greaterThanEqual(high.xyz,header(71+i*2).xyz)))return true;
 return false;
}
void main(){
 ivec2 cell=ivec2(gl_GlobalInvocationID.xy);if(any(greaterThanEqual(cell,(dimensions.xy+3)/4))||header(95).x<.5)return;
 ivec2 p=min(cell*4+2,dimensions.xy-1);
 vec4 position=imageLoad(surfaces,ivec3(p,timing.z*6));
 vec4 normal=imageLoad(surfaces,ivec3(p,timing.z*6+1));
 vec4 radiance=imageLoad(surfaces,probeAddress(cell,0)),weights=imageLoad(surfaces,probeAddress(cell,2));
 if(position.w<=0||radiance.w<4||weights.y<=0||any(isnan(radiance))||any(isinf(radiance)))return;
 uint surfaceKey=(uint(imageLoad(surfaces,ivec3(p,timing.z*6+2)).w+.5)-1u)>>4u;if(surfaceKey==0u)return;
 uint slot=worldHash(position.xyz,normal.xyz);
 // One writer per slot, in a separate pass after all cache readers finish.
 // Collisions replace one record; lookup validates the complete surface data.
 if(atomicExchange(worldEntries[slot].metadata.x,uint(timing.x+1))==uint(timing.x+1))return;
 WorldEntry old=worldEntries[slot];
 vec4 low=imageLoad(surfaces,probeAddress(cell,4)),high=imageLoad(surfaces,probeAddress(cell,5));
 bool valid=old.metadata.y==surfaceKey&&old.normal.w==header(95).y&&old.position.w>0&&float(timing.x)-old.position.w<=64&&distance(old.position.xyz,position.xyz)<.06&&dot(old.normal.xyz,normal.xyz)>.995&&abs(dot(normal.xyz,old.position.xyz-position.xyz))<.0025&&!dirty(old.dependencyLow,old.dependencyHigh);
 float age=valid?min(old.radiance.w+1,16):1;
 if(valid){radiance.rgb=mix(old.radiance.rgb,radiance.rgb,1.0/age);low.xyz=min(low.xyz,old.dependencyLow.xyz);high.xyz=max(high.xyz,old.dependencyHigh.xyz);}
 worldEntries[slot].position=vec4(position.xyz,float(timing.x));
 worldEntries[slot].normal=vec4(normal.xyz,header(95).y);
 worldEntries[slot].radiance=vec4(radiance.rgb,age);worldEntries[slot].metadata.y=surfaceKey;
 worldEntries[slot].dependencyLow=low;worldEntries[slot].dependencyHigh=high;
}
#else
#if defined(VERTEX_SHADER)
uniform sampler2DArray surfaces;
uniform vec2 viewport;
uniform int guideBank,baseLayer,frameIndex;
uniform float cacheEpoch;
flat out vec4 cachePosition,cacheNormal,cacheRadiance,cacheDependencyLow,cacheDependencyHigh;
void main(){
 ivec2 size=ivec2(viewport),grid=(size+3)/4,cell=ivec2(gl_VertexID%grid.x,gl_VertexID/grid.x),p=min(cell*4+2,size-1),tiles=size/grid;
 int capacity=tiles.x*tiles.y,slot=guideBank*6+2,tile=slot%capacity;
 vec4 weights=texelFetch(surfaces,ivec3(cell+ivec2(tile%tiles.x,tile/tiles.x)*grid,baseLayer+slot/capacity),0);
 slot=guideBank*6;tile=slot%capacity;
 float age=texelFetch(surfaces,ivec3(cell+ivec2(tile%tiles.x,tile/tiles.x)*grid,baseLayer+slot/capacity),0).w;
 vec4 position=texelFetch(surfaces,ivec3(p,guideBank*6),0),normal=texelFetch(surfaces,ivec3(p,guideBank*6+1),0),radiance=texelFetch(surfaces,ivec3(p,4),0);
 uint surfaceKey=(uint(texelFetch(surfaces,ivec3(p,guideBank*6+2),0).w+.5)-1u)>>4u;
 cachePosition=vec4(position.xyz,float(frameIndex));cacheNormal=vec4(normal.xyz,cacheEpoch);cacheRadiance=vec4(radiance.rgb,float(surfaceKey));
 slot=guideBank*6+4;tile=slot%capacity;
 cacheDependencyLow=texelFetch(surfaces,ivec3(cell+ivec2(tile%tiles.x,tile/tiles.x)*grid,baseLayer+slot/capacity),0);
 slot=guideBank*6+5;tile=slot%capacity;
 cacheDependencyHigh=texelFetch(surfaces,ivec3(cell+ivec2(tile%tiles.x,tile/tiles.x)*grid,baseLayer+slot/capacity),0);
 uint address=worldHash(position.xyz,normal.xyz);vec2 pixel=vec2(address&255u,address>>8u);
 gl_Position=vec4((pixel+.5)/256.0*2.0-1.0,0,1);gl_PointSize=1;
 if(surfaceKey==0u||position.w<=0||weights.y<=0||age<4||any(isnan(radiance))||any(isinf(radiance)))gl_Position=vec4(2,2,0,1);
}
#endif
#if defined(FRAGMENT_SHADER)
flat in vec4 cachePosition,cacheNormal,cacheRadiance,cacheDependencyLow,cacheDependencyHigh;
layout(location=0) out vec4 position;
layout(location=1) out vec4 normal;
layout(location=2) out vec4 radiance;
layout(location=3) out vec4 dependencyLow;layout(location=4) out vec4 dependencyHigh;
void main(){position=cachePosition;normal=cacheNormal;radiance=cacheRadiance;dependencyLow=cacheDependencyLow;dependencyHigh=cacheDependencyHigh;}
#endif
#endif
