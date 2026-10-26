#extension GL_ARB_shading_language_packing : enable
#if defined(PASS_REFLECTIONCLASSIC)
#define BASIC_PBR 1
#define CLASSIC_RAYS 1
#define PASS_REFLECTION 1
#elif defined(PASS_INDIRECTCLASSIC)
#define BASIC_PBR 1
#define CLASSIC_RAYS 1
#define PASS_INDIRECT 1
#endif
bool classicMode(){
#if defined(CLASSIC_RAYS)
return true;
#else
return false;
#endif
}
#if defined(PASS_REFLECTIONBASIC)
#define BASIC_PBR 1
#define PASS_REFLECTION 1
#elif defined(PASS_INDIRECTBASIC)
#define BASIC_PBR 1
#define PASS_INDIRECT 1
#elif defined(PASS_TRANSMISSIONBASIC)
#define BASIC_PBR 1
#define PASS_TRANSMISSION 1
#endif
#extension GL_EXT_control_flow_attributes : enable
#ifdef GL_EXT_control_flow_attributes
#define RAY_LOOP [[dont_unroll]]
#else
#define RAY_LOOP
#endif
#if defined(HARDWARE_RAY_QUERY)
#extension GL_EXT_ray_query : require
#if defined(NATIVE_RAY_TEXTURES)
#extension GL_EXT_nonuniform_qualifier : require
layout(set=0,binding=8) uniform texture2D rayTextureImages[1024];
layout(set=0,binding=9) uniform sampler rayTextureSamplers[18];
#endif
int layerIndex(int layer);
layout(local_size_x=8,local_size_y=8) in;
layout(set=0,binding=0) uniform accelerationStructureEXT sceneAcceleration;
layout(std430,set=0,binding=1) readonly buffer Triangles {vec4 triangleData[];};
layout(std430,set=0,binding=4) readonly buffer TextureData {uvec4 textureData[];};
layout(std430,set=0,binding=2) readonly buffer Instances {vec4 instanceData[];};
layout(rgba32f,set=0,binding=3) uniform image2DArray surfaces;
layout(std140,set=0,binding=6) uniform Parameters {
    mat4 inverseVP,viewProjection,previousVP,previousInverseVP;
    vec4 eye,sun,previousEye;ivec4 dimensions;vec4 material;ivec4 timing;ivec4 cascadePools[2];
};
vec4 triangleAt(int index){return triangleData[index];}
uvec4 textureAt(int index){return textureData[index];}
vec4 instanceAt(int index){return instanceData[index];}
vec4 inputAt(ivec2 pixel,int layer){return imageLoad(surfaces,ivec3(pixel,layerIndex(layer)));}
int frameNumber(){return timing.x;}
bool canReuse(){return timing.y!=0;}
int surfaceBank(){return timing.z;}

#else
#if defined(VERTEX_SHADER)
void main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);gl_Position=vec4(p*2.0-1.0,0,1);}
#endif
#if defined(FRAGMENT_SHADER)
int layerIndex(int layer);
uniform int guideBank;
uniform samplerBuffer triangles,instances,nodes,topNodes;
uniform sampler2DArray surfaces;
uniform usamplerBuffer surfaceTexels;
uniform mat4 viewProjection,previousVP;
uniform bool reuseValid,classicLighting;
uniform vec4 eye,sun,previousEye;
uniform vec2 viewport;
layout(location=0) out vec4 outputColor;layout(location=1) out vec4 outputLighting;layout(location=2) out vec4 outputTransmission;layout(location=3) out vec4 outputReservoir;layout(location=4) out vec4 outputReservoirWeight;
uniform int frameIndex;
int frameNumber(){return frameIndex;}
bool canReuse(){return reuseValid;}
int surfaceBank(){return guideBank;}

vec4 triangleAt(int index){return texelFetch(triangles,index);}
uvec4 textureAt(int index){return texelFetch(surfaceTexels,index);}
vec4 instanceAt(int index){return texelFetch(instances,index);}
vec4 inputAt(ivec2 pixel,int layer){return texelFetch(surfaces,ivec3(pixel,layerIndex(layer)),0);}
#endif
#endif
#if defined(HARDWARE_RAY_QUERY) || defined(FRAGMENT_SHADER)
// Guides and reservoirs have two immutable banks. The three radiance outputs
// remain in layers 3..5 for the existing PBR compositor.
int layerIndex(int layer){int bank=surfaceBank();if(layer<3)return layer+bank*6;if(layer==6||layer==7)return 9+bank*2+layer-6;if(layer==8||layer==9)return 9+(1-bank)*2+layer-8;if(layer==10||layer==11)return (1-bank)*6+layer-10;return layer;}
struct Hit{float t;int instanceIndex,triangleIndex;vec2 bary;};
mat4 instanceInverse(int index){int p=index*10;return mat4(instanceAt(p),instanceAt(p+1),instanceAt(p+2),instanceAt(p+3));}
#if defined(HARDWARE_RAY_QUERY)
bool rawTrace(vec3 o,vec3 d,float limit,out Hit h){
    rayQueryEXT query;rayQueryInitializeEXT(query,sceneAcceleration,gl_RayFlagsOpaqueEXT,255,o,0.0001,d,limit);
    RAY_LOOP while(rayQueryProceedEXT(query)){}
    if(rayQueryGetIntersectionTypeEXT(query,true)==gl_RayQueryCommittedIntersectionNoneEXT)return false;
    h.t=rayQueryGetIntersectionTEXT(query,true);h.instanceIndex=int(rayQueryGetIntersectionInstanceCustomIndexEXT(query,true));
    h.triangleIndex=int(instanceAt(h.instanceIndex*10+9).z)+int(rayQueryGetIntersectionPrimitiveIndexEXT(query,true));
    h.bary=rayQueryGetIntersectionBarycentricsEXT(query,true);return true;
}
#else
bool boxHit(vec3 o,vec3 d,vec3 low,vec3 high,float limit){
    vec3 inverse=vec3(1)/mix(vec3(0.0000001),d,greaterThan(abs(d),vec3(0.0000001)));
    vec3 a=(low-o)*inverse,b=(high-o)*inverse;vec3 near=min(a,b),far=max(a,b);
    return max(max(near.x,near.y),max(near.z,0.0))<=min(min(far.x,far.y),min(far.z,limit));
}
void meshTrace(int index,vec3 o,vec3 d,inout Hit h){
    mat4 inv=instanceInverse(index);vec3 origin=(inv*vec4(o,1)).xyz,ray=(inv*vec4(d,0)).xyz;
    int stack[64];int count=1;stack[0]=int(instanceAt(index*10+4).w);
    RAY_LOOP while(count>0){int node=stack[--count];vec4 low=texelFetch(nodes,node*2),high=texelFetch(nodes,node*2+1);
        if(!boxHit(origin,ray,low.xyz,high.xyz,h.t))continue;
        if(high.w<0){if(count<62){stack[count++]=int(low.w);stack[count++]=int(-high.w-1.0);}continue;}
        RAY_LOOP for(int t=int(low.w);t<int(low.w+high.w);++t){int p=t*16;vec3 a=triangleAt(p).xyz,b=triangleAt(p+1).xyz,c=triangleAt(p+2).xyz;
            vec3 e=b-a,f=c-a,q=cross(ray,f);float det=dot(e,q);if(abs(det)<0.00000001)continue;
            vec3 delta=origin-a;float u=dot(delta,q)/det;if(u<-.000001||u>1.000001)continue;vec3 r=cross(delta,e);float v=dot(ray,r)/det;
            float distance=dot(f,r)/det;if(v<-.000001||u+v>1.000001||distance<=0.0001||distance>=h.t)continue;
            h.t=distance;h.instanceIndex=index;h.triangleIndex=t;h.bary=max(vec2(u,v),vec2(0));h.bary/=max(1.0,h.bary.x+h.bary.y);
        }
    }
}
bool rawTrace(vec3 o,vec3 d,float limit,out Hit h){
    h.t=limit;h.instanceIndex=-1;int stack[64];int count=1;stack[0]=0;
    RAY_LOOP while(count>0){int node=stack[--count];vec4 low=texelFetch(topNodes,node*2),high=texelFetch(topNodes,node*2+1);
        if(!boxHit(o,d,low.xyz,high.xyz,h.t))continue;
        if(high.w<0){if(count<62){stack[count++]=int(low.w);stack[count++]=int(-high.w-1.0);}}
        else meshTrace(int(low.w),o,d,h);
    }
    return h.instanceIndex>=0;
}
#endif
bool contactTrace(vec3 o,vec3 d,float limit,int excluded,out Hit h){
    // CPU broad phase certifies isolation using inflated current world bounds.
    // Zero/old metadata is conservative; touching/overlapping solids are unchanged.
    if(excluded>=0&&instanceAt(excluded*10+4).x<0.0)return false;
#if defined(HARDWARE_RAY_QUERY)
    rayQueryEXT query;rayQueryInitializeEXT(query,sceneAcceleration,gl_RayFlagsNoOpaqueEXT,255,o,0.0001,d,limit);
    RAY_LOOP while(rayQueryProceedEXT(query)){
        if(rayQueryGetIntersectionTypeEXT(query,false)==gl_RayQueryCandidateIntersectionTriangleEXT&&int(rayQueryGetIntersectionInstanceCustomIndexEXT(query,false))!=excluded)rayQueryConfirmIntersectionEXT(query);
    }
    if(rayQueryGetIntersectionTypeEXT(query,true)==gl_RayQueryCommittedIntersectionNoneEXT)return false;
    h.t=rayQueryGetIntersectionTEXT(query,true);h.instanceIndex=int(rayQueryGetIntersectionInstanceCustomIndexEXT(query,true));h.triangleIndex=int(instanceAt(h.instanceIndex*10+9).z)+int(rayQueryGetIntersectionPrimitiveIndexEXT(query,true));h.bary=rayQueryGetIntersectionBarycentricsEXT(query,true);return true;
#else
    h.t=limit;h.instanceIndex=-1;int stack[64];int count=1;stack[0]=0;
    RAY_LOOP while(count>0){int node=stack[--count];vec4 low=texelFetch(topNodes,node*2),high=texelFetch(topNodes,node*2+1);if(!boxHit(o,d,low.xyz,high.xyz,h.t))continue;
        if(high.w<0){if(count<62){stack[count++]=int(low.w);stack[count++]=int(-high.w-1.0);}}
        else if(int(low.w)!=excluded)meshTrace(int(low.w),o,d,h);
    }
    return h.instanceIndex>=0;
#endif
}
int wrapTexel(int p,int size,int wrap){if(wrap==33071)return clamp(p,0,size-1);int period=wrap==33648?size*2:size;int value=((p%period)+period)%period;return value>=size?period-1-value:value;}
vec4 unpackColor(uint p){return vec4(p&255u,(p>>8)&255u,(p>>16)&255u,(p>>24)&255u)/255.0;}
vec4 texturePixel(int offset,ivec2 p,uvec4 header){p=ivec2(wrapTexel(p.x,int(header.x),int(header.z)),wrapTexel(p.y,int(header.y),int(header.w)));int index=p.y*int(header.x)+p.x;return unpackColor(textureAt(offset+1+index/4)[index%4]);}
vec4 baseSampleLevel(int offset,vec2 uv,bool linearFilter,ivec2 wrap){if(offset<0)return vec4(1);uvec4 header=textureAt(offset);header.zw=uvec2(wrap);vec2 p=uv*vec2(header.xy)-0.5;ivec2 lo=ivec2(floor(p));if(!linearFilter)return texturePixel(offset,ivec2(floor(p+0.5)),header);vec2 f=fract(p);return mix(mix(texturePixel(offset,lo,header),texturePixel(offset,lo+ivec2(1,0),header),f.x),mix(texturePixel(offset,lo+ivec2(0,1),header),texturePixel(offset,lo+ivec2(1,1),header),f.x),f.y);}
int mipOffset(int offset,int level){RAY_LOOP for(int l=0;l<11;++l){uvec4 h=textureAt(offset);if(l>=level||(h.x==1u&&h.y==1u))break;offset+=1+int((h.x*h.y+3u)/4u);}return offset;}
vec4 baseSample(int offset,vec2 uv,bool linearFilter,float lod,ivec2 wrap){if(offset<0)return vec4(1);
#if defined(HARDWARE_RAY_QUERY) && defined(NATIVE_RAY_TEXTURES)
    if(uintBitsToFloat(textureAt(2)).y>.5){
        int s=wrap.x==33071?2:wrap.x==33648?1:0,t=wrap.y==33071?2:wrap.y==33648?1:0;
        return textureLod(nonuniformEXT(sampler2D(rayTextureImages[int(min(textureAt(offset).z,1023u))],rayTextureSamplers[(linearFilter?9:0)+t*3+s])),uv,clamp(lod,0.0,10.0));
    }
#endif
int level=int(floor(clamp(lod,0.0,10.0)));vec4 a=baseSampleLevel(mipOffset(offset,level),uv,linearFilter,wrap),b=baseSampleLevel(mipOffset(offset,level+1),uv,linearFilter,wrap);return mix(a,b,fract(max(lod,0.0)));}
float textureLodForHit(Hit hit,vec3 ray,float footprint){int p=hit.triangleIndex*16;int offset=int(triangleAt(p+6).w);if(offset<0)return 0;
    int i=hit.instanceIndex*10;mat4 model=mat4(instanceAt(i+5),instanceAt(i+6),instanceAt(i+7),instanceAt(i+8));
    vec3 E1=mat3(model)*(triangleAt(p+1).xyz-triangleAt(p).xyz),E2=mat3(model)*(triangleAt(p+2).xyz-triangleAt(p).xyz);
    vec4 coords=triangleAt(p+7);vec2 t1=coords.zw-coords.xy,t2=triangleAt(p+8).xy-coords.xy;
    float a=dot(E1,E1),b=dot(E1,E2),c=dot(E2,E2),det=max(a*c-b*b,1e-20);
    vec3 U=(E1*(t1.x*c-t2.x*b)+E2*(t2.x*a-t1.x*b))/det,V=(E1*(t1.y*c-t2.y*b)+E2*(t2.y*a-t1.y*b))/det;
    vec3 face=normalize(cross(E1,E2));uvec4 h=textureAt(offset);float grazing=max(abs(dot(face,ray)),0.025);
    float texels=max(length(U)*float(h.x),length(V)*float(h.y))*footprint/grazing;
    return max(log2(max(texels,1.0)),0.0);
}
vec3 linearColor(vec3 c){return mix(c/12.92,pow((c+0.055)/1.055,vec3(2.4)),step(vec3(0.04045),c));}
vec4 dataFloat(int p){return uintBitsToFloat(textureAt(p));}
vec3 SafeNormalize(vec3 v){return v*inversesqrt(max(dot(v,v),1e-30));}
float GeometryGGX(float c,float a2){return 2.0*c/max(c+sqrt(a2+(1.0-a2)*c*c),0.000001);}
vec2 rawUv(Hit h,int set,int vertex){int component=(set*3+vertex)*2;vec4 record=triangleAt(h.triangleIndex*16+10+component/4);return vec2(record[component%4],record[component%4+1]);}
float vertexAlpha(Hit h){int p=h.triangleIndex*16;return dot(vec3(triangleAt(p+14).zw,triangleAt(p+15).w),vec3(1.0-h.bary.x-h.bary.y,h.bary));}
int materialIndex(Hit h){return int(triangleAt(h.triangleIndex*16+9).w);}
float animatedRotation(int curve,float fallback){if(curve<0)return fallback;vec4 info=dataFloat(curve);int count=int(info.x);float t=info.y>0.0?mod(dataFloat(2).z,info.y):0.0;int lo=0,hi=count-1;RAY_LOOP for(int i=0;i<16;++i){if(lo>=hi)break;int mid=(lo+hi)/2;if(dataFloat(curve+1+mid).x<=t)lo=mid+1;else hi=mid;}int right=lo,left=max(right-1,0);vec2 a=dataFloat(curve+1+left).xy,b=dataFloat(curve+1+right).xy;return mix(a.y,b.y,b.x>a.x?clamp((t-a.x)/(b.x-a.x),0.0,1.0):0.0);}
vec2 mappedUv(Hit h,int slot,int vertex){int offset=materialIndex(h)+12+slot*3;vec4 map=dataFloat(offset),transform=dataFloat(offset+1);float rotation=animatedRotation(int(dataFloat(offset+2).x),map.w);vec2 v=rawUv(h,clamp(int(map.y),0,2),vertex)*transform.xy;float c=cos(rotation),s=sin(rotation);return vec2(c*v.x-s*v.y,s*v.x+c*v.y)+transform.zw;}
// Resolve a slot's UV transform once for the three triangle vertices. The
// interpolation and footprint retain their original arithmetic and sampling rules.
void mappedTriangleUv(Hit h,int slot,out vec2 t0,out vec2 t1,out vec2 t2){
    int offset=materialIndex(h)+12+slot*3;
    vec4 map=dataFloat(offset),transform=dataFloat(offset+1);
    float rotation=animatedRotation(int(dataFloat(offset+2).x),map.w);
    float c=cos(rotation),s=sin(rotation);int set=clamp(int(map.y),0,2);
    vec2 v0=rawUv(h,set,0)*transform.xy,v1=rawUv(h,set,1)*transform.xy,v2=rawUv(h,set,2)*transform.xy;
    t0=vec2(c*v0.x-s*v0.y,s*v0.x+c*v0.y)+transform.zw;
    t1=vec2(c*v1.x-s*v1.y,s*v1.x+c*v1.y)+transform.zw;
    t2=vec2(c*v2.x-s*v2.y,s*v2.x+c*v2.y)+transform.zw;
}
vec2 hitUv(Hit h,int slot){vec2 t0,t1,t2;mappedTriangleUv(h,slot,t0,t1,t2);return t0*(1.0-h.bary.x-h.bary.y)+t1*h.bary.x+t2*h.bary.y;}
mat3 worldFrame(Hit hit,vec3 normal,int slot){int p=hit.triangleIndex*16,i=hit.instanceIndex*10;mat4 model=mat4(instanceAt(i+5),instanceAt(i+6),instanceAt(i+7),instanceAt(i+8));vec3 e1=mat3(model)*(triangleAt(p+1).xyz-triangleAt(p).xyz),e2=mat3(model)*(triangleAt(p+2).xyz-triangleAt(p).xyz);vec2 t0,t1,t2;mappedTriangleUv(hit,slot,t0,t1,t2);vec2 a=t1-t0,b=t2-t0;float det=a.x*b.y-a.y*b.x;if(abs(det)<1e-12){vec3 t=SafeNormalize(cross(abs(normal.y)<.9?vec3(0,1,0):vec3(1,0,0),normal));return mat3(t,cross(normal,t),normal);}vec3 t=(e1*b.y-e2*a.y)/det;t=SafeNormalize(t-normal*dot(normal,t));vec3 bitangent=(e2*a.x-e1*b.x)/det;return mat3(t,SafeNormalize(cross(normal,t))*sign(dot(cross(normal,t),bitangent)),normal);}
float mapLod(Hit hit,int offset,vec2 a,vec2 b,float footprint,vec3 ray){int p=hit.triangleIndex*16,i=hit.instanceIndex*10;mat3 model=mat3(mat4(instanceAt(i+5),instanceAt(i+6),instanceAt(i+7),instanceAt(i+8)));vec3 e1=model*(triangleAt(p+1).xyz-triangleAt(p).xyz),e2=model*(triangleAt(p+2).xyz-triangleAt(p).xyz);float x=dot(e1,e1),y=dot(e1,e2),z=dot(e2,e2),det=max(x*z-y*y,1e-30);vec3 u=(e1*(a.x*z-b.x*y)+e2*(b.x*x-a.x*y))/det,v=(e1*(a.y*z-b.y*y)+e2*(b.y*x-a.y*y))/det;uvec4 header=textureAt(offset);float size=max(length(u)*float(header.x),length(v)*float(header.y));return max(log2(max(size*footprint/max(abs(dot(SafeNormalize(cross(e1,e2)),ray)),.025),1.0)),0.0);}
vec4 mapSample(Hit hit,int slot,float footprint,vec3 ray){vec4 mapping=dataFloat(materialIndex(hit)+12+slot*3);if(mapping.x<0.0)return vec4(1);vec2 t0,t1,t2;mappedTriangleUv(hit,slot,t0,t1,t2);vec2 uv=t0*(1.0-hit.bary.x-hit.bary.y)+t1*hit.bary.x+t2*hit.bary.y;return baseSample(int(mapping.x),uv,mapping.z>.5,mapLod(hit,int(mapping.x),t1-t0,t2-t0,footprint,ray),ivec2(dataFloat(materialIndex(hit)+14+slot*3).zw));}
bool hasMap(Hit hit,int slot){return dataFloat(materialIndex(hit)+12+slot*3).x>=0.0;}
vec3 mappedNormal(Hit hit,vec3 n,int slot,float scale,float footprint,vec3 ray){if(!hasMap(hit,slot))return n;vec3 value=mapSample(hit,slot,footprint,ray).xyz*2.0-1.0;value.xy*=scale;return SafeNormalize(worldFrame(hit,n,slot)*SafeNormalize(value));}
vec3 mappedNormalValue(Hit hit,vec3 n,int slot,float scale,vec4 sampleValue){if(!hasMap(hit,slot))return n;vec3 value=sampleValue.xyz*2.0-1.0;value.xy*=scale;return SafeNormalize(worldFrame(hit,n,slot)*SafeNormalize(value));}
vec4 hdrPixel(int offset,ivec2 p,int size){p=clamp(p,ivec2(0),ivec2(size-1));return dataFloat(offset+p.y*size+p.x);}
vec4 hdrSample(int offset,int size,vec2 uv){vec2 p=uv*float(size)-.5;ivec2 lo=ivec2(floor(p));vec2 f=fract(p);return mix(mix(hdrPixel(offset,lo,size),hdrPixel(offset,lo+ivec2(1,0),size),f.x),mix(hdrPixel(offset,lo+ivec2(0,1),size),hdrPixel(offset,lo+ivec2(1,1),size),f.x),f.y);}
vec3 cubeLevel(int offset,vec3 d,int level){uvec4 h=textureAt(offset);int size=int(h.x),base=offset+1;RAY_LOOP for(int l=0;l<8;++l){if(l>=level)break;base+=size*size*6;size=max(size/2,1);}vec3 a=abs(d);int face;vec2 uv;if(a.x>=a.y&&a.x>=a.z){face=d.x>0.0?0:1;uv=vec2(d.x>0.0?-d.z:d.z,-d.y)/max(a.x,1e-20);}else if(a.y>=a.z){face=d.y>0.0?2:3;uv=vec2(d.x,d.y>0.0?d.z:-d.z)/max(a.y,1e-20);}else{face=d.z>0.0?4:5;uv=vec2(d.z>0.0?d.x:-d.x,-d.y)/max(a.z,1e-20);}return hdrSample(base+face*size*size,size,uv*.5+.5).rgb;}
vec3 cubeSample(int offset,vec3 direction,float rough){float lod=clamp(rough,0.0,1.0)*float(textureAt(offset).w-1u);int level=int(floor(lod));vec3 lower=cubeLevel(offset,direction,level);float blend=fract(lod);if(blend==0.0)return lower;return mix(lower,cubeLevel(offset,direction,min(level+1,int(textureAt(offset).w)-1)),blend);}
vec2 brdfSample(int offset,vec2 uv){return hdrSample(offset+1,int(textureAt(offset).x),uv).rg;}
vec3 environmentRadiance(vec3 direction,float rough){return cubeSample(int(textureAt(0).z),direction,rough)*dataFloat(2).x;}

