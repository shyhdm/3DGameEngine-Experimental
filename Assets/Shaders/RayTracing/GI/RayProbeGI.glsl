#extension GL_ARB_shading_language_packing : enable
#if defined(PASS_PROBEFALLBACKCLASSIC)
#define PASS_PROBERESOLVECLASSIC 1
#define QUEUE_FALLBACK 1
#elif defined(PASS_PROBEFALLBACKBASIC)
#define PASS_PROBERESOLVEBASIC 1
#define QUEUE_FALLBACK 1
#elif defined(PASS_PROBEFALLBACK)
#define PASS_PROBERESOLVE 1
#define QUEUE_FALLBACK 1
#endif
#if defined(PASS_PROBECLASSIFY) || defined(PASS_PROBEARGS) || defined(QUEUE_FALLBACK)
#define ENABLE_PROBE_QUEUE 1
#endif
#if defined(PASS_PROBERESOLVECLASSIC)
#define BASIC_PBR 1
#define CLASSIC_RAYS 1
#define PASS_PROBERESOLVE 1
#elif defined(PASS_PROBERESOLVEBASIC)
#define BASIC_PBR 1
#define PASS_PROBERESOLVE 1
#endif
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
struct WorldEntry {vec4 position,normal,radiance;uvec4 metadata;vec4 dependencyLow,dependencyHigh;};
layout(std430,set=0,binding=5) readonly buffer WorldCache {WorldEntry worldEntries[];};
layout(std430,set=0,binding=2) readonly buffer Instances {vec4 instanceData[];};
layout(rgba32f,set=0,binding=3) uniform image2DArray surfaces;
#if defined(ENABLE_PROBE_QUEUE)
layout(std430,set=0,binding=7) buffer ProbeFallbackQueue {uint queueWords[];};
#endif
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
uniform sampler2DArray surfaces,worldCache;
uniform usamplerBuffer surfaceTexels;
uniform mat4 viewProjection,previousVP;
uniform bool reuseValid,classicLighting;
uniform vec4 eye,sun,previousEye;
uniform vec2 viewport;
layout(location=0) out vec4 outputColor;layout(location=1) out vec4 outputLighting;layout(location=2) out vec4 outputTransmission;layout(location=3) out vec4 outputReservoir;layout(location=4) out vec4 outputReservoirWeight;
#if defined(PASS_INDIRECT) && defined(ENABLE_NEE_GI)
layout(location=5) out vec4 outputDependencyLow;layout(location=6) out vec4 outputDependencyHigh;
#endif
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
vec2 hitUv(Hit h,int slot){return mappedUv(h,slot,0)*(1.0-h.bary.x-h.bary.y)+mappedUv(h,slot,1)*h.bary.x+mappedUv(h,slot,2)*h.bary.y;}
mat3 worldFrame(Hit hit,vec3 normal,int slot){int p=hit.triangleIndex*16,i=hit.instanceIndex*10;mat4 model=mat4(instanceAt(i+5),instanceAt(i+6),instanceAt(i+7),instanceAt(i+8));vec3 e1=mat3(model)*(triangleAt(p+1).xyz-triangleAt(p).xyz),e2=mat3(model)*(triangleAt(p+2).xyz-triangleAt(p).xyz);vec2 a=mappedUv(hit,slot,1)-mappedUv(hit,slot,0),b=mappedUv(hit,slot,2)-mappedUv(hit,slot,0);float det=a.x*b.y-a.y*b.x;if(abs(det)<1e-12){vec3 t=SafeNormalize(cross(abs(normal.y)<.9?vec3(0,1,0):vec3(1,0,0),normal));return mat3(t,cross(normal,t),normal);}vec3 t=(e1*b.y-e2*a.y)/det;t=SafeNormalize(t-normal*dot(normal,t));vec3 bitangent=(e2*a.x-e1*b.x)/det;return mat3(t,SafeNormalize(cross(normal,t))*sign(dot(cross(normal,t),bitangent)),normal);}
float mapLod(Hit hit,int slot,float footprint,vec3 ray){int offset=int(dataFloat(materialIndex(hit)+12+slot*3).x);if(offset<0)return 0.0;int p=hit.triangleIndex*16,i=hit.instanceIndex*10;mat3 model=mat3(mat4(instanceAt(i+5),instanceAt(i+6),instanceAt(i+7),instanceAt(i+8)));vec3 e1=model*(triangleAt(p+1).xyz-triangleAt(p).xyz),e2=model*(triangleAt(p+2).xyz-triangleAt(p).xyz);vec2 a=mappedUv(hit,slot,1)-mappedUv(hit,slot,0),b=mappedUv(hit,slot,2)-mappedUv(hit,slot,0);float x=dot(e1,e1),y=dot(e1,e2),z=dot(e2,e2),det=max(x*z-y*y,1e-30);vec3 u=(e1*(a.x*z-b.x*y)+e2*(b.x*x-a.x*y))/det,v=(e1*(a.y*z-b.y*y)+e2*(b.y*x-a.y*y))/det;uvec4 header=textureAt(offset);float size=max(length(u)*float(header.x),length(v)*float(header.y));return max(log2(max(size*footprint/max(abs(dot(SafeNormalize(cross(e1,e2)),ray)),.025),1.0)),0.0);}
vec4 mapSample(Hit hit,int slot,float footprint,vec3 ray){vec4 mapping=dataFloat(materialIndex(hit)+12+slot*3);if(mapping.x<0.0)return vec4(1);return baseSample(int(mapping.x),hitUv(hit,slot),mapping.z>.5,mapLod(hit,slot,footprint,ray),ivec2(dataFloat(materialIndex(hit)+14+slot*3).zw));}
bool hasMap(Hit hit,int slot){return dataFloat(materialIndex(hit)+12+slot*3).x>=0.0;}
vec3 mappedNormal(Hit hit,vec3 n,int slot,float scale,float footprint,vec3 ray){if(!hasMap(hit,slot))return n;vec3 value=mapSample(hit,slot,footprint,ray).xyz*2.0-1.0;value.xy*=scale;return SafeNormalize(worldFrame(hit,n,slot)*SafeNormalize(value));}
vec3 mappedNormalValue(Hit hit,vec3 n,int slot,float scale,vec4 sampleValue){if(!hasMap(hit,slot))return n;vec3 value=sampleValue.xyz*2.0-1.0;value.xy*=scale;return SafeNormalize(worldFrame(hit,n,slot)*SafeNormalize(value));}
vec4 hdrPixel(int offset,ivec2 p,int size){p=clamp(p,ivec2(0),ivec2(size-1));return dataFloat(offset+p.y*size+p.x);}
vec4 hdrSample(int offset,int size,vec2 uv){vec2 p=uv*float(size)-.5;ivec2 lo=ivec2(floor(p));vec2 f=fract(p);return mix(mix(hdrPixel(offset,lo,size),hdrPixel(offset,lo+ivec2(1,0),size),f.x),mix(hdrPixel(offset,lo+ivec2(0,1),size),hdrPixel(offset,lo+ivec2(1,1),size),f.x),f.y);}
vec3 cubeLevel(int offset,vec3 d,int level){uvec4 h=textureAt(offset);int size=int(h.x),base=offset+1;RAY_LOOP for(int l=0;l<8;++l){if(l>=level)break;base+=size*size*6;size=max(size/2,1);}vec3 a=abs(d);int face;vec2 uv;if(a.x>=a.y&&a.x>=a.z){face=d.x>0.0?0:1;uv=vec2(d.x>0.0?-d.z:d.z,-d.y)/max(a.x,1e-20);}else if(a.y>=a.z){face=d.y>0.0?2:3;uv=vec2(d.x,d.y>0.0?d.z:-d.z)/max(a.y,1e-20);}else{face=d.z>0.0?4:5;uv=vec2(d.z>0.0?d.x:-d.x,-d.y)/max(a.z,1e-20);}return hdrSample(base+face*size*size,size,uv*.5+.5).rgb;}
vec3 cubeSample(int offset,vec3 direction,float rough){float lod=clamp(rough,0.0,1.0)*float(textureAt(offset).w-1u);int level=int(floor(lod));return mix(cubeLevel(offset,direction,level),cubeLevel(offset,direction,min(level+1,int(textureAt(offset).w)-1)),fract(lod));}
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
    Surface s;s.base=dataFloat(m+75).rgb*vertexColor*linearColor(baseMap.rgb);
    s.metal=dataFloat(m+75).w>0.0?clamp(dataFloat(m+75).w*mapSample(hit,2,footprint,ray)[clamp(int(scatter.z),0,3)],0.0,1.0):0.0;
    s.r=clamp(dataFloat(m+76).x*mapSample(hit,3,footprint,ray)[clamp(int(scatter.w),0,3)],.04,1.0);
    s.N=mappedNormalValue(hit,normal,1,dataFloat(m).w,mapSample(hit,1,footprint,ray));s.C=normal;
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
    result.attenuation=atten.rgb;result.attenuationDistance=atten.w;result.ior=max(trans.w,1.0);result.thickness=volume.x;result.dispersion=volume.y;result.ao=mix(1.0,mapSample(hit,4,footprint,ray).r,diffuse.w);return result;
}
#else
RaySurface loadSurface(Hit hit,vec3 origin,vec3 ray,float footprint){int p=hit.triangleIndex*16,m=materialIndex(hit);float u=hit.bary.x,v=hit.bary.y;int instance=hit.instanceIndex*10;mat3 normalMatrix=transpose(mat3(instanceInverse(hit.instanceIndex)));mat3 model=mat3(mat4(instanceAt(instance+5),instanceAt(instance+6),instanceAt(instance+7),instanceAt(instance+8)));
    RaySurface result;result.position=origin+ray*hit.t;result.geometric=SafeNormalize(cross(model*(triangleAt(p+1).xyz-triangleAt(p).xyz),model*(triangleAt(p+2).xyz-triangleAt(p).xyz)));result.front=dot(result.geometric,ray)<0.0;if(!result.front)result.geometric=-result.geometric;
    vec3 normal=SafeNormalize(normalMatrix*(triangleAt(p+3).xyz*(1.0-u-v)+triangleAt(p+4).xyz*u+triangleAt(p+5).xyz*v));if(dot(normal,ray)>0.0)normal=-normal;
    vec4 coat=dataFloat(m),sheen=dataFloat(m+1),specular=dataFloat(m+2),film=dataFloat(m+3),trans=dataFloat(m+4),atten=dataFloat(m+5),volume=dataFloat(m+6),diffuse=dataFloat(m+7),alpha=dataFloat(m+8),scatter=dataFloat(m+9),scatterColor=dataFloat(m+10);
    Surface s;vec4 baseMap=mapSample(hit,0,footprint,ray);vec3 vertexColor=unpackColor(uint(triangleAt(p+2).w)).rgb*(1.0-u-v)+unpackColor(uint(triangleAt(p+3).w)).rgb*u+unpackColor(uint(triangleAt(p+4).w)).rgb*v;
    s.base=dataFloat(m+75).rgb*vertexColor*linearColor(baseMap.rgb);s.metal=dataFloat(m+75).w>0.0?clamp(dataFloat(m+75).w*mapSample(hit,2,footprint,ray)[clamp(int(scatter.z),0,3)],0.0,1.0):0.0;s.r=clamp(dataFloat(m+76).x*mapSample(hit,3,footprint,ray)[clamp(int(scatter.w),0,3)],.04,1.0);
    s.N=mappedNormalValue(hit,normal,1,coat.w,mapSample(hit,1,footprint,ray));s.C=coat.x>0.0?mappedNormalValue(hit,normal,8,coat.z,mapSample(hit,8,footprint,ray)):normal;
    mat3 frame=film.x>0.0?worldFrame(hit,s.N,13):basis(s.N);vec3 aniso=film.x>0.0&&hasMap(hit,13)?mapSample(hit,13,footprint,ray).rgb:vec3(1,.5,1);vec2 direction=aniso.rg*2.0-1.0;direction=dot(direction,direction)>1e-12?normalize(direction):vec2(1,0);float c=cos(film.y),sn=sin(film.y);direction=mat2(c,sn,-sn,c)*direction;s.T=SafeNormalize(frame[0]*direction.x+frame[1]*direction.y);s.B=SafeNormalize(cross(s.N,s.T));s.aniso=clamp(film.x*aniso.b,0.0,1.0);
    s.coat=coat.x>0.0?clamp(coat.x*mapSample(hit,6,footprint,ray).r,0.0,1.0):0.0;s.coatR=s.coat>0.0?clamp(coat.y*mapSample(hit,7,footprint,ray).g,.04,1.0):clamp(coat.y,.04,1.0);s.sheen=any(greaterThan(sheen.rgb,vec3(0)))?sheen.rgb*linearColor(mapSample(hit,9,footprint,ray).rgb):vec3(0);s.sheenR=any(greaterThan(s.sheen,vec3(0)))?clamp(sheen.w*mapSample(hit,10,footprint,ray).a,.04,1.0):clamp(sheen.w,.04,1.0);
    float specWeight=specular.w*mapSample(hit,11,footprint,ray).a;vec3 specColor=specular.rgb*linearColor(mapSample(hit,12,footprint,ray).rgb);float dielectric=sq((max(trans.w,1.0)-1.0)/(max(trans.w,1.0)+1.0));s.f0=mix(min(vec3(dielectric)*specColor,vec3(1))*specWeight,s.base,s.metal);s.specWeight=mix(specWeight,1.0,s.metal);
    s.film=film.z>0.0?clamp(film.z*mapSample(hit,14,footprint,ray).r,0.0,1.0):0.0;s.filmIor=film.w;s.filmThickness=s.film>0.0&&hasMap(hit,15)?mix(trans.x,trans.y,mapSample(hit,15,footprint,ray).g):trans.y;s.trans=trans.z>0.0?clamp(trans.z*mapSample(hit,16,footprint,ray).r,0.0,1.0):0.0;s.dt=volume.z>0.0?clamp(volume.z*mapSample(hit,18,footprint,ray).a,0.0,1.0):0.0;s.diffuseColor=s.dt>0.0?diffuse.rgb*linearColor(mapSample(hit,19,footprint,ray).rgb):diffuse.rgb;s.retro=volume.w>0.0?clamp(volume.w*mapSample(hit,20,footprint,ray).r,0.0,1.0):0.0;
    s.scatterWeight=clamp(scatter.x,0.0,1.0);s.scatterOpticalDepth=max(volume.x,0.0)*scatter.x;s.scatterAniso=scatter.y;s.scatterColor=scatterColor.rgb;s.classicSpec=max(instanceAt(instance+9).x,0.0);s.classicExponent=max(instanceAt(instance+9).y,1.0);s.classicDiffuse=max(dataFloat(m+11).w,0.0);s.classicAmbient=max(dataFloat(m+14).y,0.0);
    if(classicMode()){s.metal=0.0;s.r=clamp(pow(2.0/(s.classicExponent+2.0),.25),.04,1.0);s.f0=vec3(clamp(s.classicSpec,0.0,1.0));s.trans=0.0;s.aniso=0.0;}
    result.s=s;
    result.alpha=clamp(alpha.x*baseMap.a*vertexAlpha(hit),0.0,1.0);result.alphaCutoff=alpha.y;result.alphaMode=alpha.z;result.doubleSided=alpha.w>.5;result.unlit=scatterColor.w>.5;vec3 emission=dataFloat(m+11).rgb;result.emission=any(greaterThan(emission,vec3(0)))?emission*linearColor(mapSample(hit,5,footprint,ray).rgb):vec3(0);result.attenuation=atten.rgb;result.attenuationDistance=atten.w;result.ior=max(trans.w,1.0);result.thickness=volume.x>0.0&&(s.trans>0.0||s.scatterWeight>0.0)?volume.x*mapSample(hit,17,footprint,ray).g:volume.x;result.dispersion=volume.y;result.ao=mix(1.0,mapSample(hit,4,footprint,ray).r,diffuse.w);return result;
}
#endif
#if defined(ENABLE_NEE_GI) || defined(ENABLE_RC_NEE)
bool rcRecordingDependencies=false;
vec3 rcTraceLow,rcTraceHigh;
void rcRecordSegment(vec3 origin,vec3 end){
    if(rcRecordingDependencies){rcTraceLow=min(rcTraceLow,min(origin,end));rcTraceHigh=max(rcTraceHigh,max(origin,end));}
}
#endif
bool traceAccepted(vec3 origin,vec3 ray,float limit,out Hit hit){float traveled=0.0;RAY_LOOP for(int skip=0;skip<32;++skip){Hit candidate;if(traveled>=limit||!rawTrace(origin+ray*traveled,ray,limit-traveled,candidate))return false;int m=materialIndex(candidate);vec4 alpha=dataFloat(m+8);if(alpha.z<.5){hit=candidate;hit.t+=traveled;return true;}float coverage=alpha.x*mapSample(candidate,0,0.0001,ray).a*vertexAlpha(candidate);bool accept=!(alpha.z>0.5&&alpha.z<1.5&&coverage<alpha.y)&&!(alpha.z>1.5&&coverage<=.001);if(accept){hit=candidate;hit.t+=traveled;return true;}traveled+=candidate.t+.0002;}return false;}
bool trace(vec3 origin,vec3 ray,float limit,out Hit hit){
    bool found=traceAccepted(origin,ray,limit,hit);
#if defined(ENABLE_NEE_GI) || defined(ENABLE_RC_NEE)
    rcRecordSegment(origin,origin+ray*(found?hit.t:limit));
#endif
    return found;
}
bool trace(vec3 origin,vec3 ray,out Hit hit){return trace(origin,ray,10000.0,hit);}
float rayVisibilityPolicy(vec3 position,vec3 normal,vec3 direction,float distance,float glassSunBlend){
    vec3 origin=position+normal*max(.0002,length(position)*.000004);float traveled=0.0,visibility=1.0;bool glassSeen=false;
    RAY_LOOP for(int skip=0;skip<12;++skip){
        Hit hit;if(!trace(origin+direction*traveled,direction,min(10000.0,distance-traveled),hit)||hit.t+traveled>=distance)return visibility;
        int m=materialIndex(hit);vec4 alpha=dataFloat(m+8);
        float transmission=classicMode()?0.0:dataFloat(m+4).z*mapSample(hit,16,.0002,direction).r;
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
mat3 basis(vec3 n){vec3 t=SafeNormalize(cross(abs(n.z)<.999?vec3(0,0,1):vec3(1,0,0),n));return mat3(t,cross(n,t),n);}
vec3 cosineDirection(vec3 n){float r=sqrt(randomFloat()),phi=2.0*M_PI*randomFloat();return basis(n)*vec3(r*cos(phi),r*sin(phi),sqrt(max(1.0-r*r,0.0)));}
vec3 roughDirection(Surface s,vec3 V){
    if(classicMode()){float cosine=pow(randomFloat(),1.0/(s.classicExponent+1.0)),phi=2.0*M_PI*randomFloat();float sine=sqrt(max(1.0-cosine*cosine,0.0));return reflect(-V,basis(s.N)*vec3(sine*cos(phi),sine*sin(phi),cosine));}
    if(s.r<=.045&&s.aniso<=0.0)return reflect(-V,s.N);
    mat3 frame=mat3(s.T,s.B,s.N);vec3 local=transpose(frame)*V;float alpha=max(s.r*s.r,.001),at=mix(alpha,1.0,s.aniso*s.aniso),ab=alpha;
    vec3 vh=SafeNormalize(vec3(at*local.x,ab*local.y,max(local.z,.00001)));float length2=vh.x*vh.x+vh.y*vh.y;
    vec3 t1=length2>0.0?vec3(-vh.y,vh.x,0)*inversesqrt(length2):vec3(1,0,0),t2=cross(vh,t1);
    float r=sqrt(randomFloat()),phi=2.0*M_PI*randomFloat(),x=r*cos(phi),y=r*sin(phi),blend=.5*(1.0+vh.z);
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
// Sample the projected emitter disk. A zero size follows the original hard ray.
vec2 shadowDisk(){float r=sqrt(randomFloat()),a=2.0*M_PI*randomFloat();return vec2(cos(a),sin(a))*r;}
float sunVisibility(vec3 position,vec3 normal,vec3 direction){float slope=dataFloat(3).x;if(slope>0.0){vec2 disk=shadowDisk()*slope;direction=SafeNormalize(direction+basis(direction)*vec3(disk,0));}return rayVisibility(position,normal,direction,10000.0);}
float localVisibility(vec3 position,vec3 normal,int index){int m=4+index*4;vec3 delta=dataFloat(m).xyz-position;float distance=length(delta),radius=dataFloat(m+3).z;vec3 direction=SafeNormalize(delta);if(radius>0.0){vec2 disk=shadowDisk()*radius;delta+=basis(direction)*vec3(disk,0);distance=length(delta);direction=SafeNormalize(delta);}return rayVisibility(position,normal,direction,max(distance-.0002,0.0));}
// Three quantized visibilities fit exactly into the 24-bit mantissa of a float.
float packShadow(vec3 value){uvec3 q=uvec3(clamp(value,0.0,1.0)*255.0+.5);return float(q.x|(q.y<<8)|(q.z<<16));}
void evaluateShadows(ivec2 pixel,ivec2 size,out vec4 first,out vec4 second){
    first=vec4(0);second=vec4(0);vec4 position=inputAt(pixel,0);if(position.a<=0.0)return;
    vec3 normal=SafeNormalize(inputAt(pixel,2).xyz);randomState=uint(pixel.x)+uint(pixel.y)*uint(size.x)+uint(frameNumber())*9781u+0x735a2d97u;
    uint hard=uint(inputAt(pixel,4).a);float value[18];for(int i=0;i<18;++i)value[i]=1.0;
    value[0]=dataFloat(3).x>0.0?primarySunVisibility(position.xyz,normal,SafeNormalize(sun.xyz)):float(hard>>16)/255.0;
    RAY_LOOP for(int i=0;i<min(int(textureAt(0).x),16);++i){vec4 light=dataFloat(4+i*4),kind=dataFloat(7+i*4);vec3 delta=light.xyz-position.xyz;float distance=length(delta);bool within=light.w<=0.0||distance<light.w;bool cone=kind.y<1.5||dot(-SafeNormalize(delta),dataFloat(6+i*4).xyz)>dataFloat(6+i*4).w;
        value[i+1]=kind.z>0.0&&within&&cone?localVisibility(position.xyz,normal,i):((hard&(1u<<uint(i)))!=0u?1.0:0.0);
    }
    first=vec4(packShadow(vec3(value[0],value[1],value[2])),packShadow(vec3(value[3],value[4],value[5])),packShadow(vec3(value[6],value[7],value[8])),1);
    second=vec4(packShadow(vec3(value[9],value[10],value[11])),packShadow(vec3(value[12],value[13],value[14])),packShadow(vec3(value[15],value[16],value[17])),1);
}
float averageColor(vec3 value){return dot(value,vec3(.2126,.7152,.0722));}
vec3 absorb(vec3 color,float distance,float attenuationDistance){return attenuationDistance>0.0?exp(log(clamp(color,vec3(.00001),vec3(1)))*distance/attenuationDistance):vec3(1);}
bool probeMode(){return dataFloat(69).x>.5;}
vec3 cachedDiffuseTail(RaySurface surface,vec3 ray);
vec3 tracePathCached(vec3 origin,vec3 ray,float footprint,float initialIor,vec3 initialAbsorption,float initialDistance,int spectralChannel,bool mirrorPath,bool terminalEnvironment,bool reuseFirstRadiance,vec3 firstRadiance,uint firstRandomState){
    vec3 result=vec3(0),throughput=vec3(1),mediumColor=initialAbsorption;float mediumDistance=initialDistance,currentIor=initialIor;
    int bounceLimit=clamp(int(dataFloat(68).y),1,4);RAY_LOOP for(int bounce=0;bounce<4;++bounce){if(bounce>=bounceLimit)break;Hit hit;
        bool found=trace(origin,ray,hit);
        if(!found){result+=throughput*environmentRadiance(ray,0.0);break;}
        throughput*=absorb(mediumColor,hit.t,mediumDistance);RaySurface surface=loadSurface(hit,origin,ray,footprint+hit.t*.002);
        if(surface.alphaMode>1.5&&randomFloat()>surface.alpha){origin=surface.position+ray*.0003;continue;}
        bool terminal=bounce==bounceLimit-1||(mirrorPath&&surface.s.trans<=.001&&(surface.s.metal<.95||surface.s.r>.045));
        bool cached=bounce==0&&reuseFirstRadiance;result+=throughput*(cached?firstRadiance:shadeSurface(surface,ray,terminal&&terminalEnvironment));if(cached)randomState=firstRandomState;
        if(terminal&&!terminalEnvironment&&!mirrorPath&&!surface.unlit)result+=throughput*cachedDiffuseTail(surface,ray);
        if(surface.unlit||terminal)break;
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

vec3 tracePath(vec3 origin,vec3 ray,float footprint,float initialIor,vec3 initialAbsorption,float initialDistance,int spectralChannel,bool mirrorPath,bool terminalEnvironment){
    return tracePathCached(origin,ray,footprint,initialIor,initialAbsorption,initialDistance,spectralChannel,mirrorPath,terminalEnvironment,false,vec3(0),0u);
}

// Weighted reservoir resampling adapted from RobotTraining_Physx.
// Keep a direction and random seed, not stale lighting: every reused candidate
// is evaluated again against the current acceleration structure and material.
vec3 candidateLighting(vec3 origin,vec3 normal,vec3 geometric,vec4 candidate,float footprint,out uint firstRandomState,out bool reusable){
    firstRandomState=0u;reusable=false;float cosine=max(dot(normal,candidate.xyz),0.0);if(cosine<=0.0||dot(geometric,candidate.xyz)<=0.0)return vec3(0);
    randomState=uint(candidate.w);Hit hit;vec3 incoming;
    if(trace(origin,candidate.xyz,hit)){RaySurface surface=loadSurface(hit,origin,candidate.xyz,footprint+hit.t*.002);incoming=shadeSurface(surface,candidate.xyz,false);reusable=surface.alphaMode<1.5;}
    else incoming=environmentRadiance(candidate.xyz,0.0);
    firstRandomState=randomState;
    return incoming*(cosine/M_PI);
}
float targetValue(vec3 color,vec3 diffuseWeight){return max(averageColor(color*diffuseWeight),.001);}
#if defined(ENABLE_NEE_GI) && defined(BASIC_PBR) && !defined(CLASSIC_RAYS)
vec3 sampledIndirect(Surface surface,vec3 geometric,vec3 position,vec3 origin,float footprint,out vec4 selected);
#endif
vec3 resampledDiffuse(ivec2 pixel,ivec2 size,Hit primary,Surface surface,vec3 geometric,vec3 position,vec3 origin,float footprint,out vec4 selected,out vec4 weights){
#if defined(ENABLE_NEE_GI) && defined(BASIC_PBR) && !defined(CLASSIC_RAYS)
    weights=vec4(1.0,max(dataFloat(95).w,1.0),float(materialIndex(primary)+1),float(primary.instanceIndex+1));
    return sampledIndirect(surface,geometric,position,origin,footprint,selected);
#else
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
            vec4 oldPosition=inputAt(q,10),oldNormal=inputAt(q,11),w=inputAt(q,9);w.y=abs(w.y);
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
    vec3 selectedColor=vec3(0);uint selectedRandomState=0u;bool selectedReusable=false;float sum=0.0,count=0.0;
    RAY_LOOP for(int i=0;i<freshCount+1;++i){bool fromHistory=i==freshCount;if(fromHistory&&historicalWeight.y<1.0)break;
        vec4 candidate=historicalSample;
        if(!fromHistory){float z=1.0-2.0*randomFloat(),phi=2.0*M_PI*randomFloat();vec3 direction=vec3(sqrt(max(0.0,1.0-z*z))*cos(phi),z,sqrt(max(0.0,1.0-z*z))*sin(phi));if(randomFloat()<.9)direction=cosineDirection(surface.N);candidate=vec4(direction,floor(randomFloat()*16777215.0));}
        uint savedState=randomState,firstRandomState;bool reusable;vec3 color=candidateLighting(origin,surface.N,geometric,candidate,footprint,firstRandomState,reusable);randomState=savedState;
        float motion=length(uv*vec2(size)-(vec2(pixel)+.5));float m=fromHistory?min(historicalWeight.y,mix(8.0,2.0,clamp(motion*.5,0.0,1.0))):1.0;
        float proposal=.9*max(dot(surface.N,candidate.xyz),0.0)/M_PI+.1/(4.0*M_PI);
        float w=targetValue(color,diffuseWeight)*(fromHistory?historicalWeight.x*m:1.0/proposal);
        sum+=w;count+=m;if(randomFloat()*sum<w){selected=candidate;selectedColor=color;selectedRandomState=firstRandomState;selectedReusable=reusable;}
    }
    float weight=sum/max(count*targetValue(selectedColor,diffuseWeight),1e-8);
    weights=vec4(weight,count,float(materialIndex(primary)+1),float(primary.instanceIndex+1));
    // Use cheap one-hit estimates to select a direction. Only the selected
    // direction traces a full indirect path, with no terminal IBL approximation.
    if(int(dataFloat(68).y)>1){
        float cosine=max(dot(surface.N,selected.xyz),0.0);
        if(cosine<=0.0||dot(geometric,selected.xyz)<=0.0)return vec3(0);
        randomState=uint(selected.w);
        selectedColor=tracePathCached(origin,selected.xyz,footprint,1.0,vec3(1),0.0,-1,false,false,selectedReusable,selectedColor*(M_PI/cosine),selectedRandomState)*(cosine/M_PI);
    }
    return selectedColor*weight;
#endif
}
// Sparse screen probes use the full-resolution guides. Each cell traces at
// one representative surface; incompatible pixels fall back to per-pixel GI.
const int probeSpacing=4;
ivec2 probeAnchor(ivec2 cell,ivec2 size){return min(cell*probeSpacing+ivec2(probeSpacing/2),size-1);}
bool isProbe(ivec2 p,ivec2 size){return all(equal(p,probeAnchor(p/probeSpacing,size)));}
// Six components: radiance, reservoir, weights, statistics and dependency bounds.
ivec3 probeAddress(ivec2 p,int bank,int component){
#if defined(HARDWARE_RAY_QUERY)
    ivec2 size=dimensions.xy;
#else
    ivec2 size=ivec2(viewport);
#endif
    ivec2 grid=(size+probeSpacing-1)/probeSpacing,tiles=size/grid;
    int capacity=tiles.x*tiles.y,slot=bank*6+component,tile=slot%capacity;
    return ivec3(p/probeSpacing+ivec2(tile%tiles.x,tile/tiles.x)*grid,int(dataFloat(69).z)+slot/capacity);
}
vec4 probeAt(ivec2 p,int bank,int component){
#if defined(HARDWARE_RAY_QUERY)
    return imageLoad(surfaces,probeAddress(p,bank,component));
#else
    return texelFetch(surfaces,probeAddress(p,bank,component),0);
#endif
}

bool probeEnvelopeDirty(vec4 low,vec4 high){
    if(low.w<.5||high.w<.5||any(isnan(low))||any(isnan(high))||any(isinf(low))||any(isinf(high))||any(greaterThan(low.xyz,high.xyz)))return true;
    for(int i=0;i<clamp(int(dataFloat(70).x),0,12);++i)
        if(all(lessThanEqual(low.xyz,dataFloat(72+i*2).xyz))&&all(greaterThanEqual(high.xyz,dataFloat(71+i*2).xyz)))return true;
    return false;
}
void probeIncludeEnvelope(vec4 low,vec4 high){
#if defined(ENABLE_NEE_GI) || defined(ENABLE_RC_NEE)
    if(rcRecordingDependencies&&low.w>.5&&high.w>.5){rcTraceLow=min(rcTraceLow,low.xyz);rcTraceHigh=max(rcTraceHigh,high.xyz);}
#endif
}
void worldEnvelope(uint slot,out vec4 low,out vec4 high){
#if defined(HARDWARE_RAY_QUERY)
    low=worldEntries[slot].dependencyLow;high=worldEntries[slot].dependencyHigh;
#else
    ivec2 address=ivec2(int(slot&255u),int(slot>>8u));
    low=texelFetch(worldCache,ivec3(address,3),0);high=texelFetch(worldCache,ivec3(address,4),0);
#endif
}

vec4 probeGeometric(ivec2 p,bool old){
    int layer=(old?1-surfaceBank():surfaceBank())*6+2;
#if defined(HARDWARE_RAY_QUERY)
    return imageLoad(surfaces,ivec3(p,layer));
#else
    return texelFetch(surfaces,ivec3(p,layer),0);
#endif
}
float probeCompatibility(ivec2 p,ivec2 q,bool old,ivec2 size){
    vec4 a=inputAt(p,0),b=inputAt(q,old?10:0),n=inputAt(p,1),m=inputAt(q,old?11:1);
    vec4 face=inputAt(p,2),other=probeGeometric(q,old);
    if(b.a<=0.0||abs(face.a-other.a)>.1||dot(n.xyz,m.xyz)<.98||dot(face.xyz,other.xyz)<.98||abs(n.w-m.w)>.04)return 0.0;
    vec4 neighbor=inputAt(min(p+ivec2(1,0),size-1),0);
    float footprint=neighbor.a>0.0?distance(neighbor.xyz,a.xyz):0.0;
    float pixelSize=max(distance(a.xyz,eye.xyz)/float(size.y),.0005);
    footprint=clamp(footprint,pixelSize*.25,pixelSize*4.0);
    vec3 delta=b.xyz-a.xyz;
    if(abs(dot(face.xyz,delta))>max(.002,footprint*.4)||length(delta)>footprint*probeSpacing*2.0)return 0.0;
    return exp(-length(delta)/max(footprint*probeSpacing,.0001))*pow(max(dot(n.xyz,m.xyz),0.0),32.0);
}
bool probeDirty(vec3 position){
    int count=clamp(int(dataFloat(70).x),0,12);
    RAY_LOOP for(int i=0;i<count;++i){
        vec3 low=dataFloat(71+i*2).xyz,high=dataFloat(72+i*2).xyz;
        if(all(greaterThanEqual(position,low))&&all(lessThanEqual(position,high)))return true;
    }
    return false;
}
uint worldHash(vec3 position,vec3 normal){
 uvec3 p=uvec3(ivec3(floor(position*8.0))),n=uvec3(ivec3(round(normal*8.0)));
 return (p.x*73856093u^p.y*19349663u^p.z*83492791u^n.x*2654435761u^n.y*1597334677u^n.z*3812015801u)&65535u;
}
bool worldProbe(ivec2 p,out vec4 color,out vec4 statistics){
 color=vec4(0);statistics=vec4(0);vec4 position=inputAt(p,0),normal=inputAt(p,1);
 if(dataFloat(95).x<.5||dataFloat(69).w<.5||position.w<=0||probeDirty(position.xyz))return false;
 uint surfaceKey=(uint(inputAt(p,2).w+.5)-1u)>>4u;if(surfaceKey==0u)return false;
 uint slot=worldHash(position.xyz,normal.xyz);vec4 oldPosition,oldNormal,oldColor;uint oldKey;float oldAge;
#if defined(HARDWARE_RAY_QUERY)
 oldPosition=worldEntries[slot].position;oldNormal=worldEntries[slot].normal;oldColor=worldEntries[slot].radiance;oldKey=worldEntries[slot].metadata.y;oldAge=oldColor.w;
#else
 ivec2 address=ivec2(int(slot&255u),int(slot>>8u));
 oldPosition=texelFetch(worldCache,ivec3(address,0),0);oldNormal=texelFetch(worldCache,ivec3(address,1),0);oldColor=texelFetch(worldCache,ivec3(address,2),0);oldKey=uint(oldColor.w+.5);oldAge=4;
#endif
 float elapsed=float(frameNumber())-oldPosition.w;
 if(oldKey!=surfaceKey||oldPosition.w<=0||oldNormal.w!=dataFloat(95).y||elapsed<0||elapsed>64.0||distance(oldPosition.xyz,position.xyz)>.06||dot(oldNormal.xyz,normal.xyz)<.995||abs(dot(normal.xyz,oldPosition.xyz-position.xyz))>.0025||oldColor.w<1)return false;
 vec4 dependencyLow,dependencyHigh;worldEnvelope(slot,dependencyLow,dependencyHigh);if(probeEnvelopeDirty(dependencyLow,dependencyHigh))return false;
 probeIncludeEnvelope(dependencyLow,dependencyHigh);
 color=vec4(oldColor.rgb,max(oldAge,4.0));float l=dot(max(color.rgb,vec3(0)),vec3(.2126,.7152,.0722));statistics=vec4(l,0,oldPosition.w,4);return true;
}
vec3 cachedDiffuseTail(RaySurface surface,vec3 ray){
#if defined(PASS_INDIRECT) || defined(PASS_PROBERESOLVE)
    if(classicMode()||!canReuse()||dataFloat(95).x<.5||dataFloat(69).y<.5||surface.s.metal>=.95||surface.s.trans>0.0||surface.s.dt>0.0||probeDirty(surface.position))return vec3(0);
    vec4 clip=previousVP*vec4(surface.position,1);
    if(clip.w<=0.0)return vec3(0);
    vec2 uv=clip.xy/clip.w*.5+.5;
    if(any(lessThan(uv,vec2(0)))||any(greaterThanEqual(uv,vec2(1))))return vec3(0);
#if defined(HARDWARE_RAY_QUERY)
    ivec2 size=dimensions.xy;
#else
    ivec2 size=ivec2(viewport);
#endif
    ivec2 p=ivec2(uv*vec2(size));vec4 previousPosition=inputAt(p,10),previousNormal=inputAt(p,11);
    uint key=(uint(inputAt(p,12).a+.5)-1u)>>4u;
    float tolerance=max(.003,length(surface.position-eye.xyz)*.001);
    if(key==0u||previousPosition.a<=0.0||distance(previousPosition.xyz,surface.position)>tolerance||dot(previousNormal.xyz,surface.s.N)<.995||dot(inputAt(p,12).xyz,surface.geometric)<.995)return vec3(0);
    uint slot=worldHash(surface.position,surface.s.N);vec4 oldPosition,oldNormal,radiance;uint oldKey;float age;
#if defined(HARDWARE_RAY_QUERY)
    oldPosition=worldEntries[slot].position;oldNormal=worldEntries[slot].normal;radiance=worldEntries[slot].radiance;oldKey=worldEntries[slot].metadata.y;age=radiance.w;
#else
    ivec2 address=ivec2(int(slot&255u),int(slot>>8u));oldPosition=texelFetch(worldCache,ivec3(address,0),0);oldNormal=texelFetch(worldCache,ivec3(address,1),0);radiance=texelFetch(worldCache,ivec3(address,2),0);oldKey=uint(radiance.w+.5);age=4.0;
#endif
    float elapsed=float(frameNumber())-oldPosition.w;
    if(oldKey!=key||oldNormal.w!=dataFloat(95).y||age<4.0||elapsed<0.0||elapsed>16.0||distance(oldPosition.xyz,surface.position)>.06||dot(oldNormal.xyz,surface.s.N)<.995||abs(dot(surface.geometric,oldPosition.xyz-surface.position))>.0025||any(isnan(radiance))||any(isinf(radiance)))return vec3(0);
    vec4 dependencyLow,dependencyHigh;worldEnvelope(slot,dependencyLow,dependencyHigh);if(probeEnvelopeDirty(dependencyLow,dependencyHigh))return vec3(0);
    probeIncludeEnvelope(dependencyLow,dependencyHigh);
    vec3 F=classicMode()?vec3(clamp(surface.s.classicSpec,0.0,1.0)):Fresnel(surface.s,max(dot(surface.s.N,-ray),0.0));
    vec3 diffuse=classicMode()?surface.s.base*surface.s.classicDiffuse:(1.0-F)*(1.0-surface.s.metal)*surface.s.base;
    return max(radiance.rgb,vec3(0))*diffuse;
#else
    return vec3(0);
#endif
}
bool reprojectProbe(ivec2 p,ivec2 size,out vec4 color,out vec4 candidate,out vec4 weights,out vec4 statistics){
    color=vec4(0);candidate=vec4(0);weights=vec4(0);statistics=vec4(0);
    if(!canReuse()||dataFloat(69).y<.5||dataFloat(69).w<.5||probeDirty(inputAt(p,0).xyz))return false;
    vec4 clip=previousVP*vec4(inputAt(p,0).xyz,1);if(clip.w<=0.0)return false;
    vec2 uv=clip.xy/clip.w*.5+.5;if(any(lessThan(uv,vec2(0)))||any(greaterThanEqual(uv,vec2(1))))return false;
    vec2 grid=(uv*vec2(size)-.5-vec2(probeSpacing/2))/float(probeSpacing);
    ivec2 cell=ivec2(floor(grid));vec2 blend=fract(grid);float total=0.0,best=0.0;
    RAY_LOOP for(int y=0;y<2;++y)RAY_LOOP for(int x=0;x<2;++x){
        ivec2 c=cell+ivec2(x,y);if(any(lessThan(c,ivec2(0)))||any(greaterThanEqual(c,(size+probeSpacing-1)/probeSpacing)))continue;
        ivec2 q=probeAnchor(c,size);vec4 old=probeAt(q,1-surfaceBank(),0);if(old.a<=0.0)continue;
        float w=probeCompatibility(p,q,true,size)*(x==0?1.0-blend.x:blend.x)*(y==0?1.0-blend.y:blend.y);
        if(w<=0.0)continue;
        vec4 low=probeAt(q,1-surfaceBank(),4),high=probeAt(q,1-surfaceBank(),5);
        probeIncludeEnvelope(low,high);if(probeEnvelopeDirty(low,high))return false;
        color+=old*w;total+=w;if(w>best){best=w;candidate=probeAt(q,1-surfaceBank(),1);weights=probeAt(q,1-surfaceBank(),2);statistics=probeAt(q,1-surfaceBank(),3);}
    }
    if(total<.2)return false;color/=total;return true;
}
bool resolveProbe(ivec2 p,ivec2 size,out vec4 color,out vec4 candidate,out vec4 weights){
    color=vec4(0);candidate=vec4(0);weights=vec4(0);float total=0.0,best=0.0,freshTotal=0.0;vec3 freshColor=vec3(0);
    vec2 grid=(vec2(p)-vec2(probeSpacing/2))/float(probeSpacing);ivec2 cell=ivec2(floor(grid));vec2 blend=fract(grid);
    RAY_LOOP for(int y=0;y<2;++y)RAY_LOOP for(int x=0;x<2;++x){
        ivec2 c=cell+ivec2(x,y);if(any(lessThan(c,ivec2(0)))||any(greaterThanEqual(c,(size+probeSpacing-1)/probeSpacing)))continue;
        ivec2 q=probeAnchor(c,size);vec4 value=probeAt(q,surfaceBank(),0);if(value.a<=0.0)continue;
        float w=probeCompatibility(p,q,false,size)*(x==0?1.0-blend.x:blend.x)*(y==0?1.0-blend.y:blend.y);
        vec4 meta=probeAt(q,surfaceBank(),2);
        if(meta.y>0.0){freshColor+=value.rgb*w;freshTotal+=w;}
        color.rgb+=value.rgb*w;total+=w;if(w>best){best=w;candidate=probeAt(q,surfaceBank(),1);weights=probeAt(q,surfaceBank(),2);}
    }
    if(total<.05)return false;
    // Accumulate freshly traced donors only. Reusing an already integrated
    // estimate as a new sample creates correlated noise and false confidence.
    bool fresh=freshTotal>.01;
    color.rgb=fresh?freshColor/freshTotal:color.rgb/total;
    weights.y=(fresh?1.0:-1.0)*max(abs(weights.y),1.0);
    color.a=1.0;return true;
}
// Stable probes can spend fewer rays, but periodic refresh bounds staleness.
// New/disoccluded/dirty probes trace immediately. Remote receivers refresh
// within four frames after a rigid edit, even when their surfaces are static.
int probeUpdateInterval(vec4 statistics){
    if(statistics.w<4.0)return 4;
    float relativeNoise=sqrt(max(statistics.y,0.0))/max(statistics.x,.02);
    if(statistics.w>=8.0&&relativeNoise<.15)return 16;
    if(statistics.w>=4.0&&relativeNoise<.35)return 8;
    if(relativeNoise>1.0)return 2;
    return 4;
}
vec4 updateProbeStatistics(vec3 color,vec4 previous,bool valid){
    float value=dot(max(color,vec3(0)),vec3(.2126,.7152,.0722));
    if(!valid)return vec4(value,0.0,float(frameNumber()),1.0);
    float delta=value-previous.x,alpha=.2;
    return vec4(previous.x+alpha*delta,(1.0-alpha)*(max(previous.y,0.0)+alpha*delta*delta),float(frameNumber()),min(previous.w+1.0,48.0));
}
void evaluateRays(ivec2 pixel,ivec2 size,out vec4 reflected,out vec4 lighting,out vec4 transmitted,out vec4 reservoir,out vec4 reservoirWeight){
    reflected=vec4(0);lighting=vec4(0);transmitted=vec4(0);reservoir=vec4(0);reservoirWeight=vec4(0);
#if defined(QUEUE_FALLBACK)
    lighting=vec4(inputAt(pixel,4).rgb,0);
    reservoir=inputAt(pixel,6);reservoirWeight=inputAt(pixel,7);
#endif
    vec4 position=inputAt(pixel,0);if(position.a<=0.0)return;
    uint flags=uint(inputAt(pixel,2).a+.5)-1u;
#if defined(PASS_INDIRECT)
    if(probeMode()){
        if(!isProbe(pixel,size))return;
        vec4 cached,candidate,weights,statistics;
        bool valid=reprojectProbe(pixel,size,cached,candidate,weights,statistics);
        bool worldValid=!valid&&worldProbe(pixel,cached,statistics);
        if(worldValid){valid=true;candidate=vec4(0);weights=vec4(0,-1,0,0);}
        int interval=probeUpdateInterval(statistics);
        ivec2 cell=pixel/probeSpacing;
        uint hash=uint(cell.x)*73856093u^uint(cell.y)*19349663u;
        int phase=int(hash&uint(interval-1));
        float elapsed=float(frameNumber())-statistics.z;
        if(valid&&(frameNumber()&(interval-1))!=phase&&elapsed<(worldValid?64.0:float(interval*2))&&elapsed>=0.0){
            lighting=cached;reservoir=candidate;reservoirWeight=weights;reservoirWeight.y=-abs(weights.y);reflected=statistics;return;
        }
    }
#elif defined(PASS_PROBERESOLVE) && !defined(QUEUE_FALLBACK)
    if(resolveProbe(pixel,size,lighting,reservoir,reservoirWeight)){
        lighting.a=inputAt(pixel,4).a;return;
    }
#endif
    if((flags&2u)!=0u)return; // Primary unlit surfaces do not consume ray lighting.
#if defined(PASS_TRANSMISSION)
    if((flags&1u)==0u)return;
#endif
    randomState=uint(pixel.x)+uint(pixel.y)*uint(size.x)+uint(frameNumber())*9781u+1u;
    vec3 cameraRay=SafeNormalize(position.xyz-eye.xyz);
    // Rasterization already chose the visible surface. Recover its material
    // locally so culled geometry between the camera and this pixel cannot mask it.
    vec3 primaryOrigin=position.xyz-cameraRay*max(.001,length(position.xyz)*.00001);
    Hit primary;if(!trace(primaryOrigin,cameraRay,primary))return;
    RaySurface surface=loadSurface(primary,primaryOrigin,cameraRay,.0001);if(distance(surface.position,position.xyz)>max(length(position.xyz)*.0001,.003))return;
    Surface s=surface.s;vec3 V=-cameraRay;s.N=SafeNormalize(inputAt(pixel,1).xyz);s.r=inputAt(pixel,1).w;
    mat3 frame=basis(s.N);if(s.aniso<=0.0){s.T=frame[0];s.B=frame[1];}else{s.T=SafeNormalize(s.T-s.N*dot(s.N,s.T));s.B=SafeNormalize(cross(s.N,s.T));}
    vec3 geometric=SafeNormalize(inputAt(pixel,2).xyz);if(dot(geometric,geometric)<.5)geometric=surface.geometric;
    float epsilon=max(.0002,length(position.xyz)*.000004);vec3 origin=position.xyz+geometric*epsilon;
    vec4 neighbor=inputAt(clamp(pixel+ivec2(1,0),ivec2(0),size-1),0);float footprint=neighbor.a>0.0?clamp(distance(neighbor.xyz,position.xyz),.0001,.1):.0001;
#if defined(PASS_INDIRECT) || defined(PASS_PROBERESOLVE)
    randomState+=0x9e3779b9u;
    vec3 diffuse=resampledDiffuse(pixel,size,primary,s,geometric,position.xyz,origin,footprint,reservoir,reservoirWeight);
    lighting=vec4(diffuse,inputAt(pixel,4).a);
#if defined(PASS_INDIRECT)
    if(probeMode()){
        vec4 cached,candidate,weights,statistics;float age=1.0;
        bool valid=reprojectProbe(pixel,size,cached,candidate,weights,statistics);
        if(valid)age=min(cached.a+1.0,48.0);
        reflected=updateProbeStatistics(diffuse,statistics,valid);
        lighting=vec4(diffuse,age);
    }
#endif
#elif defined(PASS_TRANSMISSION)
    if(s.trans<=0.0)return;vec3 transmission=vec3(0);int channels=surface.dispersion>0.0?3:1;
    RAY_LOOP for(int c=0;c<channels;++c){int channel=surface.dispersion>0.0?c:-1;
        float ior=SpectralIor(surface.ior,surface.dispersion,channel);
        vec3 ray=SafeRefract(-V,s.N,surface.front?1.0/ior:ior);if(dot(ray,ray)<1e-12)continue;
        vec3 absorption=surface.front?surface.attenuation:vec3(1);float absorptionDistance=surface.front?surface.attenuationDistance:0.0;
        vec3 value=tracePath(position.xyz-geometric*epsilon+ray*epsilon,ray,footprint,surface.front?ior:1.0,absorption,absorptionDistance,channel,false,true);
        if(channel<0)transmission+=value;else if(channel==0)transmission.r+=value.r;else if(channel==1)transmission.g+=value.g;else transmission.b+=value.b;
    }
    transmitted=vec4(transmission,1);
#else
    vec3 ray=roughDirection(s,V);if(s.retro>0.0)ray=SafeNormalize(mix(ray,V,s.retro));
    vec3 reflection=dot(ray,geometric)>0.0?tracePath(origin+ray*epsilon,ray,footprint,1.0,vec3(1),0.0,-1,s.r<=.045&&s.aniso<=0.0,true):vec3(0);
    reflected=vec4(reflection,1);
    // The dedicated soft-shadow pass replaces these bits for area lights.
    // Keep hard visibility for all lights that do not run a soft query.
    bool softPass=dataFloat(69).z>13.5;
    float sunVisible=softPass&&dataFloat(3).x>0.0?1.0:rayVisibilityPolicy(position.xyz,geometric,SafeNormalize(sun.xyz),10000.0,clamp(unpackHalf2x16(textureAt(70).w).x,0.0,1.0));
    uint visibility=uint(clamp(sunVisible,0.0,1.0)*255.0+.5)<<16;
    RAY_LOOP for(int i=0;i<min(int(textureAt(0).x),16);++i){
        vec4 light=dataFloat(4+i*4),kind=dataFloat(7+i*4);
        vec3 delta=light.xyz-position.xyz;float distance=length(delta);
        bool within=light.w<=0.0||distance<light.w;
        bool cone=kind.y<1.5||dot(-SafeNormalize(delta),dataFloat(6+i*4).xyz)>dataFloat(6+i*4).w;
        bool softLight=softPass&&kind.z>0.0&&within&&cone;
        if(softLight||rayVisibility(position.xyz,geometric,SafeNormalize(delta),distance)>.5)visibility|=1u<<uint(i);
    }
    lighting.a=float(visibility);
#endif
}
#if defined(HARDWARE_RAY_QUERY) && defined(PASS_PROBECLASSIFY)
shared uint tileCounts[14],tilePixels[64],tileBase;
uint probeFailureReason(ivec2 p){
    bool donor=false,compatible=false;ivec2 size=dimensions.xy;
    ivec2 cell=ivec2(floor((vec2(p)-vec2(probeSpacing/2))/float(probeSpacing)));
    for(int y=0;y<2;++y)for(int x=0;x<2;++x){
        ivec2 c=cell+ivec2(x,y);
        if(any(lessThan(c,ivec2(0)))||any(greaterThanEqual(c,(size+probeSpacing-1)/probeSpacing)))continue;
        ivec2 q=probeAnchor(c,size);if(probeAt(q,surfaceBank(),0).a<=0.0)continue;
        donor=true;compatible=compatible||probeCompatibility(p,q,false,size)>0.0;
    }
    return !donor?1u:!compatible?2u:3u;
}
void classifyProbe(ivec2 pixel){
    if(any(greaterThanEqual(pixel,dimensions.xy)))return;
    vec4 lighting=vec4(0),candidate=vec4(0),weights=vec4(0);
    vec4 position=inputAt(pixel,0);bool diagnostic=material.w>.5;
    if(position.a>0.0){
        if(diagnostic)atomicAdd(tileCounts[2],1u);
        if(resolveProbe(pixel,dimensions.xy,lighting,candidate,weights)){
            lighting.a=inputAt(pixel,4).a;
            if(diagnostic)atomicAdd(tileCounts[3],1u);
        }else if(((uint(inputAt(pixel,2).a+.5)-1u)&2u)==0u){
            // Preserve even a rejected probe's partial estimate and candidates:
            // the reference path returns those when primary recovery fails.
            float hardVisibility=inputAt(pixel,4).a;
            imageStore(surfaces,ivec3(pixel,layerIndex(6)),candidate);
            imageStore(surfaces,ivec3(pixel,layerIndex(7)),weights);
            imageStore(surfaces,ivec3(pixel,4),vec4(lighting.rgb,hardVisibility));
            uint slot=atomicAdd(tileCounts[0],1u);
            tilePixels[slot]=uint(pixel.y)*uint(dimensions.x)+uint(pixel.x);
            if(diagnostic)atomicAdd(tileCounts[3u+probeFailureReason(pixel)],1u);
            return; // The queue pass writes all three outputs at this pixel.
        }else if(diagnostic)atomicAdd(tileCounts[13],1u);
    }else if(diagnostic)atomicAdd(tileCounts[12],1u);
    imageStore(surfaces,ivec3(pixel,layerIndex(6)),candidate);
    imageStore(surfaces,ivec3(pixel,layerIndex(7)),weights);
    imageStore(surfaces,ivec3(pixel,4),lighting);
}
#endif
void main(){
#if defined(HARDWARE_RAY_QUERY)
#if defined(PASS_PROBEARGS)
    if(gl_GlobalInvocationID.x!=0u||gl_GlobalInvocationID.y!=0u)return;
    uint capacity=uint(dimensions.x)*uint(dimensions.y);
    if(queueWords[11]!=0u||queueWords[0]>capacity){
        queueWords[11]=1u;queueWords[8]=0u;queueWords[9]=1u;
        queueWords[16]=uint((dimensions.x+7)/8);queueWords[17]=uint((dimensions.y+7)/8);
    }else{
        uint groups=(queueWords[0]+63u)/64u;
        queueWords[8]=min(groups,65535u);queueWords[9]=groups==0u?1u:(groups+queueWords[8]-1u)/queueWords[8];
        queueWords[16]=0u;queueWords[17]=1u;
    }
    queueWords[10]=1u;queueWords[18]=1u;return;
#elif defined(PASS_PROBECLASSIFY)
    // Compact within an 8x8 tile first: one global append per occupied tile,
    // spatially grouped rays, and optional statistics without per-pixel global
    // counter contention. Out-of-viewport lanes still reach both barriers.
    uint lane=gl_LocalInvocationIndex;
    if(lane<14u)tileCounts[lane]=0u;
    barrier();
    classifyProbe(ivec2(gl_GlobalInvocationID.xy));
    barrier();
    if(lane==0u)tileBase=tileCounts[0]>0u?atomicAdd(queueWords[0],tileCounts[0]):0u;
    barrier();
    if(lane<tileCounts[0]){
        uint index=tileBase+lane,capacity=uint(dimensions.x)*uint(dimensions.y);
        if(index<capacity)queueWords[24u+index]=tilePixels[lane];
        else atomicExchange(queueWords[11],1u);
    }
    if(material.w>.5&&lane>0u&&lane<14u&&tileCounts[lane]>0u)atomicAdd(queueWords[lane],tileCounts[lane]);
    return;
#endif
    ivec2 pixel=ivec2(gl_GlobalInvocationID.xy),size=dimensions.xy;
#if defined(QUEUE_FALLBACK)
    uint index=(gl_WorkGroupID.x+gl_WorkGroupID.y*gl_NumWorkGroups.x)*64u+gl_LocalInvocationIndex;
    if(index>=min(queueWords[0],uint(size.x)*uint(size.y)))return;
    uint address=queueWords[24u+index];pixel=ivec2(int(address%uint(size.x)),int(address/uint(size.x)));
#endif
#if defined(PASS_INDIRECT)
    if(probeMode()){
        if(any(greaterThanEqual(pixel,(size+probeSpacing-1)/probeSpacing)))return;
        pixel=probeAnchor(pixel,size);
    }
#endif
    if(any(greaterThanEqual(pixel,size)))return;
#if defined(PASS_SOFTSHADOWS)
    vec4 first,second;evaluateShadows(pixel,size,first,second);imageStore(surfaces,ivec3(pixel,13),first);imageStore(surfaces,ivec3(pixel,14),second);return;
#endif
#if defined(PASS_INDIRECT) && defined(ENABLE_NEE_GI)
    if(probeMode()){rcRecordingDependencies=true;rcTraceLow=inputAt(pixel,0).xyz;rcTraceHigh=rcTraceLow;}
#endif
    vec4 reflected,lighting,transmitted,reservoir,weights;evaluateRays(pixel,size,reflected,lighting,transmitted,reservoir,weights);
#if defined(PASS_INDIRECT)
    if(probeMode()){
        if(isProbe(pixel,size)){
            imageStore(surfaces,probeAddress(pixel,surfaceBank(),0),lighting);
            imageStore(surfaces,probeAddress(pixel,surfaceBank(),1),reservoir);
            imageStore(surfaces,probeAddress(pixel,surfaceBank(),2),weights);
            imageStore(surfaces,probeAddress(pixel,surfaceBank(),3),reflected);
#if defined(ENABLE_NEE_GI)
            float valid=inputAt(pixel,0).a>0.0&&lighting.a>0.0?1.0:0.0;
            imageStore(surfaces,probeAddress(pixel,surfaceBank(),4),vec4(rcTraceLow,valid));
            imageStore(surfaces,probeAddress(pixel,surfaceBank(),5),vec4(rcTraceHigh,valid));
#endif
        }
        return;
    }
#endif
#if defined(PASS_INDIRECT) || defined(PASS_PROBERESOLVE)
    imageStore(surfaces,ivec3(pixel,layerIndex(6)),reservoir);imageStore(surfaces,ivec3(pixel,layerIndex(7)),weights);imageStore(surfaces,ivec3(pixel,4),lighting);
#elif defined(PASS_TRANSMISSION)
    imageStore(surfaces,ivec3(pixel,5),transmitted);
#else
    imageStore(surfaces,ivec3(pixel,3),reflected);imageStore(surfaces,ivec3(pixel,4),lighting);imageStore(surfaces,ivec3(pixel,5),vec4(0));
#endif
#else
#if defined(PASS_SOFTSHADOWS)
    evaluateShadows(ivec2(gl_FragCoord.xy),ivec2(viewport),outputColor,outputLighting);return;
#endif
    ivec2 pixel=ivec2(gl_FragCoord.xy),size=ivec2(viewport);
#if defined(PASS_INDIRECT)
    if(probeMode())pixel=probeAnchor(pixel,size);
#endif
#if defined(PASS_INDIRECT) && defined(ENABLE_NEE_GI)
    if(probeMode()){rcRecordingDependencies=true;rcTraceLow=inputAt(pixel,0).xyz;rcTraceHigh=rcTraceLow;}
#endif
    evaluateRays(pixel,size,outputColor,outputLighting,outputTransmission,outputReservoir,outputReservoirWeight);
#if defined(PASS_INDIRECT) && defined(ENABLE_NEE_GI)
    float valid=probeMode()&&inputAt(pixel,0).a>0.0&&outputLighting.a>0.0?1.0:0.0;
    outputDependencyLow=vec4(rcTraceLow,valid);outputDependencyHigh=vec4(rcTraceHigh,valid);
#endif
#endif
}

#endif