// PBR functions below use the same material equations as the rasterized surface.
const float M_PI=3.141592653589793;
float sq(float x){return x*x;}vec3 sq(vec3 x){return x*x;}
float F_Schlick(float f0,float cosine){return f0+(1.0-f0)*pow(clamp(1.0-cosine,0.0,1.0),5.0);}
vec3 F_Schlick(vec3 f0,float cosine){return f0+(1.0-f0)*pow(clamp(1.0-cosine,0.0,1.0),5.0);}
// XYZ to sRGB color space
const mat3 XYZ_TO_REC709 = mat3(
     3.2404542, -0.9692660,  0.0556434,
    -1.5371385,  1.8760108, -0.2040259,
    -0.4985314,  0.0415560,  1.0572252
);

// Assume air interface for top
// Note: We don't handle the case fresnel0 == 1
vec3 Fresnel0ToIor(vec3 fresnel0) {
    vec3 sqrtF0 = sqrt(fresnel0);
    return (vec3(1.0) + sqrtF0) / (vec3(1.0) - sqrtF0);
}

// Conversion FO/IOR
vec3 IorToFresnel0(vec3 transmittedIor, float incidentIor) {
    return sq((transmittedIor - vec3(incidentIor)) / (transmittedIor + vec3(incidentIor)));
}

// ior is a value between 1.0 and 3.0. 1.0 is air interface
float IorToFresnel0(float transmittedIor, float incidentIor) {
    return sq((transmittedIor - incidentIor) / (transmittedIor + incidentIor));
}

// Fresnel equations for dielectric/dielectric interfaces.
// Ref: https://belcour.github.io/blog/research/2017/05/01/brdf-thin-film.html
// Evaluation XYZ sensitivity curves in Fourier space
vec3 evalSensitivity(float OPD, vec3 shift) {
    float phase = 2.0 * M_PI * OPD * 1.0e-9;
    vec3 val = vec3(5.4856e-13, 4.4201e-13, 5.2481e-13);
    vec3 pos = vec3(1.6810e+06, 1.7953e+06, 2.2084e+06);
    vec3 var = vec3(4.3278e+09, 9.3046e+09, 6.6121e+09);

    vec3 xyz = val * sqrt(2.0 * M_PI * var) * cos(pos * phase + shift) * exp(-sq(phase) * var);
    xyz.x += 9.7470e-14 * sqrt(2.0 * M_PI * 4.5282e+09) * cos(2.2399e+06 * phase + shift[0]) * exp(-4.5282e+09 * sq(phase));
    xyz /= 1.0685e-7;

    vec3 srgb = XYZ_TO_REC709 * xyz;
    return srgb;
}

vec3 evalIridescence(float outsideIOR, float filmIor, float cosTheta1, float thinFilmThickness, vec3 baseF0) {
    vec3 I;

    // Force eta2 -> outsideIOR when thinFilmThickness -> 0.0
    float eta2 = mix(outsideIOR, filmIor, smoothstep(0.0, 0.03, thinFilmThickness));
    // Evaluate the cosTheta on the base layer (Snell law)
    float sinTheta2Sq = sq(outsideIOR / eta2) * (1.0 - sq(cosTheta1));

    // Handle TIR:
    float cosTheta2Sq = 1.0 - sinTheta2Sq;
    if (cosTheta2Sq < 0.0) {
        return vec3(1.0);
    }

    float cosTheta2 = sqrt(cosTheta2Sq);

    // First interface
    float R0 = IorToFresnel0(eta2, outsideIOR);
    float R12 = F_Schlick(R0, cosTheta1);
    float R21 = R12;
    float T121 = 1.0 - R12;
    float phi12 = 0.0;
    if (eta2 < outsideIOR) phi12 = M_PI;
    float phi21 = M_PI - phi12;

    // Second interface
    vec3 baseIOR = Fresnel0ToIor(clamp(baseF0, 0.0, 0.9999)); // guard against 1.0
    vec3 R1 = IorToFresnel0(baseIOR, eta2);
    vec3 R23 = F_Schlick(R1, cosTheta2);
    vec3 phi23 = vec3(0.0);
    if (baseIOR[0] < eta2) phi23[0] = M_PI;
    if (baseIOR[1] < eta2) phi23[1] = M_PI;
    if (baseIOR[2] < eta2) phi23[2] = M_PI;

    // Phase shift
    float OPD = 2.0 * eta2 * thinFilmThickness * cosTheta2;
    vec3 phi = vec3(phi21) + phi23;

    // Compound terms
    vec3 R123 = clamp(R12 * R23, 1e-5, 0.9999);
    vec3 r123 = sqrt(R123);
    vec3 Rs = sq(T121) * R23 / (vec3(1.0) - R123);

    // Reflectance term for m = 0 (DC term amplitude)
    vec3 C0 = R12 + Rs;
    I = C0;

    // Reflectance term for m > 0 (pairs of diracs)
    vec3 Cm = Rs - T121;
    RAY_LOOP for(int m = 1; m <= 2; ++m)
    {
        Cm *= r123;
        vec3 Sm = 2.0 * evalSensitivity(float(m) * OPD, float(m) * phi);
        I += Cm * Sm;
    }

    // Since out of gamut colors might be produced, negative color values are clamped to 0.
    return max(I, vec3(0.0));
}

struct Surface {
    vec3 base,N,C,T,B,f0,sheen,diffuseColor;
    float metal,r,coat,coatR,sheenR,aniso,film,filmThickness,trans,dt,retro,specWeight;
    float classicSpec,classicExponent,classicDiffuse,classicAmbient;
    float scatterWeight,scatterOpticalDepth,filmIor,scatterAniso;vec3 scatterColor;
};
float CharlieDistribution(float nh,float r)
{
    float invR=1.0/max(r*r,0.001);return (2.0+invR)*pow(max(1.0-nh*nh,0.0),invR*0.5)/(2.0*M_PI);
}
float SheenLambdaHelper(float x,float alpha)
{
    float a=sq(1.0-alpha);return mix(21.5473,25.3245,a)/(1.0+mix(3.82987,3.32435,a)*pow(max(x,0.0),mix(0.19823,0.16801,a)))+mix(-1.97760,-1.27393,a)*x+mix(-4.32054,-4.85967,a);
}
float SheenLambda(float x,float alpha){return exp(x<0.5?SheenLambdaHelper(x,alpha):2.0*SheenLambdaHelper(0.5,alpha)-SheenLambdaHelper(1.0-x,alpha));}
float SheenVisibility(float nl,float nv,float r){return clamp(1.0/max((1.0+SheenLambda(nv,r*r)+SheenLambda(nl,r*r))*4.0*nv*nl,0.000001),0.0,1.0);}
vec3 Fresnel(Surface s,float cosine)
{
    vec3 f=s.f0+(vec3(s.specWeight)-s.f0)*pow(clamp(1.0-cosine,0.0,1.0),5.0);
    if(s.film>0.0)f=mix(f,evalIridescence(1.0,s.filmIor,cosine,s.filmThickness,s.f0),s.film);
    return clamp(f,0.0,1.0);
}
float GgxSpecular(Surface s,vec3 V,vec3 L,vec3 H)
{
    float nv=max(dot(s.N,V),0.0),nl=max(dot(s.N,L),0.0),nh=max(dot(s.N,H),0.0);
    float alpha=max(s.r*s.r,0.001);
    if(s.aniso>0.0){float at=mix(alpha,1.0,s.aniso*s.aniso),ab=alpha;vec3 f=vec3(ab*dot(s.T,H),at*dot(s.B,H),at*ab*nh);float w=at*ab/max(dot(f,f),0.000000000001);float D=at*ab*w*w/M_PI;float g=nl*length(vec3(at*dot(s.T,V),ab*dot(s.B,V),nv))+nv*length(vec3(at*dot(s.T,L),ab*dot(s.B,L),nl));return D*0.5/max(g,0.000001);}
    float a2=alpha*alpha;float denom=nh*nh*(a2-1.0)+1.0;float D=a2/max(M_PI*denom*denom,0.000000000001);return D*GeometryGGX(nv,a2)*GeometryGGX(nl,a2)/max(4.0*nv*nl,0.000001);
}
vec3 ScatterBackLight(Surface s,vec3 V,vec3 L)
{
    float back=max(-dot(s.N,L),0.0);
    float forward=pow(max(dot(-L,V),0.0),mix(2.0,8.0,clamp(s.scatterAniso*.5+.5,0.0,1.0)));
    float through=exp(-s.scatterOpticalDepth/max(back,0.2));
    vec3 F=Fresnel(s,max(dot(s.N,V),0.0));
    return (1.0-F)*(1.0-s.metal)*s.scatterColor*back*through*(1.0+forward*3.0)/M_PI;
}
vec3 ScatterLight(Surface s,vec3 V,vec3 L)
{
    float front=clamp((dot(s.N,L)+0.5)/1.5,0.0,1.0);
    vec3 F=Fresnel(s,max(dot(s.N,V),0.0));
    return (1.0-F)*(1.0-s.metal)*s.scatterColor*front/M_PI+ScatterBackLight(s,V,L);
}
vec3 EvaluatePunctual(Surface s,vec3 V,vec3 L)
{
    if(classicMode()){float nl=max(dot(s.N,L),0.0),nh=max(dot(s.N,SafeNormalize(V+L)),0.0);return s.classicDiffuse*s.base*nl+vec3(s.classicSpec*(nl>0.0?pow(nh,s.classicExponent):0.0));}
    float nl=max(dot(s.N,L),0.0),nv=max(dot(s.N,V),0.0);vec3 H=SafeNormalize(V+L);
    vec3 F=Fresnel(s,max(dot(V,H),0.0));vec3 specular=GgxSpecular(s,V,L,H)*F;
    if(s.retro>0.0){vec3 retroV=2.0*s.N*dot(s.N,V)-V;vec3 retroH=SafeNormalize(retroV+L);vec3 retroF=Fresnel(s,max(dot(retroV,retroH),0.0));specular=mix(specular,GgxSpecular(s,retroV,L,retroH)*retroF,s.retro);F=mix(F,retroF,s.retro);}
    vec3 kd=(1.0-F)*(1.0-s.metal)*(1.0-s.trans);
    vec3 result=(kd*s.base*(1.0-s.dt)/M_PI+specular)*nl;
    result+=kd*s.diffuseColor*s.dt*max(-dot(s.N,L),0.0)/M_PI;
#if !defined(BASIC_PBR)
    if(s.scatterWeight>0.0) {
        // Local wrapped-light approximation; no spatial diffusion or volume ray marching.

        vec3 original=kd*(s.base*(1.0-s.dt)*nl+s.diffuseColor*s.dt*max(-dot(s.N,L),0.0))/M_PI;
        vec3 scattered=ScatterLight(s,V,L);
        result+=(scattered-original)*s.scatterWeight;
    }
#endif
    float sheenMax=max(max(s.sheen.r,s.sheen.g),s.sheen.b);
    if(sheenMax>0.0){float energy=max(brdfSample(int(textureAt(1).y),vec2(nv,s.sheenR)).r,brdfSample(int(textureAt(1).y),vec2(nl,s.sheenR)).r);result*=max(1.0-sheenMax*energy,0.0);result+=s.sheen*CharlieDistribution(max(dot(s.N,H),0.0),s.sheenR)*SheenVisibility(nl,nv,s.sheenR)*nl;}
    if(s.coat>0.0){float cnv=max(dot(s.C,V),0.0),cnl=max(dot(s.C,L),0.0),cnh=max(dot(s.C,H),0.0);float a2=pow(s.coatR,4.0),denom=cnh*cnh*(a2-1.0)+1.0;float Fc=F_Schlick(0.04,cnv);float spec=a2/max(M_PI*denom*denom,0.000000000001)*GeometryGGX(cnv,a2)*GeometryGGX(cnl,a2)/max(4.0*cnv*cnl,0.000001);result=result*(1.0-s.coat*Fc)+vec3(s.coat*Fc*spec*cnl);}
    return result;
}


mat3 basis(vec3 n);
float TerrainPatternHash(vec2 p){
    vec3 q=fract(vec3(p.xyx)*.1031);q+=dot(q,q.yzx+33.33);return fract((q.x+q.y)*q.z);
}
struct TerrainPatternData {vec3 weights;vec4 a,b,c;};
vec4 TerrainPatternTransform(vec2 cell){
    float seed=TerrainPatternHash(cell+vec2(37,19));
    float angle=floor(seed*4.0)*1.57079632679,scale=mix(.85,1.15,TerrainPatternHash(cell+vec2(71,113)));
    return vec4(TerrainPatternHash(cell+vec2(17,53)),TerrainPatternHash(cell+vec2(97,29)),cos(angle)*scale,sin(angle)*scale);
}
TerrainPatternData TerrainPattern(vec2 uv){
    vec2 grid=mat2(1,0,-.57735026919,1.15470053838)*uv*.65,cell=floor(grid),f=fract(grid);vec2 a,b,c;vec3 weights;
    if(f.x+f.y<1.0){a=cell;b=cell+vec2(1,0);c=cell+vec2(0,1);weights=vec3(1.0-f.x-f.y,f.x,f.y);}
    else{a=cell+vec2(1);b=cell+vec2(0,1);c=cell+vec2(1,0);weights=vec3(f.x+f.y-1.0,1.0-f.x,1.0-f.y);}
    weights=pow(max(weights,vec3(0)),vec3(2));weights/=max(dot(weights,vec3(1)),1e-8);
    TerrainPatternData result;result.weights=weights;result.a=TerrainPatternTransform(a);result.b=TerrainPatternTransform(b);result.c=TerrainPatternTransform(c);return result;
}
struct RayTerrainResult {vec3 color,normal;float roughness,ao,coverage;};
vec2 RayTerrainNormalGradient(vec3 encoded){vec3 n=encoded*2.0-1.0;return -n.xy/max(abs(n.z),max(max(abs(n.x),abs(n.y))/128.0,1e-4));}
vec4 RayTerrainSample(int offset,vec2 uv,float lod,TerrainPatternData pattern,int kind){
    vec4 mean=baseSample(offset,vec2(.5),true,16.0,ivec2(10497)),mixed=vec4(0);
    if(kind==2)mean.rgb=linearColor(mean.rgb);
    vec2 meanGradient=kind==1?RayTerrainNormalGradient(mean.xyz):vec2(0);
    float contrast=inversesqrt(dot(pattern.weights,pattern.weights));
    for(int branch=0;branch<3;++branch){
        vec4 transform=branch==0?pattern.a:branch==1?pattern.b:pattern.c;
        mat2 rotation=mat2(transform.z,transform.w,-transform.w,transform.z);
        vec4 value=baseSample(offset,rotation*uv+transform.xy,true,max(0.0,lod+log2(length(transform.zw))),ivec2(10497));
        if(kind==2)value.rgb=linearColor(value.rgb);
        if(kind==1){mixed.xy+=transpose(rotation)*(RayTerrainNormalGradient(value.xyz)-meanGradient)*pattern.weights[branch];mixed.w+=(value.w-mean.w)*pattern.weights[branch];}
        else mixed+=(value-mean)*pattern.weights[branch];
    }
    if(kind==1)return vec4(normalize(vec3(-mixed.xy*contrast,1))*.5+.5,clamp(mean.w+mixed.w*contrast,0.0,1.0));
    return clamp(mean+mixed*contrast,0.0,1.0);
}
// Secondary rays evaluate only the base mesh and texture layers, with zero POM steps.
RayTerrainResult rayTerrainSurface(Hit hit,vec3 normal,float footprint,vec3 ray){
    RayTerrainResult result;result.color=vec3(0);result.normal=normal;result.roughness=1.0;result.ao=1.0;result.coverage=0.0;
    int record=int(dataFloat(materialIndex(hit)+76).y);if(record<0)return result;
    int p=hit.triangleIndex*16;float u=hit.bary.x,v=hit.bary.y;
    vec3 local=triangleAt(p).xyz*(1.0-u-v)+triangleAt(p+1).xyz*u+triangleAt(p+2).xyz*v;
    float size=dataFloat(record+1).x;vec2 weightsUv=(local.xz+.5)*(size-1.0)/size+.5/size;
    vec2 t0=(rawUv(hit,0,0)-.5)*200.0,t1=(rawUv(hit,0,1)-.5)*200.0,t2=(rawUv(hit,0,2)-.5)*200.0;
    vec2 meters=t0*(1.0-u-v)+t1*u+t2*v;
    int instance=hit.instanceIndex*10;mat3 model=mat3(mat4(instanceAt(instance+5),instanceAt(instance+6),instanceAt(instance+7),instanceAt(instance+8)));
    vec3 e1=model*(triangleAt(p+1).xyz-triangleAt(p).xyz),e2=model*(triangleAt(p+2).xyz-triangleAt(p).xyz);
    float x=dot(e1,e1),y=dot(e1,e2),z=dot(e2,e2),det=max(x*z-y*y,1e-30);
    vec2 a=t1-t0,b=t2-t0;
    vec3 gradientU=(e1*(a.x*z-b.x*y)+e2*(b.x*x-a.x*y))/det;
    vec3 gradientV=(e1*(a.y*z-b.y*y)+e2*(b.y*x-a.y*y))/det;
    float vertical=max(abs(dot(SafeNormalize(model[1]),normal)),.05);
    vec4 colorsHeight[16],normalsRoughness[16];vec2 weightsAo[16];
    int count=0;float coverage=0.0,maxScore=-1.0;
    for(int plane=0;plane<4;++plane){
        int weightOffset=int(dataFloat(record)[plane]);
        vec2 w0=(triangleAt(p).xz+.5)*(size-1.0)/size+.5/size;
        vec2 w1=(triangleAt(p+1).xz+.5)*(size-1.0)/size+.5/size;
        vec2 w2=(triangleAt(p+2).xz+.5)*(size-1.0)/size+.5/size;
        vec4 weights=baseSample(weightOffset,weightsUv,true,mapLod(hit,weightOffset,w1-w0,w2-w0,footprint,ray),ivec2(33071));
        for(int channel=0;channel<4;++channel){
            int id=plane*4+channel;vec4 meta=dataFloat(record+2+id*2);float weight=weights[channel];if(weight<.001||meta.x<0.0)continue;
            vec2 uv=meters/meta.w;TerrainPatternData pattern=TerrainPattern(uv);
            float lod=mapLod(hit,int(meta.x),a/meta.w,b/meta.w,footprint,ray);
            vec4 color=RayTerrainSample(int(meta.x),uv,lod,pattern,2),nr=RayTerrainSample(int(meta.y),uv,lod,pattern,1),ah=RayTerrainSample(int(meta.z),uv,lod,pattern,0);
            vec4 parameters=dataFloat(record+3+id*2);vec3 n=nr.xyz*2.0-1.0;n=SafeNormalize(vec3(n.xy*parameters.z,max(n.z,1e-4)));
            colorsHeight[count]=vec4(color.rgb,ah.g);normalsRoughness[count]=vec4(normal*n.z+vertical*(gradientU*n.x+gradientV*n.y),clamp(nr.w*parameters.x+parameters.y,.04,1.0));
            weightsAo[count]=vec2(weight,ah.r);++count;coverage+=weight;maxScore=max(maxScore,weight+ah.g*.35);
        }
    }
    float baseWeight=max(1.0-coverage,0.0),baseScore=baseWeight+.175;if(baseWeight>0.0)maxScore=max(maxScore,baseScore);
    float threshold=maxScore-.25,total=baseWeight*max(baseScore-threshold,0.0),surfaceTotal=0.0;
    vec3 blendedNormal=vec3(0);float roughness=0.0,ao=0.0;
    for(int layer=0;layer<count;++layer){float weight=weightsAo[layer].x*max(weightsAo[layer].x+colorsHeight[layer].a*.35-threshold,0.0);result.color+=colorsHeight[layer].rgb*weight;blendedNormal+=normalsRoughness[layer].xyz*weight;roughness+=normalsRoughness[layer].w*weight;ao+=weightsAo[layer].y*weight;surfaceTotal+=weight;}
    if(surfaceTotal>0.0){result.color/=surfaceTotal;result.normal=SafeNormalize(blendedNormal);result.roughness=roughness/surfaceTotal;result.ao=ao/surfaceTotal;result.coverage=surfaceTotal/max(total+surfaceTotal,1e-6);}
    return result;
}

struct RaySurface {Surface s;vec3 position,geometric,emission,attenuation;float alpha,alphaMode,alphaCutoff,ior,thickness,attenuationDistance,dispersion,ao;bool unlit,doubleSided,front;};
#if defined(BASIC_PBR)
RaySurface loadSurface(Hit hit,vec3 origin,vec3 ray,float footprint){
    int p=hit.triangleIndex*16,m=materialIndex(hit),instance=hit.instanceIndex*10;
    float u=hit.bary.x,v=hit.bary.y;
    mat3 normalMatrix=transpose(mat3(instanceInverse(hit.instanceIndex)));
    mat3 model=mat3(mat4(instanceAt(instance+5),instanceAt(instance+6),instanceAt(instance+7),instanceAt(instance+8)));
    RaySurface result;result.position=origin+ray*hit.t;
    result.geometric=SafeNormalize(cross(model*(triangleAt(p+1).xyz-triangleAt(p).xyz),model*(triangleAt(p+2).xyz-triangleAt(p).xyz)));
    result.front=dot(result.geometric,ray)<0.0;if(!result.front)result.geometric=-result.geometric;
    vec3 normal=SafeNormalize(normalMatrix*(triangleAt(p+3).xyz*(1.0-u-v)+triangleAt(p+4).xyz*u+triangleAt(p+5).xyz*v));if(dot(normal,ray)>0.0)normal=-normal;
    vec4 baseMap=mapSample(hit,0,footprint,ray),alpha=dataFloat(m+8),scatter=dataFloat(m+9),diffuse=dataFloat(m+7);
    vec3 vertexColor=unpackColor(uint(triangleAt(p+2).w)).rgb*(1.0-u-v)+unpackColor(uint(triangleAt(p+3).w)).rgb*u+unpackColor(uint(triangleAt(p+4).w)).rgb*v;
    RayTerrainResult terrain=rayTerrainSurface(hit,normal,footprint,ray);
    Surface s;s.base=dataFloat(m+75).rgb*vertexColor*linearColor(baseMap.rgb);
    s.metal=dataFloat(m+75).w>0.0?clamp(dataFloat(m+75).w*mapSample(hit,2,footprint,ray)[clamp(int(scatter.z),0,3)],0.0,1.0):0.0;
    s.r=clamp(dataFloat(m+76).x*mapSample(hit,3,footprint,ray)[clamp(int(scatter.w),0,3)],.04,1.0);
    s.N=mappedNormalValue(hit,normal,1,dataFloat(m).w,mapSample(hit,1,footprint,ray));s.C=normal;
    s.base=mix(s.base,dataFloat(m+75).rgb*vertexColor*terrain.color,terrain.coverage);s.N=SafeNormalize(mix(s.N,terrain.normal,terrain.coverage));s.r=mix(s.r,terrain.roughness,terrain.coverage);
    mat3 frame=basis(s.N);s.T=frame[0];s.B=frame[1];s.aniso=0.0;
    float dielectric=sq((max(dataFloat(m+4).w,1.0)-1.0)/(max(dataFloat(m+4).w,1.0)+1.0));s.f0=mix(vec3(dielectric),s.base,s.metal);s.specWeight=1.0;
    s.coat=0.0;s.coatR=.1;s.sheen=vec3(0);s.sheenR=.5;s.film=0.0;s.filmIor=1.3;s.filmThickness=400.0;
    s.trans=0.0;s.dt=0.0;s.diffuseColor=vec3(1);s.retro=0.0;s.scatterWeight=0.0;s.scatterOpticalDepth=0.0;s.scatterAniso=0.0;s.scatterColor=vec3(0);
    s.classicSpec=max(instanceAt(instance+9).x,0.0);s.classicExponent=max(instanceAt(instance+9).y,1.0);s.classicDiffuse=max(dataFloat(m+11).w,0.0);s.classicAmbient=max(dataFloat(m+14).y,0.0);
    if(classicMode()){s.metal=0.0;s.r=clamp(pow(2.0/(s.classicExponent+2.0),.25),.04,1.0);s.f0=vec3(clamp(s.classicSpec,0.0,1.0));s.trans=0.0;s.aniso=0.0;}
    result.s=s;result.alpha=clamp(alpha.x*baseMap.a*vertexAlpha(hit),0.0,1.0);result.alphaCutoff=alpha.y;result.alphaMode=alpha.z;result.doubleSided=alpha.w>.5;
    result.unlit=dataFloat(m+10).w>.5;vec3 emission=dataFloat(m+11).rgb;result.emission=any(greaterThan(emission,vec3(0)))?emission*linearColor(mapSample(hit,5,footprint,ray).rgb):vec3(0);
    // Plain dielectric glass is supported without the complete layered BSDF.
    // Extra material textures/lobes still select the full path in the renderer.
    vec4 trans=dataFloat(m+4),atten=dataFloat(m+5),volume=dataFloat(m+6);
    result.s.trans=classicMode()?0.0:clamp(trans.z,0.0,1.0);
    result.attenuation=atten.rgb;result.attenuationDistance=atten.w;result.ior=max(trans.w,1.0);result.thickness=volume.x;result.dispersion=volume.y;result.ao=mix(1.0,mapSample(hit,4,footprint,ray).r,diffuse.w)*mix(1.0,terrain.ao,terrain.coverage);return result;
}
#else
RaySurface loadSurface(Hit hit,vec3 origin,vec3 ray,float footprint){int p=hit.triangleIndex*16,m=materialIndex(hit);float u=hit.bary.x,v=hit.bary.y;int instance=hit.instanceIndex*10;mat3 normalMatrix=transpose(mat3(instanceInverse(hit.instanceIndex)));mat3 model=mat3(mat4(instanceAt(instance+5),instanceAt(instance+6),instanceAt(instance+7),instanceAt(instance+8)));
    RaySurface result;result.position=origin+ray*hit.t;result.geometric=SafeNormalize(cross(model*(triangleAt(p+1).xyz-triangleAt(p).xyz),model*(triangleAt(p+2).xyz-triangleAt(p).xyz)));result.front=dot(result.geometric,ray)<0.0;if(!result.front)result.geometric=-result.geometric;
    vec3 normal=SafeNormalize(normalMatrix*(triangleAt(p+3).xyz*(1.0-u-v)+triangleAt(p+4).xyz*u+triangleAt(p+5).xyz*v));if(dot(normal,ray)>0.0)normal=-normal;
    vec4 coat=dataFloat(m),sheen=dataFloat(m+1),specular=dataFloat(m+2),film=dataFloat(m+3),trans=dataFloat(m+4),atten=dataFloat(m+5),volume=dataFloat(m+6),diffuse=dataFloat(m+7),alpha=dataFloat(m+8),scatter=dataFloat(m+9),scatterColor=dataFloat(m+10);
    RayTerrainResult terrain=rayTerrainSurface(hit,normal,footprint,ray);
    Surface s;vec4 baseMap=mapSample(hit,0,footprint,ray);vec3 vertexColor=unpackColor(uint(triangleAt(p+2).w)).rgb*(1.0-u-v)+unpackColor(uint(triangleAt(p+3).w)).rgb*u+unpackColor(uint(triangleAt(p+4).w)).rgb*v;
    s.base=dataFloat(m+75).rgb*vertexColor*linearColor(baseMap.rgb);s.metal=dataFloat(m+75).w>0.0?clamp(dataFloat(m+75).w*mapSample(hit,2,footprint,ray)[clamp(int(scatter.z),0,3)],0.0,1.0):0.0;s.r=clamp(dataFloat(m+76).x*mapSample(hit,3,footprint,ray)[clamp(int(scatter.w),0,3)],.04,1.0);
    s.N=mappedNormalValue(hit,normal,1,coat.w,mapSample(hit,1,footprint,ray));s.C=coat.x>0.0?mappedNormalValue(hit,normal,8,coat.z,mapSample(hit,8,footprint,ray)):normal;
    s.base=mix(s.base,dataFloat(m+75).rgb*vertexColor*terrain.color,terrain.coverage);s.N=SafeNormalize(mix(s.N,terrain.normal,terrain.coverage));s.r=mix(s.r,terrain.roughness,terrain.coverage);
    mat3 frame=film.x>0.0?worldFrame(hit,s.N,13):basis(s.N);vec3 aniso=film.x>0.0&&hasMap(hit,13)?mapSample(hit,13,footprint,ray).rgb:vec3(1,.5,1);vec2 direction=aniso.rg*2.0-1.0;direction=dot(direction,direction)>1e-12?normalize(direction):vec2(1,0);float c=cos(film.y),sn=sin(film.y);direction=mat2(c,sn,-sn,c)*direction;s.T=SafeNormalize(frame[0]*direction.x+frame[1]*direction.y);s.B=SafeNormalize(cross(s.N,s.T));s.aniso=clamp(film.x*aniso.b,0.0,1.0);
    s.coat=coat.x>0.0?clamp(coat.x*mapSample(hit,6,footprint,ray).r,0.0,1.0):0.0;s.coatR=s.coat>0.0?clamp(coat.y*mapSample(hit,7,footprint,ray).g,.04,1.0):clamp(coat.y,.04,1.0);s.sheen=any(greaterThan(sheen.rgb,vec3(0)))?sheen.rgb*linearColor(mapSample(hit,9,footprint,ray).rgb):vec3(0);s.sheenR=any(greaterThan(s.sheen,vec3(0)))?clamp(sheen.w*mapSample(hit,10,footprint,ray).a,.04,1.0):clamp(sheen.w,.04,1.0);
    float specWeight=specular.w*mapSample(hit,11,footprint,ray).a;vec3 specColor=specular.rgb*linearColor(mapSample(hit,12,footprint,ray).rgb);float dielectric=sq((max(trans.w,1.0)-1.0)/(max(trans.w,1.0)+1.0));s.f0=mix(min(vec3(dielectric)*specColor,vec3(1))*specWeight,s.base,s.metal);s.specWeight=mix(specWeight,1.0,s.metal);
    s.film=film.z>0.0?clamp(film.z*mapSample(hit,14,footprint,ray).r,0.0,1.0):0.0;s.filmIor=film.w;s.filmThickness=s.film>0.0&&hasMap(hit,15)?mix(trans.x,trans.y,mapSample(hit,15,footprint,ray).g):trans.y;s.trans=trans.z>0.0?clamp(trans.z*mapSample(hit,16,footprint,ray).r,0.0,1.0):0.0;s.dt=volume.z>0.0?clamp(volume.z*mapSample(hit,18,footprint,ray).a,0.0,1.0):0.0;s.diffuseColor=s.dt>0.0?diffuse.rgb*linearColor(mapSample(hit,19,footprint,ray).rgb):diffuse.rgb;s.retro=volume.w>0.0?clamp(volume.w*mapSample(hit,20,footprint,ray).r,0.0,1.0):0.0;
    s.scatterWeight=clamp(scatter.x,0.0,1.0);s.scatterOpticalDepth=max(volume.x,0.0)*scatter.x;s.scatterAniso=scatter.y;s.scatterColor=scatterColor.rgb;s.classicSpec=max(instanceAt(instance+9).x,0.0);s.classicExponent=max(instanceAt(instance+9).y,1.0);s.classicDiffuse=max(dataFloat(m+11).w,0.0);s.classicAmbient=max(dataFloat(m+14).y,0.0);
    if(classicMode()){s.metal=0.0;s.r=clamp(pow(2.0/(s.classicExponent+2.0),.25),.04,1.0);s.f0=vec3(clamp(s.classicSpec,0.0,1.0));s.trans=0.0;s.aniso=0.0;}
    result.s=s;
    result.alpha=clamp(alpha.x*baseMap.a*vertexAlpha(hit),0.0,1.0);result.alphaCutoff=alpha.y;result.alphaMode=alpha.z;result.doubleSided=alpha.w>.5;result.unlit=scatterColor.w>.5;vec3 emission=dataFloat(m+11).rgb;result.emission=any(greaterThan(emission,vec3(0)))?emission*linearColor(mapSample(hit,5,footprint,ray).rgb):vec3(0);result.attenuation=atten.rgb;result.attenuationDistance=atten.w;result.ior=max(trans.w,1.0);result.thickness=volume.x>0.0&&(s.trans>0.0||s.scatterWeight>0.0)?volume.x*mapSample(hit,17,footprint,ray).g:volume.x;result.dispersion=volume.y;result.ao=mix(1.0,mapSample(hit,4,footprint,ray).r,diffuse.w)*mix(1.0,terrain.ao,terrain.coverage);return result;
}
#endif
// A recessed POM surface can expose receivers behind its coarse triangle.
// That single-sided triangle's back face is not a GI/shadow blocker. Primary
// lighting stays ray traced; reflection pipelines keep their base-mesh policy.
// PDO shadow origin is independent of the base surface used by reflections/GI.
bool primaryPomShadow=false;
// Curvature-aware visibility origin, following the tangent-plane construction
// in Ray Tracing Gems II, chapter 4 (https://jo.dreggn.org/home/2021_terminator.pdf).
// Geometry/material lookup and reflected/transmitted rays retain the real hit.
vec3 SmoothVisibilityPoint(vec3 p,vec3 a,vec3 b,vec3 c,vec3 na,vec3 nb,vec3 nc,vec3 weights){
    vec3 displacement=-min(dot(p-a,na),0.0)*na*weights.x-min(dot(p-b,nb),0.0)*nb*weights.y-min(dot(p-c,nc),0.0)*nc*weights.z;
    float bound=max(length(b-a),max(length(c-a),length(c-b)))*.25;
    return p+displacement*min(1.0,bound/max(length(displacement),1e-20));
}
vec3 PrimaryDirectVisibilityPoint(vec3 position){
    vec3 ray=SafeNormalize(position-eye.xyz);float epsilon=max(.001,length(position)*.00001);
    Hit hit;if(!rawTrace(position-ray*epsilon,ray,max(.01,length(position)*.0001),hit))return position;
    if(abs(hit.t-epsilon)>max(length(position)*.0001,.003))return position;
    if(dataFloat(materialIndex(hit)+76).y>=0.0)return position;
    int p=hit.triangleIndex*16,i=hit.instanceIndex*10;
    mat4 model=mat4(instanceAt(i+5),instanceAt(i+6),instanceAt(i+7),instanceAt(i+8));mat3 normals=transpose(mat3(instanceInverse(hit.instanceIndex)));
    vec3 a=(model*vec4(triangleAt(p).xyz,1)).xyz,b=(model*vec4(triangleAt(p+1).xyz,1)).xyz,c=(model*vec4(triangleAt(p+2).xyz,1)).xyz;
    vec3 na=SafeNormalize(normals*triangleAt(p+3).xyz),nb=SafeNormalize(normals*triangleAt(p+4).xyz),nc=SafeNormalize(normals*triangleAt(p+5).xyz);
    vec3 weights=vec3(1.0-hit.bary.x-hit.bary.y,hit.bary);if(dot(na*weights.x+nb*weights.y+nc*weights.z,ray)>0.0){na=-na;nb=-nb;nc=-nc;}
    return SmoothVisibilityPoint(position,a,b,c,na,nb,nc,weights);
}
vec3 primaryShadowPosition(ivec2 pixel,vec3 position){
    float depth=0.0;
#if defined(HARDWARE_RAY_QUERY)
    int motionLayer=imageSize(surfaces).z-(dimensions.z!=0?4:0)-1;
    depth=max(abs(imageLoad(surfaces,ivec3(pixel,motionLayer)).w)-1.0,0.0);
#endif
    primaryPomShadow=true;
    return depth>0.0?position+SafeNormalize(position-eye.xyz)*depth:PrimaryDirectVisibilityPoint(position);
}
bool pomTerrainBackFace(Hit hit,vec3 ray){
    int m=materialIndex(hit),record=int(dataFloat(m+76).y);
    if(record<0||dataFloat(record+1).y<.5||dataFloat(m+8).w>.5)return false;
    int p=hit.triangleIndex*16,i=hit.instanceIndex*10;
    mat3 model=mat3(mat4(instanceAt(i+5),instanceAt(i+6),instanceAt(i+7),instanceAt(i+8)));
    vec3 e1=model*(triangleAt(p+1).xyz-triangleAt(p).xyz),e2=model*(triangleAt(p+2).xyz-triangleAt(p).xyz);
    return dot(cross(e1,e2),ray)>=0.0;
}
bool trace(vec3 origin,vec3 ray,float limit,out Hit hit){float traveled=0.0;RAY_LOOP for(int skip=0;skip<32;++skip){Hit candidate;if(traveled>=limit||!rawTrace(origin+ray*traveled,ray,limit-traveled,candidate))return false;
#if defined(PASS_INDIRECT)
if(pomTerrainBackFace(candidate,ray)){traveled+=candidate.t+.0002;continue;}
#else
if(primaryPomShadow&&pomTerrainBackFace(candidate,ray)){traveled+=candidate.t+.0002;continue;}
#endif
int m=materialIndex(candidate);vec4 alpha=dataFloat(m+8);if(alpha.z<.5){hit=candidate;hit.t+=traveled;return true;}float coverage=alpha.x*mapSample(candidate,0,0.0001,ray).a*vertexAlpha(candidate);bool accept=!(alpha.z>0.5&&alpha.z<1.5&&coverage<alpha.y)&&!(alpha.z>1.5&&coverage<=.001);if(accept){hit=candidate;hit.t+=traveled;return true;}traveled+=candidate.t+.0002;}return false;}
bool trace(vec3 origin,vec3 ray,out Hit hit){return trace(origin,ray,10000.0,hit);}
float rayVisibilityPolicy(vec3 position,vec3 normal,vec3 direction,float distance,float glassSunBlend){
    vec3 origin=position+normal*max(.0002,length(position)*.000004);float traveled=0.0,visibility=1.0;bool glassSeen=false;
#if defined(HARDWARE_RAY_QUERY)
    if(dataFloat(69).x>.5&&(dataFloat(69).x<1.5||classicMode()||glassSunBlend<=0.0)&&(!primaryPomShadow||dataFloat(69).y<.5)
#if defined(PASS_INDIRECT)
        &&dataFloat(69).y<.5
#endif
    ){
        // Only visibility is needed: stop at the first blocker, without closest
        // hit attributes, material reads or an alpha/transmission walk.
        // Preserve the original strict hit.t < distance endpoint contract.
        float limit=min(10000.0,distance);
        if(distance<=10000.0&&limit>0.0)limit=uintBitsToFloat(floatBitsToUint(limit)-1u);
        if(limit<=.0001)return 1.0;
        rayQueryEXT query;
        // Unit-transmission instances contribute exactly one to this query.
        // Radiance/refraction rays retain mask 255 and all glass interfaces.
        uint visibilityMask=dataFloat(69).x>1.5&&!classicMode()?1u:255u;
        rayQueryInitializeEXT(query,sceneAcceleration,gl_RayFlagsOpaqueEXT|gl_RayFlagsTerminateOnFirstHitEXT,visibilityMask,origin,.0001,direction,limit);
        RAY_LOOP while(rayQueryProceedEXT(query)){}
        return rayQueryGetIntersectionTypeEXT(query,true)==gl_RayQueryCommittedIntersectionNoneEXT?1.0:0.0;
    }
#endif
    RAY_LOOP for(int skip=0;skip<12;++skip){
        Hit hit;if(!trace(origin+direction*traveled,direction,min(10000.0,distance-traveled),hit)||hit.t+traveled>=distance)return visibility;
        int m=materialIndex(hit);vec4 alpha=dataFloat(m+8);
        float transmission=classicMode()?0.0:dataFloat(m+4).z;if(transmission!=0.0)transmission*=mapSample(hit,16,.0002,direction).r;
        if(transmission<=.001&&alpha.z<1.5)return 0.0;
        // Forward photons own sunlight that has crossed supported smooth glass.
        // Only the primary sun shadow query changes; sky, local lights and
        // secondary reflection/transmission shading keep their previous policy.
        if(glassSunBlend>0.0&&!glassSeen&&transmission>.001&&alpha.z<1.5&&dataFloat(m+10).w<.5&&dataFloat(m+76).x<=.12){
            float roughness=clamp(dataFloat(m+76).x*mapSample(hit,3,.0002,direction)[clamp(int(dataFloat(m+9).w),0,3)],.04,1.0);
            if(roughness<=.12){float range=max(unpackHalf2x16(textureAt(70).w).y,.1);float support=1.0-smoothstep(range*.65,range,hit.t+traveled);visibility*=1.0-glassSunBlend*support;glassSeen=true;if(visibility<.001)return 0.0;}
        }
        float opacity=alpha.x*mapSample(hit,0,.0002,direction).a*vertexAlpha(hit);
        visibility*=max(transmission,1.0-opacity);if(visibility<.001)return 0.0;traveled+=hit.t+.0002;
    }
    return visibility;
}
float rayVisibility(vec3 position,vec3 normal,vec3 direction,float distance){return rayVisibilityPolicy(position,normal,direction,distance,0.0);}
vec2 shadowDisk();
mat3 basis(vec3 n);
float primarySunVisibility(vec3 position,vec3 normal,vec3 direction){
    float slope=dataFloat(3).x;if(slope>0.0){vec2 disk=shadowDisk()*slope;direction=SafeNormalize(direction+basis(direction)*vec3(disk,0));}
    return rayVisibilityPolicy(position,normal,direction,10000.0,clamp(unpackHalf2x16(textureAt(70).w).x,0.0,1.0));
}

vec3 cosineDirection(vec3 n);
float surfaceSkyVisibility(RaySurface surface,vec3 direction){
    // A shading-normal lobe below the geometric surface cannot see the sky.
    if(dot(direction,surface.geometric)<=0.0)return 0.0;
    return rayVisibility(surface.position,surface.geometric,direction,10000.0);
}
float diffuseSkyVisibility(RaySurface surface){
    float visibility=0.0;
    RAY_LOOP for(int i=0;i<4;++i)visibility+=surfaceSkyVisibility(surface,cosineDirection(surface.s.N));
    return visibility*.25;
}
vec3 surfaceEnvironment(RaySurface surface,vec3 V){
    Surface s=surface.s;
    vec3 reflection=reflect(-V,s.N);
    if(classicMode())return s.base*cubeSample(int(textureAt(0).y),s.N,0.0)*s.classicAmbient*dataFloat(2).x*diffuseSkyVisibility(surface)+environmentRadiance(reflection,s.r)*s.classicSpec*surfaceSkyVisibility(surface,reflection);
    float nv=max(dot(s.N,V),0.0);
    vec3 F=Fresnel(s,nv),diffuse=(1.0-F)*(1.0-s.metal)*(1.0-s.trans)*s.base*(1.0-s.dt)*cubeSample(int(textureAt(0).y),s.N,0.0)*dataFloat(2).x;
    if(any(greaterThan(diffuse,vec3(0))))diffuse*=diffuseSkyVisibility(surface);
    vec3 direction=reflection;
    if(s.aniso>0.0){vec3 bent=SafeNormalize(cross(cross(s.B,V),s.B));direction=reflect(-V,SafeNormalize(mix(bent,s.N,pow(1.0-s.aniso*(1.0-s.r),4.0))));}
    if(s.retro>0.0)direction=SafeNormalize(mix(direction,V,s.retro));
    vec2 brdf=brdfSample(int(textureAt(0).w),vec2(nv,s.r));
    vec3 result=(diffuse+environmentRadiance(direction,s.r)*surfaceSkyVisibility(surface,direction)*(s.f0*brdf.x+vec3(s.specWeight)*brdf.y))*surface.ao;
    if(s.coat>0.0){
        vec3 coatDirection=reflect(-V,s.C);vec2 coatBrdf=brdfSample(int(textureAt(0).w),vec2(max(dot(s.C,V),0.0),s.coatR));float f=F_Schlick(.04,max(dot(s.C,V),0.0));
        result=result*(1.0-s.coat*f)+environmentRadiance(coatDirection,s.coatR)*surfaceSkyVisibility(surface,coatDirection)*s.coat*(.04*coatBrdf.x+coatBrdf.y);
    }
    if(max(max(s.sheen.r,s.sheen.g),s.sheen.b)>0.0){
        float energy=brdfSample(int(textureAt(1).y),vec2(nv,s.sheenR)).r;
        result=result*max(1.0-max(max(s.sheen.r,s.sheen.g),s.sheen.b)*energy,0.0)+cubeSample(int(textureAt(1).x),reflection,s.sheenR)*surfaceSkyVisibility(surface,reflection)*dataFloat(2).x*s.sheen*energy;
    }
    return result;
}

float sunVisibility(vec3 position,vec3 normal,vec3 direction);
float localVisibility(vec3 position,vec3 normal,int index);
vec3 shadeSurface(RaySurface surface,vec3 ray,bool specularEnvironment){if(surface.unlit)return surface.s.base+surface.emission;Surface s=surface.s;vec3 V=-ray,L=SafeNormalize(sun.xyz);vec3 result=vec3(0);vec3 sunContribution=EvaluatePunctual(s,V,L)*previousEye.rgb;if(any(greaterThan(sunContribution,vec3(0))))result=sunContribution*sunVisibility(surface.position,surface.geometric,L);
    RAY_LOOP for(int index=0;index<min(int(textureAt(0).x),16);++index){int i=4+index*4;vec4 position=dataFloat(i),color=dataFloat(i+1),direction=dataFloat(i+2),kind=dataFloat(i+3);vec3 delta=position.xyz-surface.position;float distance2=max(dot(delta,delta),.000001);vec3 light=SafeNormalize(delta);float attenuation=1.0/distance2;if(position.w>0.0)attenuation*=sq(clamp(1.0-pow(sqrt(distance2)/position.w,4.0),0.0,1.0));if(kind.y>1.5)attenuation*=sq(clamp((dot(-light,direction.xyz)-direction.w)/max(kind.x-direction.w,.000001),0.0,1.0));if(attenuation>0.0&&color.a>0.0){vec3 contribution=EvaluatePunctual(s,V,light)*color.rgb*color.a*attenuation;if(any(greaterThan(contribution,vec3(0))))result+=contribution*localVisibility(surface.position,surface.geometric,index);}}
    return result+(specularEnvironment?surfaceEnvironment(surface,V):vec3(0))+surface.emission;
}
vec3 shadeHit(Hit hit,vec3 ray,float footprint,vec3 origin){return shadeSurface(loadSurface(hit,origin,ray,footprint),ray,true);}

uint randomState;
float randomFloat(){randomState=randomState*747796405u+2891336453u;uint word=((randomState>>((randomState>>28u)+4u))^randomState)*277803737u;return float((word>>22u)^word)/4294967296.0;}
// Fixed translations retain the STBN spatial/temporal sequence. Do not hash
// the pixel/frame coordinates or rotate individual samples independently.
bool rayBlueActive=false;
uvec2 rayBluePixel=uvec2(0);
uint rayBlueDimension=0u,rayBlueSample=0u;
void beginRaySamples(ivec2 pixel,uint stream){
    rayBluePixel=uvec2(pixel);rayBlueDimension=stream;rayBlueSample=0u;
    rayBlueActive=dataFloat(95).x>0.0;
}
vec2 raySample2(){
    if(!rayBlueActive){float u=randomFloat();return vec2(u,randomFloat());}
    uint dimension=rayBlueDimension++;
    uvec2 xy=(rayBluePixel+dimension*uvec2(37u,73u))&uvec2(127u);
    uint slice=(uint(frameNumber())+rayBlueSample*19u+dimension*17u)&63u;
    uint index=(slice*128u+xy.y)*128u+xy.x;
    uint sampleBits=textureAt(int(dataFloat(95).x)+int(index>>2u))[int(index&3u)];
    return (vec2(sampleBits&255u,(sampleBits>>8u)&255u)+0.5)/256.0;
}
float raySample1(){return rayBlueActive?raySample2().x:randomFloat();}
mat3 basis(vec3 n){vec3 t=SafeNormalize(cross(abs(n.z)<.999?vec3(0,0,1):vec3(1,0,0),n));return mat3(t,cross(n,t),n);}
vec3 cosineDirection(vec3 n){vec2 sampleUV=raySample2();float r=sqrt(sampleUV.x),phi=2.0*M_PI*sampleUV.y;return basis(n)*vec3(r*cos(phi),r*sin(phi),sqrt(max(1.0-r*r,0.0)));}
vec3 roughDirection(Surface s,vec3 V){
    if(classicMode()){float cosine=pow(randomFloat(),1.0/(s.classicExponent+1.0)),phi=2.0*M_PI*randomFloat();float sine=sqrt(max(1.0-cosine*cosine,0.0));return reflect(-V,basis(s.N)*vec3(sine*cos(phi),sine*sin(phi),cosine));}
    if(s.r<=.045&&s.aniso<=0.0)return reflect(-V,s.N);
    mat3 frame=mat3(s.T,s.B,s.N);vec3 local=transpose(frame)*V;float alpha=max(s.r*s.r,.001),at=mix(alpha,1.0,s.aniso*s.aniso),ab=alpha;
    vec3 vh=SafeNormalize(vec3(at*local.x,ab*local.y,max(local.z,.00001)));float length2=vh.x*vh.x+vh.y*vh.y;
    vec3 t1=length2>0.0?vec3(-vh.y,vh.x,0)*inversesqrt(length2):vec3(1,0,0),t2=cross(vh,t1);
    vec2 sampleUV=raySample2();float r=sqrt(sampleUV.x),phi=2.0*M_PI*sampleUV.y,x=r*cos(phi),y=r*sin(phi),blend=.5*(1.0+vh.z);
    y=(1.0-blend)*sqrt(max(1.0-x*x,0.0))+blend*y;vec3 nh=x*t1+y*t2+sqrt(max(1.0-x*x-y*y,0.0))*vh;
    vec3 h=frame*SafeNormalize(vec3(at*nh.x,ab*nh.y,max(nh.z,0.0)));return reflect(-V,h);
}
float SpectralIor(float nd,float dispersionValue,int channel){
    if(channel<0||dispersionValue<=0.0)return max(nd,1.0);
    // Two-term Cauchy law, calibrated by dispersionValue = 20 / Abbe number.
    const float lambdaF=.48613,lambdaD=.58756,lambdaC=.65627;
    float wavelength=channel==0?lambdaC:(channel==1?lambdaD:lambdaF);
    float coefficientB=(nd-1.0)*dispersionValue*.05/(1.0/(lambdaF*lambdaF)-1.0/(lambdaC*lambdaC));
    return max(1.0,nd+coefficientB*(1.0/(wavelength*wavelength)-1.0/(lambdaD*lambdaD)));
}
vec3 SafeRefract(vec3 ray,vec3 normal,float eta){float cosine=clamp(dot(-ray,normal),-1.0,1.0);float k=1.0-eta*eta*max(1.0-cosine*cosine,0.0);if(k<0.0)return vec3(0);return SafeNormalize(eta*ray+(eta*cosine-sqrt(max(k,0.0)))*normal);}
// Reshetov, Soupikov, Mark 2010, Consistent Normal Interpolation, Eq. 8.
// Alpha is the conservatively biased maximum vertex/adjacent-face angle.
vec3 ConsistentNormal(vec3 n,vec3 view,float alpha){
    if(alpha<1e-6)return n; // exact planar limit, stable even at grazing incidence
    alpha=clamp(alpha,0.0,1.570796326);float a=alpha*(2.0/M_PI);
    float q=(1.0-a)*(1.0-a)/(1.0+2.0*(1.0-2.0/M_PI)*alpha);
    float b=clamp(dot(view,n),-.999999,1.0),g=1.0+q*(b-1.0);
    float rho=sqrt(max(q*(1.0+g)/max(1.0+b,1e-6),0.0));
    vec3 reflected=(g+rho*b)*n-rho*view;
    return SafeNormalize(view+reflected);
}
vec3 ConsistentGlassNormal(Hit hit,vec3 n,vec3 geometric,vec3 incident){
    float alpha=dot(triangleAt(hit.triangleIndex*16+15).xyz,vec3(1.0-hit.bary.x-hit.bary.y,hit.bary));
    float cosine=clamp(dot(n,geometric),0.0,1.0);
    if(alpha<1e-6&&cosine>.999999)return n;
    if(alpha>1e-6){
        int i=hit.instanceIndex*10;mat3 model=mat3(mat4(instanceAt(i+5),instanceAt(i+6),instanceAt(i+7),instanceAt(i+8)));
        vec3 scales=vec3(length(model[0]),length(model[1]),length(model[2]));
        float condition=max(scales.x,max(scales.y,scales.z))/max(min(scales.x,min(scales.y,scales.z)),1e-8);
        // No trigonometry is needed for the usual uniform-scale static mesh.
        if(condition>1.00001)alpha=2.0*atan(condition*tan(min(alpha,1.570796326)*.5));
    }
    // Deforming meshes use a current geometric bound; perturbed normals add
    // their deviation conservatively to the cached mesh bound.
    if(alpha<1e-6||hasMap(hit,1)){
        float deviation=acos(cosine);
        alpha=max(alpha,deviation*(1.0+.03632*sq(1.0-cosine)));
    }
    return ConsistentNormal(n,-incident,alpha);
}
// Preserve true total internal reflection. If a shading normal puts a nonzero
// transmitted direction on the incident geometric side, find the nearest legal
// normal on the arc to the geometric normal. Only inconsistent rays pay for it.
vec3 GlassRefract(vec3 incident,inout vec3 normal,vec3 geometric,float eta){
    vec3 transmitted=SafeRefract(incident,normal,eta);
    if(dot(transmitted,transmitted)<1e-12||dot(transmitted,geometric)<-1e-6)return transmitted;
    vec3 original=normal;float low=0.0,high=1.0;
    for(int attempt=0;attempt<8;++attempt){float middle=(low+high)*.5;vec3 candidate=SafeNormalize(mix(original,geometric,middle));
        vec3 direction=SafeRefract(incident,candidate,eta);
        if(dot(direction,direction)>1e-12&&dot(direction,geometric)<-1e-6)high=middle;else low=middle;}
    normal=SafeNormalize(mix(original,geometric,high));return SafeRefract(incident,normal,eta);
}
vec3 GlassRayOrigin(vec3 position,vec3 geometric,vec3 direction){
    float epsilon=max(.0002,length(position)*.000004);
    return position+geometric*(dot(direction,geometric)<0.0?-epsilon:epsilon)+direction*.0001;
}

// Sample the projected emitter disk. A zero size follows the original hard ray.
vec2 shadowDisk(){vec2 sampleUV=raySample2();float r=sqrt(sampleUV.x),a=2.0*M_PI*sampleUV.y;return vec2(cos(a),sin(a))*r;}
float sunVisibility(vec3 position,vec3 normal,vec3 direction){float slope=dataFloat(3).x;if(slope>0.0){vec2 disk=shadowDisk()*slope;direction=SafeNormalize(direction+basis(direction)*vec3(disk,0));}return rayVisibility(position,normal,direction,10000.0);}
float localVisibility(vec3 position,vec3 normal,int index){int m=4+index*4;vec3 delta=dataFloat(m).xyz-position;float distance=length(delta),radius=dataFloat(m+3).z;vec3 direction=SafeNormalize(delta);if(radius>0.0){vec2 disk=shadowDisk()*radius;delta+=basis(direction)*vec3(disk,0);distance=length(delta);direction=SafeNormalize(delta);}return rayVisibility(position,normal,direction,max(distance-.0002,0.0));}
vec3 shadeTransmissionTerminal(RaySurface surface,vec3 ray,int samples){
    if(surface.unlit)return surface.s.base+surface.emission;
    Surface s=surface.s;vec3 V=-ray,L=SafeNormalize(sun.xyz),result=vec3(0);
    vec3 contribution=EvaluatePunctual(s,V,L)*previousEye.rgb;
    if(any(greaterThan(contribution,vec3(0)))){
        int count=dataFloat(3).x>0.0?samples:1;float visibility=0.0;
        RAY_LOOP for(int i=0;i<count;++i)visibility+=sunVisibility(surface.position,surface.geometric,L);
        result+=contribution*visibility/float(count);
    }
    RAY_LOOP for(int index=0;index<min(int(textureAt(0).x),16);++index){
        int i=4+index*4;vec4 position=dataFloat(i),color=dataFloat(i+1),direction=dataFloat(i+2),kind=dataFloat(i+3);
        vec3 delta=position.xyz-surface.position;float distance2=max(dot(delta,delta),.000001);vec3 light=SafeNormalize(delta);
        float attenuation=1.0/distance2;
        if(position.w>0.0)attenuation*=sq(clamp(1.0-pow(sqrt(distance2)/position.w,4.0),0.0,1.0));
        if(kind.y>1.5)attenuation*=sq(clamp((dot(-light,direction.xyz)-direction.w)/max(kind.x-direction.w,.000001),0.0,1.0));
        if(attenuation>0.0&&color.a>0.0){
            contribution=EvaluatePunctual(s,V,light)*color.rgb*color.a*attenuation;
            if(any(greaterThan(contribution,vec3(0)))){
                int count=kind.z>0.0?samples:1;float visibility=0.0;
                RAY_LOOP for(int sampleIndex=0;sampleIndex<count;++sampleIndex)visibility+=localVisibility(surface.position,surface.geometric,index);
                result+=contribution*visibility/float(count);
            }
        }
    }
    return result+surfaceEnvironment(surface,V)+surface.emission;
}
// Three quantized visibilities fit exactly into the 24-bit mantissa of a float.
float packShadow(vec3 value){uvec3 q=uvec3(clamp(value,0.0,1.0)*255.0+.5);return float(q.x|(q.y<<8)|(q.z<<16));}
#if defined(PASS_SOFTSHADOWS)
// Spend fresh samples only where a moving caster invalidates shadow history.
bool movingShadowReceiver(vec3 position,vec3 direction,float reach,float radius,float angularRadius){
    int count=clamp(int(dataFloat(70).x),0,12);
    RAY_LOOP for(int region=0;region<count;++region){
        vec3 low=dataFloat(71+region*2).xyz,high=dataFloat(72+region*2).xyz;
        float padding=radius+angularRadius*(distance(position,(low+high)*.5)+length(high-low)*.5);
        low-=vec3(padding);high+=vec3(padding);float begin=0.0,end=reach;
        bool intersects=true;
        for(int axis=0;axis<3;++axis){
            if(direction[axis]==0.0){if(position[axis]<low[axis]||position[axis]>high[axis]){intersects=false;break;}}
            else{float a=(low[axis]-position[axis])/direction[axis],b=(high[axis]-position[axis])/direction[axis];begin=max(begin,min(a,b));end=min(end,max(a,b));if(begin>end){intersects=false;break;}}
        }
        if(intersects)return true;
    }
    return false;
}
void evaluateShadows(ivec2 pixel,ivec2 size,out vec4 first,out vec4 second){
    first=vec4(0);second=vec4(0);vec4 position=inputAt(pixel,0);if(position.a<=0.0)return;
    position.xyz=primaryShadowPosition(pixel,position.xyz);
    vec3 normal=SafeNormalize(inputAt(pixel,2).xyz);randomState=uint(pixel.x)+uint(pixel.y)*uint(size.x)+uint(frameNumber())*9781u+0x735a2d97u;
    beginRaySamples(pixel,64u);
    uint hard=uint(inputAt(pixel,4).a);float value[18];for(int i=0;i<18;++i)value[i]=1.0;
    float solarRadius=dataFloat(3).x;
    if(solarRadius>0.0){
        int count=movingShadowReceiver(position.xyz,SafeNormalize(sun.xyz),10000.0,0.0,solarRadius)?4:1;
        float visibility=0.0;uint dimension=rayBlueDimension;
        RAY_LOOP for(int sampleIndex=0;sampleIndex<count;++sampleIndex){rayBlueDimension=dimension;rayBlueSample=uint(sampleIndex);visibility+=primarySunVisibility(position.xyz,normal,SafeNormalize(sun.xyz));}
        rayBlueDimension=dimension+1u;rayBlueSample=0u;value[0]=visibility/float(count);
    }else value[0]=float(hard>>16)/255.0;
    RAY_LOOP for(int i=0;i<min(int(textureAt(0).x),16);++i){vec4 light=dataFloat(4+i*4),kind=dataFloat(7+i*4);vec3 delta=light.xyz-position.xyz;float distance=length(delta);bool within=light.w<=0.0||distance<light.w;bool cone=kind.y<1.5||dot(-SafeNormalize(delta),dataFloat(6+i*4).xyz)>dataFloat(6+i*4).w;
        if(kind.z>0.0&&within&&cone){
            int count=movingShadowReceiver(position.xyz,SafeNormalize(delta),distance,kind.z,0.0)?4:1;
            float visibility=0.0;uint dimension=rayBlueDimension;
            RAY_LOOP for(int sampleIndex=0;sampleIndex<count;++sampleIndex){rayBlueDimension=dimension;rayBlueSample=uint(sampleIndex);visibility+=localVisibility(position.xyz,normal,i);}
            rayBlueDimension=dimension+1u;rayBlueSample=0u;value[i+1]=visibility/float(count);
        }else value[i+1]=((hard&(1u<<uint(i)))!=0u?1.0:0.0);
    }
    first=vec4(packShadow(vec3(value[0],value[1],value[2])),packShadow(vec3(value[3],value[4],value[5])),packShadow(vec3(value[6],value[7],value[8])),1);
    second=vec4(packShadow(vec3(value[9],value[10],value[11])),packShadow(vec3(value[12],value[13],value[14])),packShadow(vec3(value[15],value[16],value[17])),1);
}
#endif
float averageColor(vec3 value){return dot(value,vec3(.2126,.7152,.0722));}
vec3 absorb(vec3 color,float distance,float attenuationDistance){return attenuationDistance>0.0?exp(log(clamp(color,vec3(.00001),vec3(1)))*distance/attenuationDistance):vec3(1);}
// A separate receiver key and distance accompany transmitted radiance. They
// do not alter path sampling, Fresnel weights, dispersion or the branch budget.
#if defined(PASS_TRANSMISSION)
vec4 transmissionReceiver=vec4(0),transmissionReceiverNormal=vec4(0);vec3 transmissionReceiverAlbedo=vec3(1),transmissionPrimaryRay=vec3(0);float transmissionHitDistance=0.0,transmissionReceiverWeight=-1.0;
uint transmissionBaseKey=1u;bool transmissionFirstHit=false;
#else
const uint transmissionBaseKey=1u;
#endif
uint transmissionKey(uint key,uint value){return (key^value)*16777619u;}
vec3 transmissionVirtualNormal(vec3 normal,vec3 incident){
#if defined(PASS_TRANSMISSION)
    // Transport the receiver frame into the primary view direction. Curved
    // interfaces use conservative receiver validation rather than guessed MVs.
    vec3 a=SafeNormalize(incident),b=transmissionPrimaryRay,k=cross(a,b);float c=dot(a,b);
    if(c<-.9999){vec3 axis=basis(a)[0];return 2.0*axis*dot(axis,normal)-normal;}
    return SafeNormalize(normal+cross(k,normal)+cross(k,cross(k,normal))/max(1.0+c,1e-6));
#else
    return normal;
#endif
}
void recordTransmissionReceiver(vec3 position,float distance,uint key,vec3 weight,vec3 normal,float roughness,vec3 incident,vec3 albedo){
#if defined(PASS_TRANSMISSION)
    float score=max(weight.r,max(weight.g,weight.b));
    if(score>transmissionReceiverWeight){transmissionReceiverAlbedo=albedo;transmissionReceiverWeight=score;transmissionReceiver=vec4(position,float((key&0x00fffffeu)+1u));transmissionHitDistance=min(distance,65504.0);transmissionReceiverNormal=roughness>0.0?vec4(transmissionVirtualNormal(normal,incident),roughness):vec4(0,0,0,-1);}
#endif
}
vec3 tracePathBudgetHit(vec3 origin,vec3 ray,float footprint,float initialIor,vec3 initialAbsorption,float initialDistance,int spectralChannel,bool mirrorPath,bool terminalEnvironment,int bounceBudget,bool supplied,Hit first){
    vec3 result=vec3(0),throughput=vec3(1),mediumColor=initialAbsorption;float mediumDistance=initialDistance,currentIor=initialIor;
    int bounceLimit=clamp(bounceBudget,1,4);RAY_LOOP for(int bounce=0;bounce<4;++bounce){if(bounce>=bounceLimit)break;Hit hit;if(bounce==0&&supplied)hit=first;else if(!trace(origin,ray,hit)){
#if defined(PASS_TRANSMISSION)
            if(bounce==0&&transmissionFirstHit){recordTransmissionReceiver(origin+ray*10000.0,65504.0,transmissionKey(transmissionBaseKey,0xffffffffu),vec3(1),vec3(0),-1.0,ray,vec3(1));transmissionFirstHit=false;}
#endif
            result+=throughput*environmentRadiance(ray,0.0);break;}
        throughput*=absorb(mediumColor,hit.t,mediumDistance);RaySurface surface=loadSurface(hit,origin,ray,footprint+hit.t*.002);
        if(!classicMode()&&surface.s.trans<=.001&&surface.s.r<=.045&&surface.s.aniso<=0.0&&!surface.unlit)
            surface.s.N=ConsistentGlassNormal(hit,surface.s.N,surface.geometric,ray);
#if defined(PASS_TRANSMISSION)
        if(bounce==0&&transmissionFirstHit){recordTransmissionReceiver(surface.position,hit.t,transmissionKey(transmissionBaseKey,uint(hit.instanceIndex+1)),vec3(1),surface.s.N,surface.s.r,ray,surface.s.metal<=.001&&!surface.unlit&&max(surface.emission.r,max(surface.emission.g,surface.emission.b))<=0.0?surface.s.base:vec3(1));transmissionFirstHit=false;}
#endif
        if(surface.alphaMode>1.5&&randomFloat()>surface.alpha){origin=surface.position+ray*.0003;continue;}
        bool terminal=bounce==bounceLimit-1||(mirrorPath&&surface.s.trans<=.001&&(surface.s.metal<.95||surface.s.r>.045));
        result+=throughput*shadeSurface(surface,ray,terminal&&terminalEnvironment);if(surface.unlit||terminal)break;
        Surface s=surface.s;vec3 V=-ray,F=classicMode()?vec3(clamp(s.classicSpec,0.0,1.0)):Fresnel(s,max(dot(s.N,V),0.0));float coatF=s.coat*F_Schlick(.04,max(dot(s.C,V),0.0));
        vec3 kd=(1.0-F)*(1.0-s.metal)*(1.0-s.trans)*s.base*(1.0-s.dt)*(1.0-coatF);
        vec3 kt=(1.0-F)*(1.0-s.metal)*s.trans*s.base*(1.0-coatF),ks=F*(1.0-coatF)+vec3(coatF);
        if(classicMode())kd=s.base*s.classicDiffuse;
        float pd=max(averageColor(kd),0.0),pt=max(averageColor(kt),0.0),ps=max(averageColor(ks),0.0),total=pd+pt+ps;
        if(total<.00001)break;pd/=total;pt/=total;ps/=total;float event=randomFloat();
        if(event<pt){float target=surface.front?surface.ior:1.0;if(spectralChannel>=0&&surface.front)target=SpectralIor(target,surface.dispersion,spectralChannel);
            vec3 refracted=SafeRefract(ray,s.N,currentIor/target);if(dot(refracted,refracted)<1e-12){ray=SafeNormalize(reflect(ray,s.N));throughput*=kt/max(pt,.00001);}else{ray=SafeNormalize(refracted);throughput*=kt/max(pt,.00001);currentIor=target;mediumColor=surface.front?surface.attenuation:vec3(1);mediumDistance=surface.front?surface.attenuationDistance:0.0;}
        }else if(event<pt+ps){if(coatF>0.0&&randomFloat()<coatF/max(averageColor(ks),.00001)){s.N=s.C;s.r=s.coatR;s.aniso=0.0;mat3 frame=basis(s.N);s.T=frame[0];s.B=frame[1];}
            ray=roughDirection(s,V);if(s.retro>0.0)ray=SafeNormalize(mix(ray,V,s.retro));float nv=max(dot(s.N,V),.00001),nl=max(dot(s.N,ray),0.0);float a2=pow(s.r,4.0);throughput*=ks/max(ps,.00001)*(classicMode()?1.0:GeometryGGX(nl,a2));if(nl<=0.0)break;
        }else {ray=cosineDirection(s.N);throughput*=kd/max(pd,.00001);}
        if(dot(ray,surface.geometric)<=0.0&&event>=pt)break;
        origin=surface.position+surface.geometric*sign(dot(ray,surface.geometric))*max(.0002,length(surface.position)*.000004)+ray*.0001;
        footprint*=1.5; // The bounded path does not need roulette.
    }
    return max(result,vec3(0));
}

vec3 tracePathBudget(vec3 origin,vec3 ray,float footprint,float initialIor,vec3 initialAbsorption,float initialDistance,int spectralChannel,bool mirrorPath,bool terminalEnvironment,int bounceBudget){
    return tracePathBudgetHit(origin,ray,footprint,initialIor,initialAbsorption,initialDistance,spectralChannel,mirrorPath,terminalEnvironment,bounceBudget,false,Hit(0.0,0,0,vec2(0)));
}
vec3 tracePath(vec3 origin,vec3 ray,float footprint,float initialIor,vec3 initialAbsorption,float initialDistance,int spectralChannel,bool mirrorPath,bool terminalEnvironment){
    return tracePathBudget(origin,ray,footprint,initialIor,initialAbsorption,initialDistance,spectralChannel,mirrorPath,terminalEnvironment,int(dataFloat(68).y));
}
float dielectricReflectance(float cosine,float incident,float transmitted){
    if(abs(incident-transmitted)<1e-6)return 0.0;
    float eta=incident/transmitted,k=1.0-eta*eta*max(1.0-cosine*cosine,0.0);if(k<=0.0)return 1.0;
    float ct=sqrt(k),rs=(incident*cosine-transmitted*ct)/max(incident*cosine+transmitted*ct,1e-8),rp=(transmitted*cosine-incident*ct)/max(transmitted*cosine+incident*ct,1e-8);
    return clamp(.5*(rs*rs+rp*rp),0.0,1.0);
}
int transmissionBranchSamples(int samples,vec3 throughput){
    if(dataFloat(68).z<.5||dataFloat(68).w<.5)return samples;
    float weight=clamp(max(throughput.r,max(throughput.g,throughput.b)),0.0,1.0);
    return clamp(int(ceil(float(samples)*sqrt(weight))),1,samples);
}
// The dominant transmission owns its receiver guide. One weighted reflected
// representative replaces the branch queue; both continuations are bounded.
// Only replace internal intersection when current inflated world bounds are
// isolated. Contact/overlap still uses scene traversal and its medium handling.
// After leaving the solid the caller has no active medium and traces the scene.
bool convexTransmissionHit(vec3 origin,vec3 ray,int instance,out Hit hit){
    if(instance<0)return false;
    vec4 geometry=instanceAt(instance*10+4);int count=int(geometry.y),offset=int(geometry.z);
    if(geometry.x>=0.0||count<4||dataFloat(offset+count).x<0.0)return false;
    mat4 inverse=instanceInverse(instance);vec3 o=(inverse*vec4(origin,1)).xyz,d=(inverse*vec4(ray,0)).xyz;
    float distance=10000.0;int facet=-1;
    RAY_LOOP for(int index=0;index<count;++index){
        vec4 plane=dataFloat(offset+index);float remaining=plane.w-dot(plane.xyz,o);
        if(remaining<0.0)return false;
        float denominator=dot(plane.xyz,d);if(denominator<=1e-12)continue;
        float t=remaining/denominator;if(t>.0001&&t<distance){distance=t;facet=index;}
    }
    if(facet<0)return false;
    vec4 range=dataFloat(offset+count+facet);int base=int(instanceAt(instance*10+9).z);bool found=false;hit.t=10000.0;
    RAY_LOOP for(int index=0;index<int(range.y);++index){
        int triangle=base+int(dataFloat(offset+count+int(range.x)+index).x),p=triangle*16;
        vec3 a=triangleAt(p).xyz,e=triangleAt(p+1).xyz-a,f=triangleAt(p+2).xyz-a,q=cross(d,f);float determinant=dot(e,q);
        if(abs(determinant)<1e-8)continue;
        vec3 delta=o-a;float u=dot(delta,q)/determinant;vec3 r=cross(delta,e);float v=dot(d,r)/determinant,t=dot(f,r)/determinant;
        if(u<-.000001||v<-.000001||u+v>1.000001||t<=.0001||t>=hit.t)continue;
        hit.t=t;hit.instanceIndex=instance;hit.triangleIndex=triangle;hit.bary=max(vec2(u,v),vec2(0));hit.bary/=max(1.0,hit.bary.x+hit.bary.y);found=true;
    }
    return found;
}
float glassMediumIor(int material,int channel){if(material<0)return 1.0;float value=max(dataFloat(material+4).w,1.0);return channel>=0?SpectralIor(value,dataFloat(material+6).y,channel):value;}
vec4 glassMediumAbsorption(int material){return material>=0?dataFloat(material+5):vec4(1,1,1,0);}
vec3 traceGlassTransmission(vec3 origin,vec3 ray,float footprint,float initialIor,vec3 initialAbsorption,float initialDistance,int spectralChannel,int initialInstance,int initialMaterial){
    // The primary glass reflection remains a separate deterministic pass. Sample
    // only the subsequent internal reflection/transmission events by Fresnel.
    // Event probability cancels its branch weight; no branch pool or copies.
    vec3 result=vec3(0),throughput=vec3(1),mediumColor=initialAbsorption;
    float currentIor=initialIor,mediumDistance=initialDistance,pathLength=0.0;uint pathKey=transmissionBaseKey;
    ivec2 activeMedia[65];int activeCount=initialInstance>=0&&initialIor>1.0?1:0;
    if(activeCount>0)activeMedia[0]=ivec2(initialInstance,initialMaterial);
    ivec2 reflectedMedia[65];int reflectedCount=0;float reflectedTotal=0.0;
    vec3 reflectedOrigin=vec3(0),reflectedRay=vec3(0),reflectedWeight=vec3(0),reflectedColor=vec3(1);
    float reflectedIor=1.0,reflectedDistance=0.0,reflectedLength=0.0;uint reflectedKey=1u;
    // Keep the dominant transmission and its receiver deterministic. A weighted
    // representative carries the sum of reflected contributions; only its tail
    // uses stochastic Fresnel continuation. This avoids duplicating every path.
    RAY_LOOP for(int phase=0;phase<2;++phase){
        if(phase==1){
            if(reflectedTotal<=0.0)break;
            origin=reflectedOrigin;ray=reflectedRay;throughput=reflectedWeight*reflectedTotal;
            currentIor=reflectedIor;mediumDistance=reflectedDistance;mediumColor=reflectedColor;
            pathLength=reflectedLength;pathKey=reflectedKey;activeCount=reflectedCount;
            for(int medium=0;medium<activeCount;++medium)activeMedia[medium]=reflectedMedia[medium];
        }
    RAY_LOOP for(int segment=0;segment<128;++segment){
        Hit hit;int internal=activeCount>0?activeMedia[activeCount-1].x:-1;if(!convexTransmissionHit(origin,ray,internal,hit)&&!trace(origin,ray,hit)){if(phase==0)recordTransmissionReceiver(origin+ray*10000.0,65504.0,transmissionKey(pathKey,0xffffffffu),throughput,vec3(0),-1.0,ray,vec3(1));result+=throughput*environmentRadiance(ray,0.0);break;}
        pathLength+=hit.t;
        RaySurface surface=loadSurface(hit,origin,ray,footprint+hit.t*.002);if(surface.s.trans>.001&&surface.s.r<=.12&&!surface.unlit)surface.s.N=ConsistentGlassNormal(hit,surface.s.N,surface.geometric,ray);Surface s=surface.s;
        bool smoothGlass=s.trans>=.999&&s.metal<=.001&&s.r<=.12&&s.coat<=.001&&s.scatterWeight<=.001&&surface.alphaMode<1.5&&!surface.unlit;
        // Select the receiver first, then shade through one shared call site.
        // Keep contact absorption and the supplied-hit footprint unchanged.
        Hit receiverHit=hit;vec3 receiverOrigin=origin;bool contactReceiver=false;int contactMedium=-1,contactLeaving=-1,contactMaterial=-1;float contactIor=1.0;
        if(smoothGlass){
            throughput*=absorb(mediumColor,hit.t,mediumDistance);
            float contactEpsilon=max(.0002,length(surface.position)*.000004);
            if(!surface.front||currentIor>1.0){
                vec3 contactOrigin=surface.position-ray*(contactEpsilon*4.0);Hit contact;
                if(contactTrace(contactOrigin,ray,contactEpsilon*8.0,hit.instanceIndex,contact)){
                    RaySurface receiver=loadSurface(contact,contactOrigin,ray,footprint);
                    float neighborIor=spectralChannel>=0?SpectralIor(receiver.ior,receiver.dispersion,spectralChannel):receiver.ior;
                    bool receiverActive=false;
                    for(int medium=0;medium<activeCount;++medium)if(activeMedia[medium].x==contact.instanceIndex){receiverActive=true;break;}
                    bool overlappingExit=surface.front&&!receiver.front&&receiverActive&&dot(receiver.position-surface.position,ray)>=0.0;
                    // Only numerically coincident interfaces use direct handoff;
                    // a real air gap retains its two physical boundaries.
                    if(receiver.front!=surface.front&&!receiver.unlit&&receiver.alphaMode<1.5&&receiver.s.trans>=.999&&receiver.s.metal<=.001&&receiver.s.r<=.12&&receiver.s.coat<=.001&&receiver.s.scatterWeight<=.001&&abs(neighborIor-currentIor)<1e-6&&dot(receiver.geometric,surface.geometric)>.9999&&(overlappingExit||distance(receiver.position,surface.position)<=max(.000001,length(surface.position)*.0000002))){
                        if(surface.front)contactLeaving=contact.instanceIndex;else{contactMedium=contact.instanceIndex;contactMaterial=materialIndex(contact);contactIor=neighborIor;}
                    }
                    if(!surface.front&&receiver.alphaMode<.5&&receiver.s.trans<=.001){
                        surface=receiver;s=surface.s;receiverHit=contact;receiverOrigin=contactOrigin;contactReceiver=true;
                    }
                }
            }
        }
        if(!smoothGlass||contactReceiver){
            if(phase==0)recordTransmissionReceiver(surface.position,pathLength,transmissionKey(pathKey,uint(receiverHit.instanceIndex+1)),throughput,s.N,s.r,ray,s.metal<=.001&&!surface.unlit&&max(surface.emission.r,max(surface.emission.g,surface.emission.b))<=0.0?s.base:vec3(1));
            int opaqueBudget=max(int(dataFloat(68).y)-1,1),samples=transmissionBranchSamples(opaqueBudget>1||dataFloat(69).z>13.5?clamp(int(dataFloat(68).x),1,32):1,throughput);vec3 incoming=vec3(0);
            if(opaqueBudget==1&&surface.alphaMode<.5&&s.trans<=.001){
                vec3 attenuation=contactReceiver?vec3(1):absorb(mediumColor,hit.t,mediumDistance);
                incoming=attenuation*shadeTransmissionTerminal(surface,ray,samples);
            }else{
                vec3 absorption=contactReceiver?vec3(1):mediumColor;float distance=contactReceiver?0.0:mediumDistance;
                RAY_LOOP for(int sampleIndex=0;sampleIndex<samples;++sampleIndex)incoming+=tracePathBudgetHit(receiverOrigin,ray,footprint,currentIor,absorption,distance,spectralChannel,false,true,opaqueBudget,true,receiverHit);
                incoming/=float(samples);
            }
            result+=throughput*incoming;break;
        }
        int currentIndex=-1;for(int medium=0;medium<activeCount;++medium)if(activeMedia[medium].x==hit.instanceIndex){currentIndex=medium;break;}
        int targetIndex=activeCount-1;if(targetIndex==currentIndex)--targetIndex;
        int targetMaterial=targetIndex>=0?activeMedia[targetIndex].y:-1;
        bool recovered=false;int recoveredCount=0;bool currentKnown=currentIndex>=0;
        if(!surface.front&&(!currentKnown||(targetMaterial<0&&contactMedium<0&&dot(SafeRefract(ray,s.N,currentIor),SafeRefract(ray,s.N,currentIor))<1e-12))){
            // Recover a missed entry only from a back-facing exit of another
            // closed solid. A nearby front-facing glass remains an air gap.
            int nextId=contactMedium,nextMaterial=contactMaterial;
            if(nextId<0){
                vec3 probeOrigin=surface.position;Hit enclosing;
                if(contactTrace(probeOrigin,ray,10000.0,hit.instanceIndex,enclosing)){
                    RaySurface other=loadSurface(enclosing,probeOrigin,ray,footprint);
                    if(!other.front&&!other.unlit&&other.alphaMode<1.5&&other.s.trans>=.999&&other.s.metal<=.001&&other.s.r<=.12&&other.s.coat<=.001&&other.s.scatterWeight<=.001){nextId=enclosing.instanceIndex;nextMaterial=materialIndex(enclosing);}
                }
            }
            if(!currentKnown||nextId>=0){
                recovered=true;activeCount=0;
                if(nextId>=0)activeMedia[activeCount++]=ivec2(nextId,nextMaterial);
                recoveredCount=activeCount;activeMedia[activeCount++]=ivec2(hit.instanceIndex,materialIndex(hit));
                currentIor=glassMediumIor(materialIndex(hit),spectralChannel);targetMaterial=nextMaterial;contactMedium=contactLeaving=-1;
            }
        }
        float target=surface.front?surface.ior:(contactMedium>=0?contactIor:glassMediumIor(targetMaterial,spectralChannel));
        if(spectralChannel>=0&&surface.front)target=SpectralIor(target,surface.dispersion,spectralChannel);
        vec3 refracted=GlassRefract(ray,s.N,surface.geometric,currentIor/target);
        float f=dielectricReflectance(clamp(dot(-ray,s.N),0.0,1.0),currentIor,target);
        vec3 reflected=SafeNormalize(reflect(ray,s.N));
        bool totalInternalReflection=dot(refracted,refracted)<1e-12;
        if(phase==0&&!totalInternalReflection&&f>0.0){
            vec3 weight=throughput*f;float importance=max(weight.r,max(weight.g,weight.b));
            reflectedTotal+=importance;
            if(importance>0.0&&randomFloat()<importance/reflectedTotal){
                reflectedOrigin=GlassRayOrigin(surface.position,surface.geometric,reflected);reflectedRay=reflected;
                reflectedWeight=weight/importance;reflectedIor=currentIor;reflectedDistance=mediumDistance;reflectedColor=mediumColor;
                reflectedLength=pathLength;reflectedKey=transmissionKey(pathKey,uint(hit.instanceIndex+1)*4u+2u);reflectedCount=activeCount;
                for(int medium=0;medium<activeCount;++medium)reflectedMedia[medium]=activeMedia[medium];
            }
        }
        bool reflectEvent=totalInternalReflection||(phase==1&&f>0.0&&randomFloat()<f);
        if(reflectEvent){pathKey=transmissionKey(pathKey,uint(hit.instanceIndex+1)*4u+1u);ray=reflected;origin=GlassRayOrigin(surface.position,surface.geometric,ray);continue;}
        pathKey=transmissionKey(pathKey,uint(hit.instanceIndex+1)*4u+3u);
        throughput*=(phase==0?1.0-f:1.0)*(surface.front?s.base*s.trans:vec3(1));
        if(max(throughput.r,max(throughput.g,throughput.b))<.0005)break;
        if(recovered)activeCount=recoveredCount;
        else{
            if(surface.front){if(currentIndex>=0)activeMedia[currentIndex].y=materialIndex(hit);else if(activeCount<65)activeMedia[activeCount++]=ivec2(hit.instanceIndex,materialIndex(hit));}
            else if(currentIndex>=0){for(int medium=currentIndex+1;medium<activeCount;++medium)activeMedia[medium-1]=activeMedia[medium];--activeCount;}
            if(contactLeaving>=0){for(int medium=0;medium<activeCount;++medium)if(activeMedia[medium].x==contactLeaving){for(int next=medium+1;next<activeCount;++next)activeMedia[next-1]=activeMedia[next];--activeCount;break;}}
            if(contactMedium>=0){bool present=false;for(int medium=0;medium<activeCount;++medium)if(activeMedia[medium].x==contactMedium){present=true;break;}if(!present&&activeCount<65)activeMedia[activeCount++]=ivec2(contactMedium,contactMaterial);}
        }
        vec4 activeAbsorption=glassMediumAbsorption(activeCount>0?activeMedia[activeCount-1].y:-1);
        ray=refracted;currentIor=target;mediumColor=activeAbsorption.rgb;mediumDistance=activeAbsorption.w;
        origin=GlassRayOrigin(surface.position,surface.geometric,ray);
    }
    }
    return max(result,vec3(0));
}


// Weighted reservoir resampling adapted from RobotTraining_Physx.
// Keep a direction and random seed, not stale lighting: every reused candidate
// is evaluated again against the current acceleration structure and material.
vec3 candidateLighting(vec3 origin,vec3 normal,vec3 geometric,vec4 candidate,float footprint){
    float cosine=max(dot(normal,candidate.xyz),0.0);if(cosine<=0.0||dot(geometric,candidate.xyz)<=0.0)return vec3(0);
    randomState=uint(candidate.w);Hit hit;vec3 incoming;
    if(trace(origin,candidate.xyz,hit))incoming=shadeSurface(loadSurface(hit,origin,candidate.xyz,footprint+hit.t*.002),candidate.xyz,false);
    else incoming=environmentRadiance(candidate.xyz,0.0);
    return incoming*(cosine/M_PI);
}
float targetValue(vec3 color,vec3 diffuseWeight){return max(averageColor(color*diffuseWeight),.001);}
vec3 resampledDiffuse(ivec2 pixel,ivec2 size,Hit primary,Surface surface,vec3 geometric,vec3 position,vec3 origin,float footprint,out vec4 selected,out vec4 weights){
    selected=vec4(0);weights=vec4(0);
    if(surface.metal>=.99)return cubeSample(int(textureAt(0).y),surface.N,0.0)*dataFloat(2).x;
    vec3 diffuseWeight=surface.base*(1.0-surface.metal)*(1.0-surface.trans);
    vec4 historicalSample=vec4(0),historicalWeight=vec4(0);
    vec4 projected=previousVP*vec4(position,1);vec2 uv=projected.xy/max(projected.w,1e-20)*.5+.5;
    float compatibilitySum=0.0;
    if(canReuse()&&dataFloat(68).z>.5&&projected.w>0.0&&all(greaterThanEqual(uv,vec2(0)))&&all(lessThan(uv,vec2(1)))){
        ivec2 center=ivec2(uv*vec2(size));
        RAY_LOOP for(int i=0;i<5;++i){float angle=2.0*M_PI*(float(i)*.61803399+randomFloat());ivec2 q=center+(i==0?ivec2(0):ivec2(round(vec2(cos(angle),sin(angle))*3.0)));
            if(any(lessThan(q,ivec2(0)))||any(greaterThanEqual(q,size)))continue;
            vec4 oldPosition=inputAt(q,10),oldNormal=inputAt(q,11),w=inputAt(q,9);
            if(oldPosition.a<=0.0||w.y<1.0||w.x<=0.0||abs(w.z-float(materialIndex(primary)+1))>.1||abs(w.w-float(primary.instanceIndex+1))>.1||dot(oldNormal.xyz,surface.N)<.95||abs(oldNormal.w-surface.r)>.05)continue;
            float tolerance=max(.015,length(position-eye.xyz)*.003);vec3 delta=oldPosition.xyz-position;
            if(abs(dot(surface.N,delta))>tolerance||length(delta)>tolerance*4.0)continue;
            float compatibility=pow(max(dot(oldNormal.xyz,surface.N),0.0),8.0)*exp(-length(delta)/tolerance);
            compatibilitySum+=compatibility;
            if(randomFloat()*compatibilitySum<compatibility){historicalSample=inputAt(q,8);historicalWeight=w;}
        }
    }
    // The reference doubles fresh candidates after disocclusion. These are
    // one-secondary-hit candidates, not ten complete multi-bounce paths.
    int configuredSamples=clamp(int(dataFloat(68).x),1,32);int freshCount=historicalWeight.y>=1.0?configuredSamples:configuredSamples*2;
    vec3 selectedColor=vec3(0);float sum=0.0,count=0.0;
    RAY_LOOP for(int i=0;i<freshCount+1;++i){bool fromHistory=i==freshCount;if(fromHistory&&historicalWeight.y<1.0)break;
        vec4 candidate=historicalSample;
        if(!fromHistory){float z=1.0-2.0*randomFloat(),phi=2.0*M_PI*randomFloat();vec3 direction=vec3(sqrt(max(0.0,1.0-z*z))*cos(phi),z,sqrt(max(0.0,1.0-z*z))*sin(phi));if(randomFloat()<.9)direction=cosineDirection(surface.N);candidate=vec4(direction,floor(randomFloat()*16777215.0));}
        uint savedState=randomState;vec3 color=candidateLighting(origin,surface.N,geometric,candidate,footprint);randomState=savedState;
        float motion=length(uv*vec2(size)-(vec2(pixel)+.5));float m=fromHistory?min(historicalWeight.y,mix(8.0,2.0,clamp(motion*.5,0.0,1.0))):1.0;
        float proposal=.9*max(dot(surface.N,candidate.xyz),0.0)/M_PI+.1/(4.0*M_PI);
        float w=targetValue(color,diffuseWeight)*(fromHistory?historicalWeight.x*m:1.0/proposal);
        sum+=w;count+=m;if(randomFloat()*sum<w){selected=candidate;selectedColor=color;}
    }
    float weight=sum/max(count*targetValue(selectedColor,diffuseWeight),1e-8);
    weights=vec4(weight,count,float(materialIndex(primary)+1),float(primary.instanceIndex+1));
    // Use cheap one-hit estimates to select a direction. Only the selected
    // direction traces a full indirect path, with no terminal IBL approximation.
    if(int(dataFloat(68).y)>1){
        float cosine=max(dot(surface.N,selected.xyz),0.0);
        if(cosine<=0.0||dot(geometric,selected.xyz)<=0.0)return vec3(0);
        randomState=uint(selected.w);
        selectedColor=tracePath(origin,selected.xyz,footprint,1.0,vec3(1),0.0,-1,false,false)*(cosine/M_PI);
    }
    return selectedColor*weight;
}
uint directVisibility(vec3 position,vec3 geometric){
    // The dedicated soft-shadow pass replaces these bits for area lights.
    // Keep hard visibility for all lights that do not run a soft query.
    bool softPass=dataFloat(69).z>13.5;
    float sunVisible=softPass&&dataFloat(3).x>0.0?1.0:rayVisibilityPolicy(position,geometric,SafeNormalize(sun.xyz),10000.0,clamp(unpackHalf2x16(textureAt(70).w).x,0.0,1.0));
    uint visibility=uint(clamp(sunVisible,0.0,1.0)*255.0+.5)<<16;
    RAY_LOOP for(int i=0;i<min(int(textureAt(0).x),16);++i){
        vec4 light=dataFloat(4+i*4),kind=dataFloat(7+i*4);
        vec3 delta=light.xyz-position;float distance=length(delta);
        bool within=light.w<=0.0||distance<light.w;
        bool cone=kind.y<1.5||dot(-SafeNormalize(delta),dataFloat(6+i*4).xyz)>dataFloat(6+i*4).w;
        bool softLight=softPass&&kind.z>0.0&&within&&cone;
        if(softLight||rayVisibility(position,geometric,SafeNormalize(delta),distance)>.5)visibility|=1u<<uint(i);
    }
    return visibility;
}
void evaluateRays(ivec2 pixel,ivec2 size,out vec4 reflected,out vec4 lighting,out vec4 transmitted,out vec4 reservoir,out vec4 reservoirWeight){
    reflected=vec4(0);lighting=vec4(0);transmitted=vec4(0);reservoir=vec4(0);reservoirWeight=vec4(0);
    vec4 position=inputAt(pixel,0);if(position.a<=0.0)return;
    uint flags=uint(inputAt(pixel,2).a+.5)-1u;
    if((flags&2u)!=0u)return; // Primary unlit surfaces do not consume ray lighting.
#if defined(PASS_TRANSMISSION)
    if((flags&1u)==0u)return;
#endif
    randomState=uint(pixel.x)+uint(pixel.y)*uint(size.x)+uint(frameNumber())*9781u+1u;
#if !defined(PASS_TRANSMISSION)
    beginRaySamples(pixel,32u);
#endif
#if defined(PASS_REFLECTION)
    // The compositor already replaces these broad dielectric reflections with
    // current GI. Skip primary material recovery as well, but keep each pixel's
    // direct-light visibility; other materials follow the full tracing path.
    vec3 roughGeometric=inputAt(pixel,2).xyz;
    if(dataFloat(95).z>.5&&(flags&4u)!=0u&&inputAt(pixel,1).w>=.75&&dot(roughGeometric,roughGeometric)>.5){
        reflected=vec4(0,0,0,1);
        lighting.a=float(directVisibility(primaryShadowPosition(pixel,position.xyz),SafeNormalize(roughGeometric)));
        return;
    }
#endif
    vec3 cameraRay=SafeNormalize(position.xyz-eye.xyz);
    // Rasterization already chose the visible surface. Recover its material
    // locally so culled geometry between the camera and this pixel cannot mask it.
    vec3 primaryOrigin=position.xyz-cameraRay*max(.001,length(position.xyz)*.00001);
    // The raster input already passed alpha testing at its screen-space LOD.
    // Re-testing alpha here at a different LOD can reject the visible leaf/chain
    // and turn a valid raster pixel into an invalid lighting sample.
    // Recover only the local geometric hit; the position check below verifies it.
    Hit primary;if(!rawTrace(primaryOrigin,cameraRay,max(.01,length(position.xyz)*.0001),primary))return;
    RaySurface surface=loadSurface(primary,primaryOrigin,cameraRay,.0001);if(distance(surface.position,position.xyz)>max(length(position.xyz)*.0001,.003))return;
    Surface s=surface.s;vec3 V=-cameraRay;s.N=SafeNormalize(inputAt(pixel,1).xyz);s.r=inputAt(pixel,1).w;
#if defined(PASS_REFLECTION) || defined(PASS_TRANSMISSION)
    bool consistentInterface=s.trans>.001&&s.r<=.12;
#if defined(PASS_REFLECTION)
    // Delta opaque reflection needs the same geometric consistency as glass.
    // Interpolated smooth normals can otherwise reflect into the source mesh.
    consistentInterface=consistentInterface||(!classicMode()&&s.r<=.045&&s.aniso<=0.0);
#endif
    if(consistentInterface&&!surface.unlit)s.N=ConsistentGlassNormal(primary,s.N,surface.geometric,cameraRay);
#endif
    mat3 frame=basis(s.N);if(s.aniso<=0.0){s.T=frame[0];s.B=frame[1];}else{s.T=SafeNormalize(s.T-s.N*dot(s.N,s.T));s.B=SafeNormalize(cross(s.N,s.T));}
    vec3 geometric=SafeNormalize(inputAt(pixel,2).xyz);if(dot(geometric,geometric)<.5)geometric=surface.geometric;
    float epsilon=max(.0002,length(position.xyz)*.000004);vec3 origin=position.xyz+geometric*epsilon;
    vec4 neighbor=inputAt(clamp(pixel+ivec2(1,0),ivec2(0),size-1),0);float footprint=neighbor.a>0.0?clamp(distance(neighbor.xyz,position.xyz),.0001,.1):.0001;
#if defined(PASS_INDIRECT)
    randomState+=0x9e3779b9u;
    vec3 diffuse=resampledDiffuse(pixel,size,primary,s,geometric,position.xyz,origin,footprint,reservoir,reservoirWeight);
    lighting=vec4(diffuse,inputAt(pixel,4).a);
#elif defined(PASS_TRANSMISSION)
    if(s.trans<=0.0)return;transmissionBaseKey=transmissionKey(2166136261u,uint(primary.instanceIndex+1));transmissionPrimaryRay=cameraRay;vec3 transmission=vec3(0);int channels=surface.dispersion>0.0?3:1;uint transmissionState=randomState;
    vec3 receiverSum=vec3(0);float receiverCount=0.0,receiverDistanceSum=0.0,normalCount=0.0,roughnessSum=0.0;vec3 receiverNormalSum=vec3(0),receiverAlbedo=vec3(1);uint receiverKey=2166136261u;
    RAY_LOOP for(int c=0;c<channels;++c){randomState=transmissionState;int channel=surface.dispersion>0.0?c:-1;
        transmissionReceiver=vec4(0);transmissionReceiverNormal=vec4(0);transmissionReceiverAlbedo=vec3(1);transmissionHitDistance=0.0;transmissionReceiverWeight=-1.0;
        float ior=SpectralIor(surface.ior,surface.dispersion,channel);
        vec3 interfaceNormal=s.N;vec3 ray=GlassRefract(-V,interfaceNormal,geometric,surface.front?1.0/ior:ior);if(dot(ray,ray)<1e-12){receiverKey=transmissionKey(receiverKey,0u);continue;}
        vec3 absorption=surface.front?surface.attenuation:vec3(1);float absorptionDistance=surface.front?surface.attenuationDistance:0.0;
        bool smoothGlass=s.trans>=.999&&s.metal<=.001&&s.r<=.12&&s.coat<=.001&&s.scatterWeight<=.001&&surface.alphaMode<1.5;
        vec3 value=vec3(0);int samples=smoothGlass?1:clamp(int(dataFloat(68).x),1,32);
        RAY_LOOP for(int sampleIndex=0;sampleIndex<samples;++sampleIndex){
            transmissionFirstHit=!smoothGlass;
            value+=smoothGlass?traceGlassTransmission(GlassRayOrigin(position.xyz,geometric,ray),ray,footprint,surface.front?ior:1.0,absorption,absorptionDistance,channel,primary.instanceIndex,materialIndex(primary)):tracePath(GlassRayOrigin(position.xyz,geometric,ray),ray,footprint,surface.front?ior:1.0,absorption,absorptionDistance,channel,false,true);
        }
        value/=float(samples);
        receiverKey=transmissionKey(receiverKey,uint(transmissionReceiver.a));
        if(transmissionReceiver.a>0.0){receiverSum+=transmissionReceiver.xyz;receiverDistanceSum+=transmissionHitDistance;receiverCount+=1.0;if(transmissionReceiverNormal.w>0.0){receiverNormalSum+=transmissionReceiverNormal.xyz;roughnessSum+=transmissionReceiverNormal.w;normalCount+=1.0;}}
        if(channel<0)receiverAlbedo=transmissionReceiverAlbedo;else receiverAlbedo[channel]=transmissionReceiverAlbedo[channel];
        if(channel<0)transmission+=value;else if(channel==0)transmission.r+=value.r;else if(channel==1)transmission.g+=value.g;else transmission.b+=value.b;
    }
    // All spectral receiver routes participate in history validation, including
    // zero/TIR channels. Stable dispersion can converge without conflating RGB paths.
    transmissionReceiver=receiverCount>0.0?vec4(receiverSum/receiverCount,float((receiverKey&0x00fffffeu)+1u)):vec4(0);
    transmissionHitDistance=receiverCount>0.0?receiverDistanceSum/receiverCount:0.0;
    transmissionReceiverNormal=normalCount>0.0&&normalCount==receiverCount&&dot(receiverNormalSum,receiverNormalSum)>1e-8?vec4(SafeNormalize(receiverNormalSum),roughnessSum/normalCount):vec4(0,0,0,-1);
    if(transmissionReceiverNormal.w>0.0){
        // Octahedral normal leaves one component for exact 24-bit albedo.
        // Filter lighting independently of receiver texture, then remodulate.
        vec3 n=transmissionReceiverNormal.xyz;n/=abs(n.x)+abs(n.y)+abs(n.z);
        vec2 oct=n.z>=0.0?n.xy:(1.0-abs(n.yx))*mix(vec2(-1),vec2(1),greaterThanEqual(n.xy,vec2(0)));
        uvec3 albedo=uvec3(round(clamp(receiverAlbedo,vec3(.04),vec3(1))*255.0));
        transmissionReceiverNormal.xyz=vec3(oct*.5+.5,float(albedo.r|(albedo.g<<8)|(albedo.b<<16)));
    }
    transmitted=vec4(transmission,1.0+transmissionHitDistance);
#else
    // High roughness uses current-frame, denoised GI in the PBR compositor.
    // Keep primary material recovery and visibility queries for direct lighting.
    bool sharedRoughReflection=dataFloat(95).z>.5&&(flags&4u)!=0u&&s.r>=.75;
    vec3 reflection=vec3(0);float reflectionDistance=0.0;
    if(!sharedRoughReflection){
        vec3 ray=roughDirection(s,V);if(s.retro>0.0)ray=SafeNormalize(mix(ray,V,s.retro));
        if(dot(ray,geometric)>0.0){
            Hit first;vec3 start=origin+ray*epsilon;
            if(trace(start,ray,first)){
                reflectionDistance=min(first.t,65504.0);
                reflection=tracePathBudgetHit(start,ray,footprint,1.0,vec3(1),0.0,-1,s.r<=.045&&s.aniso<=0.0,true,int(dataFloat(68).y),true,first);
            }else{reflection=environmentRadiance(ray,0.0);reflectionDistance=65504.0;}
        }
    }
    // A>=1 retains the validity contract; A-1 is the actual reflection hit distance.
    reflected=vec4(reflection,1.0+reflectionDistance);
    lighting.a=float(directVisibility(primaryShadowPosition(pixel,position.xyz),geometric));
#endif
}
void main(){
#if defined(HARDWARE_RAY_QUERY)
    ivec2 pixel=ivec2(gl_GlobalInvocationID.xy),size=dimensions.xy;if(any(greaterThanEqual(pixel,size)))return;
#if defined(PASS_SOFTSHADOWS)
    vec4 first,second;evaluateShadows(pixel,size,first,second);imageStore(surfaces,ivec3(pixel,13),first);imageStore(surfaces,ivec3(pixel,14),second);return;
#endif
    vec4 reflected,lighting,transmitted,reservoir,weights;evaluateRays(pixel,size,reflected,lighting,transmitted,reservoir,weights);
#if defined(PASS_INDIRECT)
    imageStore(surfaces,ivec3(pixel,layerIndex(6)),reservoir);imageStore(surfaces,ivec3(pixel,layerIndex(7)),weights);imageStore(surfaces,ivec3(pixel,4),lighting);
#elif defined(PASS_TRANSMISSION)
    imageStore(surfaces,ivec3(pixel,5),transmitted);
    imageStore(surfaces,ivec3(pixel,imageSize(surfaces).z-4+surfaceBank()),transmissionReceiver);
    imageStore(surfaces,ivec3(pixel,imageSize(surfaces).z-2+surfaceBank()),transmissionReceiverNormal);
#else
    imageStore(surfaces,ivec3(pixel,3),reflected);imageStore(surfaces,ivec3(pixel,4),lighting);imageStore(surfaces,ivec3(pixel,5),vec4(0));
#endif
#else
#if defined(PASS_SOFTSHADOWS)
    evaluateShadows(ivec2(gl_FragCoord.xy),ivec2(viewport),outputColor,outputLighting);return;
#endif
    evaluateRays(ivec2(gl_FragCoord.xy),ivec2(viewport),outputColor,outputLighting,outputTransmission,outputReservoir,outputReservoirWeight);
#endif
}

#endif
