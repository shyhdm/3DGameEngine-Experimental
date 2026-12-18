#if defined(PASS_AAINPUTS)
#define PASS_RAYINPUTS
#endif
#if defined(PASS_AODEPTH)
#define PASS_LIT
#endif
#if defined(PASS_PROBEDEBUG)
#if defined(VERTEX_SHADER)
uniform sampler2DArray probeSurfaces;
uniform mat4 probeVP;
uniform vec2 probeSize;
uniform int probeMetaLayer,probeLevel,probeLevelOffset;
flat out vec3 probeColor;
void main(){
    ivec2 size=ivec2(probeSize);vec3 position=vec3(0);bool valid=false;
        int index=gl_VertexID+probeLevelOffset;
        ivec3 address=ivec3(index%size.x,(index/size.x)%size.y,probeMetaLayer+index/(size.x*size.y));
        vec4 meta=texelFetch(probeSurfaces,address,0);
        valid=meta.w>=256.0;position=meta.xyz;
        if(probeLevel==0)probeColor=vec3(.1,1,.3);
        else if(probeLevel==1)probeColor=vec3(.1,.65,1);
        else if(probeLevel==2)probeColor=vec3(1,.5,.08);
        else if(probeLevel==3)probeColor=vec3(1,.15,.5);
        else if(probeLevel==4)probeColor=vec3(.65,.25,1);
        else if(probeLevel==5)probeColor=vec3(.1,1,1);
        else probeColor=vec3(1,1,.2);
        gl_PointSize=6.0;
    if(!valid||any(isnan(position))||any(isinf(position))){gl_Position=vec4(2,2,2,1);return;}
    gl_Position=probeVP*vec4(position,1);
    // Offset the diagnostic markers slightly to avoid depth fighting.
    gl_Position.z-=gl_Position.w*.00002;
}
#endif
#if defined(FRAGMENT_SHADER)
flat in vec3 probeColor;
layout(location=0) out vec4 outputColor;
layout(location=1) out vec4 flareEmission;
void main(){
    vec2 p=gl_PointCoord*2.0-1.0;float radius=dot(p,p);if(radius>1.0)discard;
    outputColor=vec4(probeColor*(.55+.45*sqrt(max(1.0-radius,0.0))),1);
    flareEmission=vec4(0);
}
#endif
#else
#if defined(PASS_REFLECTIONINPUTS)
#define PASS_LIT
#endif
#if defined(PASS_GIINPUTS)
#define PASS_LIT
#endif
#if defined(PASS_RAYINPUTS)
#define PASS_LIT
#endif
#if defined(PASS_SCATTERDEPTH)
#define PASS_LIT
#endif
#if defined(PASS_SCATTER)
#define PASS_LIT
#endif
#if defined(PASS_LITCLASSIC) || defined(PASS_LITCLASSICPUNCTUAL)
#define PASS_LIT
#define BASIC_PBR
#define CLASSIC_LIGHTING
#endif
#if defined(PASS_LITBASIC) || defined(PASS_LITBASICPUNCTUAL)
#define PASS_LIT
#define BASIC_PBR
#endif
uniform bool terrainPomFieldEnabled=false;
uniform vec4 terrainPomFieldBounds;
uniform bool terrainSurfaceEnabled;
uniform bool terrainPomShadows=false;
uniform samplerBuffer terrainPomField;
uniform vec3 terrainPomFadeOrigin;
uniform vec2 terrainPomFadeRange=vec2(30,80);
// Geometry remains shared by the camera and light height-field traces.
#if defined(VERTEX_SHADER)
out TERRAIN_GEOMETRY {
    flat mat4 localFromWorld;
    flat vec4 textureU,textureV;
    flat vec4 info,bounds;
    flat vec4 fieldSeed;
} terrainGeometry;
#else
in TERRAIN_GEOMETRY {
    flat mat4 localFromWorld;
    flat vec4 textureU,textureV;
    flat vec4 info,bounds;
    flat vec4 fieldSeed;
} terrainGeometry;
#endif
// =================== Vertex ===================
#if defined(VERTEX_SHADER)
layout(location = 0) in vec3 position;
uniform bool terrainGpu;
uniform float terrainSkirt;
uniform sampler2D terrainHeights,terrainColors;
uniform vec4 terrainRect;
uniform vec4 terrainEdges;
uniform vec4 terrainBounds;
uniform vec2 terrainLimit,terrainMorph;
uniform vec3 terrainCamera;
uniform mat4 terrainWorld,terrainTextureMatrix;
uniform bool terrainBatch;
uniform sampler2DArray terrainBatchHeights,terrainBatchColors;
uniform samplerBuffer terrainPatchData;
vec4 patchRect,patchEdges,patchBounds;
vec2 patchLimit,patchMorph;
vec3 patchCamera;
mat4 patchWorld,patchTexture;
float patchSkirt;int patchLayer;
vec4 TerrainRecord(int offset){return texelFetch(terrainPatchData,gl_InstanceID*18+offset);}
mat4 TerrainMatrix(int offset){return mat4(TerrainRecord(offset),TerrainRecord(offset+1),TerrainRecord(offset+2),TerrainRecord(offset+3));}
void TerrainSetup(){
    if(terrainBatch){patchWorld=TerrainMatrix(0);patchTexture=TerrainMatrix(4);patchRect=TerrainRecord(8);patchEdges=TerrainRecord(9);patchBounds=TerrainRecord(10);vec4 limits=TerrainRecord(11);patchLimit=limits.xy;patchMorph=limits.zw;vec4 camera=TerrainRecord(12);patchCamera=camera.xyz;patchSkirt=camera.w;patchLayer=int(TerrainRecord(13).x);}
    else{patchWorld=terrainWorld;patchTexture=terrainTextureMatrix;patchRect=terrainRect;patchEdges=terrainEdges;patchBounds=terrainBounds;patchLimit=terrainLimit;patchMorph=terrainMorph;patchCamera=terrainCamera;patchSkirt=terrainSkirt;patchLayer=0;}
}
float TerrainHeightTexel(ivec2 p){return terrainBatch?texelFetch(terrainBatchHeights,ivec3(p,patchLayer),0).r:texelFetch(terrainHeights,p,0).r;}
vec3 TerrainColorTexel(ivec2 p){return terrainBatch?texelFetch(terrainBatchColors,ivec3(p,patchLayer),0).rgb:texelFetch(terrainColors,p,0).rgb;}
vec2 terrainCoordinate;
float TerrainHeight(vec2 c) {
    c=clamp(c,vec2(0),vec2(patchRect.w));
    ivec2 p=min(ivec2(c),ivec2(patchRect.w)-1);vec2 f=c-vec2(p);
    float a=TerrainHeightTexel(p),b=TerrainHeightTexel(p+ivec2(1,0));
    float d=TerrainHeightTexel(p+ivec2(1,1)),e=TerrainHeightTexel(p+ivec2(0,1));
    return f.x+f.y<=1.0?a+(b-a)*f.x+(e-a)*f.y:d+(e-d)*(1.0-f.x)+(b-d)*(1.0-f.y);
}
vec3 GetPosition() {
    if(!terrainGpu)return position;TerrainSetup();
    vec2 c=min(patchRect.xy+position.xz*patchRect.z,patchLimit);
    float edge=1.0;
    if(c.x<=0.0)edge=max(edge,patchEdges.x);if(c.x>=patchRect.w)edge=max(edge,patchEdges.y);
    if(c.y<=0.0)edge=max(edge,patchEdges.z);if(c.y>=patchRect.w)edge=max(edge,patchEdges.w);
    if(edge>1.0)c=floor(c/(patchRect.z*edge))*(patchRect.z*edge);
    vec3 original=vec3(c.x/patchRect.w-.5,.5+TerrainHeight(c),c.y/patchRect.w-.5);
    float d=length((patchWorld*vec4(original,1)).xyz-patchCamera);
    float a=clamp((d-patchMorph.x*edge)/((patchMorph.y-patchMorph.x)*edge),0.0,1.0);
    vec2 target=floor(c/(2.0*patchRect.z*edge))*(2.0*patchRect.z*edge);
    if(c.x>=patchRect.w)target.x=c.x;if(c.y>=patchRect.w)target.y=c.y;
    float height=mix(original.y-.5,TerrainHeight(target),a);
    terrainCoordinate=mix(c,target,a);
    vec2 clipped=clamp(terrainCoordinate,(patchBounds.xy+.5)*patchRect.w,(patchBounds.zw+.5)*patchRect.w);
    if(any(notEqual(clipped,terrainCoordinate)))height=TerrainHeight(clipped);
    terrainCoordinate=clipped;
    float skirt=position.y<0.0&&(terrainCoordinate.x<=0.0||terrainCoordinate.y<=0.0||terrainCoordinate.x>=patchRect.w||terrainCoordinate.y>=patchRect.w)?patchSkirt:0.0;
    return vec3(terrainCoordinate.x/patchRect.w-.5,.5+height-skirt,terrainCoordinate.y/patchRect.w-.5);
}
vec2 TerrainUV(vec3 position) {vec3 local=(patchTexture*vec4(position,1)).xyz;return vec2(local.x/200.0+.5,.5-local.z/200.0);}
vec3 TerrainNormal() {
    vec2 l=max(terrainCoordinate-vec2(1,0),vec2(0)),r=min(terrainCoordinate+vec2(1,0),vec2(patchRect.w));
    vec2 b=max(terrainCoordinate-vec2(0,1),vec2(0)),t=min(terrainCoordinate+vec2(0,1),vec2(patchRect.w));
    return normalize(cross(vec3(0,TerrainHeight(t)-TerrainHeight(b),(t.y-b.y)/patchRect.w),vec3((r.x-l.x)/patchRect.w,TerrainHeight(r)-TerrainHeight(l),0)));
}
vec4 TerrainFieldSeed(vec2 point){
    if(any(lessThan(point,terrainPomFieldBounds.xy))||any(greaterThan(point,terrainPomFieldBounds.zw)))return vec4(0,0,0,-1);
    int node=0;
    for(int depth=0;depth<24;++depth){
        vec4 region=texelFetch(terrainPomField,node*2);if(region.w>=0.0)return region;
        int quadrant=(point.x>=region.x+region.z*.5?1:0)+(point.y>=region.y+region.z*.5?2:0);
        node=int(texelFetch(terrainPomField,node*2+1)[quadrant]);if(node<0)break;
    }
    return vec4(0,0,0,-1);
}
void TerrainGeometrySetup(mat4 model,vec3 vertexWorld){
    terrainGeometry.localFromWorld=mat4(1);terrainGeometry.textureU=vec4(0);terrainGeometry.textureV=vec4(0);
    terrainGeometry.info=vec4(0);terrainGeometry.bounds=vec4(-.5,-.5,.5,.5);terrainGeometry.fieldSeed=vec4(0,0,0,-1);
    if(!terrainGpu)return;
    terrainGeometry.localFromWorld=inverse(model);
    terrainGeometry.textureU=vec4(patchTexture[0].x,patchTexture[1].x,patchTexture[2].x,patchTexture[3].x);
    terrainGeometry.textureV=-vec4(patchTexture[0].z,patchTexture[1].z,patchTexture[2].z,patchTexture[3].z);
    terrainGeometry.info=vec4(patchRect.w,float(patchLayer),length(model[1].xyz),1);terrainGeometry.bounds=patchBounds;
    // A seed is only a traversal hint. Far vertices skip it; near fragments can still query from the root.
    float seedDistance=mix(terrainPomFadeRange.x,terrainPomFadeRange.y,.4);
    bool needSeed=terrainSurfaceEnabled;
#if defined(PASS_SHADOW)
    needSeed=needSeed&&terrainPomShadows;
#endif
    if(terrainPomFieldEnabled&&needSeed&&distance(vertexWorld,terrainPomFadeOrigin)<seedDistance){
        vec2 center=(patchBounds.xy+patchBounds.zw)*.5;
        terrainGeometry.fieldSeed=TerrainFieldSeed((patchTexture*vec4(center.x,0,center.y,1)).xz);
    }
    if(terrainPomFieldEnabled){mat4 rootToLocal=inverse(patchTexture);
        vec3 low=(rootToLocal*vec4(terrainPomFieldBounds.x,0,terrainPomFieldBounds.y,1)).xyz;
        vec3 high=(rootToLocal*vec4(terrainPomFieldBounds.z,0,terrainPomFieldBounds.w,1)).xyz;
        terrainGeometry.bounds=vec4(min(low.xz,high.xz),max(low.xz,high.xz));}
}
vec4 TerrainColor() {
    ivec2 p=min(ivec2(terrainCoordinate),ivec2(patchRect.w)-1);vec2 f=terrainCoordinate-vec2(p);
    return vec4(mix(mix(TerrainColorTexel(p),TerrainColorTexel(p+ivec2(1,0)),f.x),mix(TerrainColorTexel(p+ivec2(0,1)),TerrainColorTexel(p+ivec2(1,1)),f.x),f.y),1);
}

layout(location=14) in vec4 jointIndices;
layout(location=15) in vec4 jointWeights;
uniform bool skinned;
uniform samplerBuffer jointMatrices;
mat4 JointMatrix(int index){int first=index*4;return mat4(texelFetch(jointMatrices,first),texelFetch(jointMatrices,first+1),texelFetch(jointMatrices,first+2),texelFetch(jointMatrices,first+3));}
mat4 SkinMatrix(){if(!skinned)return mat4(1);mat4 m=mat4(0);for(int j=0;j<4;++j)if(jointWeights[j]>0)m+=JointMatrix(int(jointIndices[j]))*jointWeights[j];return m;}

layout(location = 3) in vec2 batchSurface;
layout(location = 4) in mat4 instanceModel;
layout(location = 9) in vec4 instanceColor;
uniform bool instanceColors;
#if defined(PASS_RAYINPUTS)
uniform float raySurfaceId;
uniform samplerBuffer rayMotionLookup;
flat out float rayCacheToken;
flat out float raySurfaceToken;
out vec4 rayPreviousPosition;
#endif
layout(location = 8) in float transformIndex;
uniform mat4 model;
uniform bool instanced;
uniform mat4 instanceRotation;
uniform bool uniformScaleInstances;
uniform bool indexedTransforms;
uniform samplerBuffer transformMatrices;
mat4 GetIndexedModel()
{
    int first = int(transformIndex + 0.5) * 4;
    return mat4(texelFetch(transformMatrices,first),texelFetch(transformMatrices,first+1),texelFetch(transformMatrices,first+2),texelFetch(transformMatrices,first+3));
}
mat4 GetObjectModel() { if(terrainBatch)return TerrainMatrix(0);return indexedTransforms ? GetIndexedModel() : (instanced ? instanceModel * instanceRotation : model); }
uniform mat4 lightSpaceMatrix;
layout(location=2) in vec2 pbrUV0;
layout(location=10) in vec2 pbrUV1;
layout(location=11) in vec2 pbrUV2;
layout(location=12) in vec4 pbrColor;
layout(location=13) in vec4 pbrTangent;
#if defined(PASS_COLLISION)
layout(location=1) in vec3 color;
uniform mat4 mvp;
out vec3 collisionColor;
uniform bool overrideCollisionColor;
uniform vec3 collisionTint;
void main() { collisionColor=overrideCollisionColor?collisionTint:color; gl_Position=mvp*SkinMatrix()*vec4(GetPosition(),1.0); }
#elif defined(PASS_OUTLINE)
void main()
{
    vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);
    gl_Position=vec4(p*2.0-1.0,0.0,1.0);
}
#elif defined(PASS_WIREFRAME)
uniform mat4 mvp;
void main() {vec3 local=GetPosition();gl_Position=terrainBatch?TerrainMatrix(14)*vec4(local,1.0):mvp*SkinMatrix()*vec4(local,1.0);}
#elif defined(PASS_SELECTION)
uniform mat4 mvp;
void main() {vec3 local=GetPosition();gl_Position=terrainBatch?TerrainMatrix(14)*vec4(local,1.0):(indexedTransforms?GetIndexedModel():mvp)*SkinMatrix()*vec4(local,1.0);}
#elif defined(PASS_AOOPAQUE)
uniform mat4 mvp;
out vec3 aoWorld;
void main() {
    aoWorld=(model*vec4(position,1.0)).xyz;
    gl_Position=mvp*vec4(position,1.0);
}
#elif defined(PASS_SHADOW)
out vec2 shadowUV0,shadowUV1,shadowUV2;out float shadowAlpha;out vec3 shadowWorldPosition;
layout(location=1) in vec3 normal;out vec3 shadowWorldNormal,shadowSurfaceUV;
void main() {vec3 local=GetPosition();vec4 world=GetObjectModel()*SkinMatrix()*vec4(local,1.0);TerrainGeometrySetup(GetObjectModel(),world.xyz);shadowUV0=terrainGpu?TerrainUV(local):pbrUV0;shadowUV1=terrainGpu?shadowUV0:pbrUV1;shadowUV2=terrainGpu?shadowUV0:pbrUV2;shadowAlpha=pbrColor.a;shadowWorldPosition=world.xyz;shadowWorldNormal=transpose(inverse(mat3(GetObjectModel())))*(terrainGpu?TerrainNormal():normal);shadowSurfaceUV=terrainGpu?vec3((terrainCoordinate+.5)/(patchRect.w+1.0),float(patchLayer*4)):vec3(0);gl_Position=lightSpaceMatrix*world; }
#else
layout(location = 1) in vec3 normal;
uniform bool softGpu;
uniform bool softAuthoredFrame;
uniform samplerBuffer softPositions;
uniform usamplerBuffer softRanges;
uniform usamplerBuffer softFaces;

vec3 GetNormal()
{
    if(terrainGpu)return TerrainNormal();
    if(!softGpu||softAuthoredFrame) return normal;
    uvec2 range=texelFetch(softRanges,gl_VertexID).rg;
    vec3 sum=vec3(0.0);
    for(uint j=0u;j<range.y;++j)
    {
        int offset=int(range.x+j*3u);
        int a=int(texelFetch(softFaces,offset).r);
        int b=int(texelFetch(softFaces,offset+1).r);
        int c=int(texelFetch(softFaces,offset+2).r);
        vec3 p=texelFetch(softPositions,a).xyz;
        vec3 q=texelFetch(softPositions,b).xyz;
        vec3 r=texelFetch(softPositions,c).xyz;
        sum+=cross(q-p,r-p);
    }
    return dot(sum,sum)>1e-16 ? normalize(sum) : vec3(0,1,0);
}

uniform mat4 mvp;
out VS_OUT
{
    vec4 lightPosition;
    vec2 uv;
    vec2 uv1,uv2;vec4 vertexColor,worldTangent;
    vec3 worldPosition;
    vec3 terrainSurfaceUV;
    vec3 worldNormal;
    vec3 tint;
    flat vec2 surface;
} v;
void main()
{
    mat4 objectModel = GetObjectModel();
#if defined(PASS_RAYINPUTS)
    raySurfaceToken=instanced&&instanceColors?instanceColor.a:raySurfaceId;
    rayCacheToken=texelFetch(rayMotionLookup,int(raySurfaceToken+.5)*5+4).z;
#endif
    mat4 skin=SkinMatrix();vec3 posedPosition=vec3(skin*vec4(GetPosition(),1));
    vec3 posedNormal=GetNormal();if(skinned)posedNormal=transpose(inverse(mat3(skin)))*posedNormal;
    vec4 worldPosition = objectModel * vec4(posedPosition,1.0);
    TerrainGeometrySetup(objectModel,worldPosition.xyz);
#if defined(PASS_RAYINPUTS)
    int record=int(raySurfaceToken+.5)*5;vec4 previousInfo=texelFetch(rayMotionLookup,record+4);
    vec4 previousPosition=worldPosition;
    if(skinned&&previousInfo.w>0.0){
        mat4 previousSkin=mat4(0);
        for(int j=0;j<4;++j)if(jointWeights[j]>0.0){int p=int(previousInfo.w)+int(jointIndices[j])*4;previousSkin+=mat4(texelFetch(rayMotionLookup,p),texelFetch(rayMotionLookup,p+1),texelFetch(rayMotionLookup,p+2),texelFetch(rayMotionLookup,p+3))*jointWeights[j];}
        previousPosition=previousSkin*vec4(GetPosition(),1);
    }else{mat4 delta=mat4(texelFetch(rayMotionLookup,record),texelFetch(rayMotionLookup,record+1),texelFetch(rayMotionLookup,record+2),texelFetch(rayMotionLookup,record+3));previousPosition=delta*worldPosition;}
    rayPreviousPosition=vec4(previousPosition.xyz,previousInfo.x);
#endif
    v.lightPosition = lightSpaceMatrix * worldPosition;
    v.uv = terrainGpu?TerrainUV(posedPosition):pbrUV0;v.uv1=terrainGpu?v.uv:pbrUV1;v.uv2=terrainGpu?v.uv:pbrUV2;v.vertexColor=terrainGpu?TerrainColor():pbrColor;
    v.worldTangent=vec4(mat3(objectModel)*mat3(skin)*pbrTangent.xyz,pbrTangent.w*(determinant(mat3(objectModel))<0.0?-1.0:1.0));
    v.worldPosition = worldPosition.xyz;
    v.terrainSurfaceUV=terrainGpu?vec3((terrainCoordinate+.5)/(patchRect.w+1.0),float(patchLayer*4)):vec3(0);
    // The explicit uniform-scale contract avoids the per-vertex inverse for rigid instances.
    v.worldNormal = uniformScaleInstances ? mat3(objectModel) * posedNormal : transpose(inverse(mat3(objectModel))) * posedNormal;
    v.tint = instanceColors ? instanceColor.rgb : vec3(1.0);
    v.surface = batchSurface;
    gl_Position = terrainBatch ? (TerrainMatrix(14)*vec4(posedPosition,1.0)) : (instanced || indexedTransforms) ? (mvp * objectModel * vec4(posedPosition,1.0)) : (mvp * vec4(posedPosition,1.0));
}
#endif
#endif

// =================== Fragment ===================
#if defined(FRAGMENT_SHADER)
#if !defined(PASS_COLLISION) && !defined(PASS_WIREFRAME) && !defined(PASS_SELECTION) && !defined(PASS_OUTLINE)
uniform vec3 cameraPosition;
uniform sampler2DArray terrainSurfaceColor,terrainSurfaceNormalRoughness,terrainSurfaceAoHeight,terrainSurfaceWeights,terrainHeightBounds;
uniform vec4 terrainSurfaceInfo[16],terrainSurfaceMaterial[16];
uniform bool terrainBatch;
uniform sampler2D terrainHeights;
uniform sampler2DArray terrainBatchHeights;

uniform int terrainPomHeightOffset;
float TerrainFieldHeightFetch(int index){return texelFetch(terrainPomField,terrainPomHeightOffset+index/4)[index%4];}
struct TerrainBaseCell{ivec2 cell;vec4 corners;bool valid;int fieldNode;vec4 fieldRegion;};
TerrainBaseCell TerrainBaseCache(){
    TerrainBaseCell cache;cache.valid=false;
    if(terrainPomFieldEnabled&&terrainGeometry.fieldSeed.z>0.0&&terrainGeometry.fieldSeed.w>=0.0){
        cache.valid=true;cache.cell=ivec2(-1);cache.fieldRegion=terrainGeometry.fieldSeed;
    }
    return cache;
}
int TerrainFieldFind(vec2 point){
    if(any(lessThan(point,terrainPomFieldBounds.xy))||any(greaterThan(point,terrainPomFieldBounds.zw)))return -1;
    int node=0;
    for(int depth=0;depth<24;++depth){
        vec4 region=texelFetch(terrainPomField,node*2);if(region.w>=0.0)return node;
        int quadrant=(point.x>=region.x+region.z*.5?1:0)+(point.y>=region.y+region.z*.5?2:0);
        node=int(texelFetch(terrainPomField,node*2+1)[quadrant]);if(node<0)return -1;
    }
    return -1;
}
float TerrainFieldHeightCached(vec2 local,inout TerrainBaseCell cache){
    vec2 point=vec2(dot(terrainGeometry.textureU.xz,local)+terrainGeometry.textureU.w,-dot(terrainGeometry.textureV.xz,local)-terrainGeometry.textureV.w);
    bool inside=cache.valid&&all(greaterThanEqual(point,cache.fieldRegion.xy))&&all(lessThan(point,cache.fieldRegion.xy+cache.fieldRegion.zz));
    if(!inside){
        int node=TerrainFieldFind(point);cache.valid=false;
        if(node<0)return 0.0;
        cache.fieldNode=node;cache.fieldRegion=texelFetch(terrainPomField,node*2);
    }
    vec2 coordinate=clamp((point-cache.fieldRegion.xy)*32.0/cache.fieldRegion.z,vec2(0),vec2(32));
    ivec2 cell=min(ivec2(coordinate),ivec2(31));vec2 f=coordinate-vec2(cell);
    if(!cache.valid||any(notEqual(cell,cache.cell))){
        int start=int(cache.fieldRegion.w)+cell.y*33+cell.x;
        cache.corners=vec4(TerrainFieldHeightFetch(start),TerrainFieldHeightFetch(start+1),TerrainFieldHeightFetch(start+34),TerrainFieldHeightFetch(start+33));
        cache.cell=cell;cache.valid=true;
    }
    vec4 h=cache.corners;
    return f.x+f.y<=1.0?h.x+(h.y-h.x)*f.x+(h.w-h.x)*f.y:h.z+(h.w-h.z)*(1.0-f.x)+(h.y-h.z)*(1.0-f.y);
}
float TerrainBaseHeightCached(vec2 local,inout TerrainBaseCell cache){
    if(terrainPomFieldEnabled)return TerrainFieldHeightCached(local,cache);
    float resolution=terrainGeometry.info.x;
    vec2 c=clamp((local+.5)*resolution,vec2(0),vec2(resolution));
    ivec2 p=min(ivec2(c),ivec2(resolution)-1);vec2 f=c-vec2(p);int layer=int(terrainGeometry.info.y);
    if(!cache.valid||any(notEqual(cache.cell,p))){
        float a,b,d,e;
    if(terrainBatch){
        a=texelFetch(terrainBatchHeights,ivec3(p,layer),0).r;b=texelFetch(terrainBatchHeights,ivec3(p+ivec2(1,0),layer),0).r;
        d=texelFetch(terrainBatchHeights,ivec3(p+ivec2(1,1),layer),0).r;e=texelFetch(terrainBatchHeights,ivec3(p+ivec2(0,1),layer),0).r;
    }else{
        a=texelFetch(terrainHeights,p,0).r;b=texelFetch(terrainHeights,p+ivec2(1,0),0).r;
        d=texelFetch(terrainHeights,p+ivec2(1,1),0).r;e=texelFetch(terrainHeights,p+ivec2(0,1),0).r;
    }
        cache.corners=vec4(a,b,d,e);cache.cell=p;cache.valid=true;
    }
    float a=cache.corners.x,b=cache.corners.y,d=cache.corners.z,e=cache.corners.w;
    return f.x+f.y<=1.0?a+(b-a)*f.x+(e-a)*f.y:d+(e-d)*(1.0-f.x)+(b-d)*(1.0-f.y);
}
float TerrainBaseHeight(vec2 local){
    TerrainBaseCell cache;cache.valid=false;
    return TerrainBaseHeightCached(local,cache);
}
vec2 TerrainBaseGradientCached(vec2 local,TerrainBaseCell cache){
    float epsilon=.1/max(terrainGeometry.info.x,1.0);
    vec2 lo=clamp(local-vec2(epsilon),terrainGeometry.bounds.xy,terrainGeometry.bounds.zw);
    vec2 hi=clamp(local+vec2(epsilon),terrainGeometry.bounds.xy,terrainGeometry.bounds.zw);
    float hx=TerrainBaseHeightCached(vec2(hi.x,local.y),cache);
    float lx=TerrainBaseHeightCached(vec2(lo.x,local.y),cache);
    float hy=TerrainBaseHeightCached(vec2(local.x,hi.y),cache);
    float ly=TerrainBaseHeightCached(vec2(local.x,lo.y),cache);
    return vec2((hx-lx)/max(hi.x-lo.x,1e-8),(hy-ly)/max(hi.y-lo.y,1e-8));
}
vec2 TerrainBaseGradient(vec2 local){
    TerrainBaseCell cache;cache.valid=false;
    return TerrainBaseGradientCached(local,cache);
}
float TerrainRayExit(vec3 origin,vec3 direction){
    float limit=1e20;
    for(int axis=0;axis<2;++axis){
        float p=axis==0?origin.x:origin.z,v=axis==0?direction.x:direction.z;
        float lo=terrainGeometry.bounds[axis],hi=terrainGeometry.bounds[axis+2];
        if(abs(v)>1e-10)limit=min(limit,(p-(v>0.0?lo:hi))/v);
    }
    return max(limit,0.0);
}
float TerrainTraceDepth(vec3 localOrigin,vec3 localRay,float distance,float amplitude){
    vec3 p=localOrigin-localRay*distance;
    return (TerrainBaseHeight(p.xz)-p.y+.5)*terrainGeometry.info.z/max(amplitude,1e-6);
}
float TerrainTraceDepthCached(vec3 localOrigin,vec3 localRay,float distance,float amplitude,inout TerrainBaseCell cache){
    vec3 p=localOrigin-localRay*distance;
    return (TerrainBaseHeightCached(p.xz,cache)-p.y+.5)*terrainGeometry.info.z/max(amplitude,1e-6);
}
struct TerrainSurfaceResult{vec3 color,normal;float roughness,ao,coverage,rayDepth,visibility;};
uniform mat4 terrainViewProjection;
vec3 SrgbToLinear(vec3 c)
{
    return mix(c/12.92,pow((c+0.055)/1.055,vec3(2.4)),step(vec3(0.04045),c));
}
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
bool TerrainPatternUpdate(vec2 uv,inout vec3 key,inout TerrainPatternData pattern){
    vec2 grid=mat2(1,0,-.57735026919,1.15470053838)*uv*.65,cell=floor(grid),f=fract(grid);vec2 a,b,c;vec3 weights;
    bool upper=f.x+f.y>=1.0;vec3 next=vec3(cell,upper?1.0:0.0);
    if(!upper){a=cell;b=cell+vec2(1,0);c=cell+vec2(0,1);weights=vec3(1.0-f.x-f.y,f.x,f.y);}
    else{a=cell+vec2(1);b=cell+vec2(0,1);c=cell+vec2(1,0);weights=vec3(f.x+f.y-1.0,1.0-f.x,1.0-f.y);}
    weights=pow(max(weights,vec3(0)),vec3(2));weights/=max(dot(weights,vec3(1)),1e-8);pattern.weights=weights;
    bool changed=any(notEqual(key,next));
    if(changed){pattern.a=TerrainPatternTransform(a);pattern.b=TerrainPatternTransform(b);pattern.c=TerrainPatternTransform(c);key=next;}
    return changed;
}
vec3 TerrainHeightLods(vec2 dx,vec2 dy,TerrainPatternData pattern){
    vec3 lods;
    for(int patch=0;patch<3;++patch){
        vec4 transform=patch==0?pattern.a:(patch==1?pattern.b:pattern.c);
        mat2 rotation=mat2(transform.z,transform.w,-transform.w,transform.z);
        vec2 patchDx=rotation*dx,patchDy=rotation*dy;
        lods[patch]=max(0.0,log2(max(length(patchDx),length(patchDy))*float(textureSize(terrainSurfaceAoHeight,0).x)));
    }
    return lods;
}
vec2 TerrainNormalGradient(vec3 encoded){
    vec3 n=encoded*2.0-1.0;return -n.xy/max(abs(n.z),max(max(abs(n.x),abs(n.y))/128.0,1e-4));
}
vec4 TerrainSample(sampler2DArray image,vec2 uv,float layer,vec2 dx,vec2 dy,TerrainPatternData pattern,int kind){
    vec4 mean=textureLod(image,vec3(.5,.5,layer),16.0),mixed=vec4(0);
    if(kind==2)mean.rgb=SrgbToLinear(mean.rgb);
    vec2 meanGradient=vec2(0);if(kind==1)meanGradient=TerrainNormalGradient(mean.xyz);
    float contrast=inversesqrt(dot(pattern.weights,pattern.weights));
    for(int patch=0;patch<3;++patch){
        vec4 transform=patch==0?pattern.a:(patch==1?pattern.b:pattern.c);
        mat2 rotation=mat2(transform.z,transform.w,-transform.w,transform.z);
        vec2 patchDx=rotation*dx,patchDy=rotation*dy;
        float heightLod=max(0.0,log2(max(length(patchDx),length(patchDy))*float(textureSize(image,0).x)));
        vec4 v=kind==0?textureLod(image,vec3(rotation*uv+transform.xy,layer),heightLod):textureGrad(image,vec3(rotation*uv+transform.xy,layer),patchDx,patchDy);
        if(kind==2)v.rgb=SrgbToLinear(v.rgb);
        if(kind==1){vec2 g=transpose(rotation)*(TerrainNormalGradient(v.xyz)-meanGradient);mixed.xy+=g*pattern.weights[patch];mixed.w+=(v.w-mean.w)*pattern.weights[patch];}
        else mixed+=(v-mean)*pattern.weights[patch];
    }
    if(kind==1){vec2 g=mixed.xy*contrast;return vec4(normalize(vec3(-g,1.0))*.5+.5,clamp(mean.w+mixed.w*contrast,0.0,1.0));}
    return clamp(mean+mixed*contrast,0.0,1.0);
}
float TerrainHeightValue(vec2 uv,float layer,TerrainPatternData pattern,vec3 lods,float mean){
    float mixed=0.0;
    for(int patch=0;patch<3;++patch){
        vec4 transform=patch==0?pattern.a:(patch==1?pattern.b:pattern.c);
        mat2 rotation=mat2(transform.z,transform.w,-transform.w,transform.z);
        float value=textureLod(terrainSurfaceAoHeight,vec3(rotation*uv+transform.xy,layer),lods[patch]).g;
        mixed+=(value-mean)*pattern.weights[patch];
    }
    return clamp(mean+mixed*inversesqrt(dot(pattern.weights,pattern.weights)),0.0,1.0);
}
// Bounds refer to the same explicitly filtered height field as TerrainSample.
vec3 TerrainBarycentric(vec2 uv){
    vec2 f=fract(mat2(1,0,-.57735026919,1.15470053838)*uv*.65);
    return f.x+f.y<1.0?vec3(1.0-f.x-f.y,f.x,f.y):vec3(f.x+f.y-1.0,1.0-f.x,1.0-f.y);
}
float TerrainPatchMaximum(vec2 a,vec2 b,vec2 dx,vec2 dy,vec4 transform,float layer){
    mat2 rotation=mat2(transform.z,transform.w,-transform.w,transform.z);
    a=rotation*a+transform.xy;b=rotation*b+transform.xy;
    float sourceSize=float(textureSize(terrainSurfaceAoHeight,0).x);
    float lod=max(0.0,log2(max(max(length(rotation*dx),length(rotation*dy))*sourceSize,1.0)));
    float support=2.0*exp2(ceil(lod))/sourceSize;
    float n=float(textureSize(terrainHeightBounds,0).x);
    vec2 lo=(min(a,b)-support)*n,hi=(max(a,b)+support)*n;
    if(max(hi.x-lo.x,hi.y-lo.y)>=n)return texelFetch(terrainHeightBounds,ivec3(0,0,int(layer)),int(log2(n))).g;
    int level=int(clamp(ceil(log2(max(max(hi.x-lo.x,hi.y-lo.y),1.0))),0.0,log2(n)));
    ivec2 size=textureSize(terrainHeightBounds,level).xy;
    ivec2 low=ivec2(floor(lo/exp2(float(level)))),high=ivec2(floor(hi/exp2(float(level))));
    float bound=0.0;
    for(int y=0;y<2;++y)for(int x=0;x<2;++x){ivec2 q=ivec2(x==0?low.x:high.x,y==0?low.y:high.y);q=(q%size+size)%size;bound=max(bound,texelFetch(terrainHeightBounds,ivec3(q,int(layer)),level).g);}
    return bound;
}
float TerrainIntervalMaximum(vec2 a,vec2 b,float layer,vec2 dx,vec2 dy){
    vec2 ga=mat2(1,0,-.57735026919,1.15470053838)*a*.65,gb=mat2(1,0,-.57735026919,1.15470053838)*b*.65;
    if(any(notEqual(floor(ga),floor(gb)))||((fract(ga).x+fract(ga).y<1.0)!=(fract(gb).x+fract(gb).y<1.0)))return 1.0;
    vec3 ba=TerrainBarycentric(a),bb=TerrainBarycentric(b),lo=max(min(ba,bb)-vec3(1e-5),vec3(0)),hi=min(max(ba,bb)+vec3(1e-5),vec3(1));
    vec3 lo4=pow(lo,vec3(4)),hi4=pow(hi,vec3(4));
    vec3 maximumCoefficient=hi*hi/sqrt(max(hi4+vec3(dot(lo4,vec3(1)))-lo4,vec3(1e-12)));
    vec3 minimumCoefficient=lo*lo/sqrt(max(lo4+vec3(dot(hi4,vec3(1)))-hi4,vec3(1e-12)));
    TerrainPatternData pattern=TerrainPattern(a);float mean=textureLod(terrainSurfaceAoHeight,vec3(.5,.5,layer),16.0).g;
    float upper=mean;
    for(int patch=0;patch<3;++patch){vec4 transform=patch==0?pattern.a:(patch==1?pattern.b:pattern.c);float delta=TerrainPatchMaximum(a,b,dx,dy,transform,layer)-mean;upper+=delta*(delta>=0.0?maximumCoefficient[patch]:minimumCoefficient[patch]);}
    return clamp(upper+.001,0.0,1.0);
}
vec2 TerrainPomGradient(vec2 base,vec2 ray,vec2 rayDerivative,float depth,vec2 heightGradient){
    float denominator=1.0+dot(heightGradient,ray);
    if(denominator<=.05||any(isnan(heightGradient))||any(isinf(heightGradient)))return base;
    vec2 corrected=base-depth*rayDerivative;
    corrected-=ray*(dot(heightGradient,corrected)/denominator);
    if(any(isnan(corrected))||any(isinf(corrected)))return base;
    float originalLength=length(base),correctedLength=length(corrected);
    if(originalLength<=1e-10||correctedLength<=1e-10)return base;
    corrected*=clamp(correctedLength,originalLength*.25,originalLength*8.0)/correctedLength;
    vec2 filtered=mix(base,corrected,smoothstep(.05,.2,denominator));
    return length(filtered)<originalLength*.25?base:filtered;
}
mat3 TerrainUvDualFrame(vec3 Pu,vec3 Pv,vec3 geometric){
    float volume=dot(Pu,cross(Pv,geometric));
    vec3 dualU=vec3(1,0,0),dualV=vec3(0,0,-1),dualN=geometric;
    if(abs(volume)>1e-8){dualU=cross(Pv,geometric)/volume;dualV=cross(geometric,Pu)/volume;dualN=cross(Pu,Pv)/volume;}
    else {
        vec3 T=Pu-geometric*dot(Pu,geometric);
        if(dot(T,T)<1e-12)T=abs(geometric.x)<.95?vec3(1,0,0)-geometric*geometric.x:vec3(0,0,-1)+geometric*geometric.z;
        dualU=normalize(T);dualV=normalize(cross(geometric,dualU));dualN=geometric;
    }
    return mat3(dualU,dualV,dualN);
}
vec2 TerrainRayFootprint(vec2 base,vec2 velocity,vec2 velocityDerivative,vec3 originDerivative,vec3 viewDerivative,vec3 normal,vec3 view,float distance){
    float denominator=dot(normal,view);
    if(denominator<=.02)return base;
    float dt=(dot(normal,originDerivative)-distance*dot(normal,viewDerivative))/denominator;
    vec2 corrected=base-distance*velocityDerivative-velocity*dt;
    if(any(isnan(corrected))||any(isinf(corrected)))return base;
    float a=length(base),b=length(corrected);
    if(a<=1e-10||b<=1e-10)return base;
    return corrected*clamp(b,a*.25,a*16.0)/b;
}
// The CPU shadow-cache range remains a conservative superset of this transition.
vec3 TerrainShadowReceiver(vec3 geometricPosition,vec3 displacedPosition,float coverage,bool pomShadows){
    return coverage>0.0&&!pomShadows?geometricPosition:displacedPosition;
}
float TerrainPomDistanceFade(vec2 cacheRange,float distance){
    float end=mix(cacheRange.x,cacheRange.y,.4);
    return 1.0-smoothstep(cacheRange.x,end,distance);
}
TerrainSurfaceResult EvaluateTerrainSurface(vec3 geometric,vec2 terrainMeters,vec3 surfaceWorld,vec3 surfaceUV,vec3 V,bool castingShadow){
    TerrainSurfaceResult result;result.color=vec3(0);result.normal=vec3(0);result.roughness=0.0;result.ao=0.0;result.coverage=0.0;result.rayDepth=0.0;result.visibility=1.0;
    if(!terrainSurfaceEnabled||(castingShadow&&!terrainPomShadows))return result;
    vec2 worldDx=dFdx(terrainMeters),worldDy=dFdy(terrainMeters);
    vec3 positionDx=dFdx(surfaceWorld),positionDy=dFdy(surfaceWorld);
    float determinant=worldDx.x*worldDy.y-worldDy.x*worldDx.y;
    vec3 Pu=abs(determinant)>1e-12?(positionDx*worldDy.y-positionDy*worldDx.y)/determinant:vec3(1,0,0);
    vec3 Pv=abs(determinant)>1e-12?(positionDy*worldDx.x-positionDx*worldDy.x)/determinant:vec3(0,0,-1);
    // Invert the UV/world Jacobian, including scale and shear on a slope.
    // An orthonormal TBN discards this metric and traces a different height field.
    mat3 dualFrame=TerrainUvDualFrame(Pu,Pv,geometric);
    vec3 dualU=dualFrame[0],dualV=dualFrame[1],dualN=dualFrame[2];
    vec3 view=vec3(dot(V,dualU),dot(V,dualV),dot(V,dualN));
    vec2 raySlope=view.xy/max(view.z,.01),raySlopeDx=dFdx(raySlope),raySlopeDy=dFdy(raySlope);
    bool curvedTerrain=terrainGeometry.info.w>.5;
    vec3 localOrigin=(terrainGeometry.localFromWorld*vec4(surfaceWorld,1)).xyz;
    vec3 localRay=mat3(terrainGeometry.localFromWorld)*V;
    vec2 textureVelocity=vec2(dot(terrainGeometry.textureU.xyz,localRay),dot(terrainGeometry.textureV.xyz,localRay));
    vec2 textureVelocityDx=dFdx(textureVelocity),textureVelocityDy=dFdy(textureVelocity);
    vec3 viewDx=dFdx(V),viewDy=dFdy(V);
    // Vertical depth is measured in physical metres, not in normalized UV units.
    vec3 vertical=normalize(inverse(mat3(terrainGeometry.localFromWorld))*vec3(0,1,0));
    float depthRate=curvedTerrain?dot(V,geometric)/max(dot(vertical,geometric),.05):view.z;
    if(curvedTerrain)raySlope=textureVelocity/max(abs(depthRate),.02);
    raySlopeDx=dFdx(raySlope);raySlopeDy=dFdy(raySlope);
    TerrainBaseCell baseCell=TerrainBaseCache();
    float distanceFade=TerrainPomDistanceFade(terrainPomFadeRange,length(terrainPomFadeOrigin-surfaceWorld));
    vec2 fadeDerivative=vec2(dFdx(distanceFade),dFdy(distanceFade));
    // Compute implicit weight gradients before the per-fragment shadow shortcut.
    vec2 weightDx=dFdx(surfaceUV.xy),weightDy=dFdy(surfaceUV.xy);
    // Beyond the POM fade, shadow consumers need only the unchanged geometry depth.
    if(castingShadow&&distanceFade<=0.0)return result;
    vec4 colorsHeight[16],normalsRoughness[16];vec2 weightsAo[16];float rayDepths[16],visible[16];int count=0;float coverage=0.0,maxScore=-1.0;
    for(int plane=0;plane<4;++plane){vec4 weights=textureGrad(terrainSurfaceWeights,vec3(surfaceUV.xy,surfaceUV.z+float(plane)),weightDx,weightDy);
        for(int channel=0;channel<4;++channel){int id=plane*4+channel;float weight=weights[channel];vec4 meta=terrainSurfaceInfo[id];if(weight<.001||meta.x<0.0)continue;
            vec2 uv=terrainMeters/meta.y;vec2 dx=worldDx/meta.y,dy=worldDy/meta.y;TerrainPatternData pattern;vec3 patternKey=vec3(1e20);
            float rayDepth=0.0,hitDepth=0.0;float fade=distanceFade;bool validHit=true;
            if(meta.w>.5&&meta.z>0.0&&fade>0.0&&(curvedTerrain||view.z>0.0)){
                float rayCosine=curvedTerrain?max(abs(depthRate),.02):max(depthRate,.01);
                float distanceScale=meta.z*fade/rayCosine;
                vec2 startUv=uv,ray=raySlope*(meta.z/meta.y)*fade;
                float footprint=max(max(length(dx),length(dy)),1.0/float(textureSize(terrainSurfaceAoHeight,0).x));
                int steps=int(mix(40.0,16.0,clamp(abs(view.z),0.0,1.0))+56.0*(1.0-smoothstep(0.0,.3,abs(view.z))));
                steps=max(steps,int(clamp(ceil(length(ray)/max(footprint,1e-6)),16.0,64.0)));
                float limit=curvedTerrain?min(4.0,TerrainRayExit(localOrigin,localRay)/max(distanceScale,1e-8)):1.0;
                TerrainPatternUpdate(uv,patternKey,pattern);
                vec3 heightLods=TerrainHeightLods(dx,dy,pattern);
                float heightMean=textureLod(terrainSurfaceAoHeight,vec3(.5,.5,meta.x),16.0).g;
                float depth=0.0,previousDepth=0.0;vec2 previous=uv;
                float sampled=1.0-TerrainHeightValue(uv,meta.x,pattern,heightLods,heightMean);
                if(curvedTerrain)sampled-=TerrainTraceDepthCached(localOrigin,localRay,0.0,meta.z*fade,baseCell);
                float before=sampled;bool found=depth>=sampled&&(!terrainPomFieldEnabled||baseCell.valid);
                // Continue a missed curved-surface interval; never invent an endpoint hit.
                // Shared hard limit across all search segments, for camera and shadow rays.
                int remainingSteps=64;
                float end=min(1.0,limit);
                for(int segment=0;segment<3;++segment){
                    // Reserve samples for later intervals instead of exhausting the budget at depth 1.
                    int intervalsLeft=limit>end?(limit>end*2.0?3:2):1;
                    int segmentSteps=min(steps,remainingSteps/intervalsLeft);
                    if(segmentSteps<=0)break;
                    float stepDepth=(end-depth)/float(segmentSteps);
                    for(int step=0;step<64;++step){
                        if(step>=segmentSteps||found||depth>=end)break;
                        --remainingSteps;
                        previous=uv;previousDepth=depth;before=sampled-depth;
                        depth=min(depth+stepDepth,end);uv=startUv-ray*depth;
                        if(TerrainPatternUpdate(uv,patternKey,pattern))heightLods=TerrainHeightLods(dx,dy,pattern);
                        sampled=1.0-TerrainHeightValue(uv,meta.x,pattern,heightLods,heightMean);
                        if(curvedTerrain)sampled-=TerrainTraceDepthCached(localOrigin,localRay,depth*distanceScale,meta.z*fade,baseCell)-depth;
                        if(curvedTerrain&&terrainPomFieldEnabled&&!baseCell.valid){found=false;break;}
                        found=depth>=sampled;
                    }
                    if(found||end>=limit||remainingSteps<=0||(terrainPomFieldEnabled&&!baseCell.valid))break;
                    end=min(end*2.0,limit);
                }
                validHit=found;
                if(found){
                    if(depth>previousDepth)for(int refine=0;refine<8;++refine){
                        if(refine>=(abs(view.z)<.3?8:4))break;
                        float fraction=(refine%2==0)?.5:clamp(before/max(before-(sampled-depth),1e-6),.1,.9);
                        vec2 midpoint=mix(previous,uv,fraction);float middleDepth=mix(previousDepth,depth,fraction);
                        if(TerrainPatternUpdate(midpoint,patternKey,pattern))heightLods=TerrainHeightLods(dx,dy,pattern);
                        float middleSample=1.0-TerrainHeightValue(midpoint,meta.x,pattern,heightLods,heightMean);
                        if(curvedTerrain)middleSample-=TerrainTraceDepthCached(localOrigin,localRay,middleDepth*distanceScale,meta.z*fade,baseCell)-middleDepth;
                        if(curvedTerrain&&terrainPomFieldEnabled&&!baseCell.valid){found=false;break;}
                        if(middleSample>middleDepth){previous=midpoint;previousDepth=middleDepth;before=middleSample-middleDepth;}
                        else{uv=midpoint;depth=middleDepth;sampled=middleSample;}
                    }
                    if(found){float after=sampled-depth;float alpha=depth>previousDepth?clamp(before/max(before-after,1e-6),0.0,1.0):1.0;
                        hitDepth=mix(previousDepth,depth,alpha);uv=startUv-ray*hitDepth;rayDepth=hitDepth*distanceScale;}
                    else{validHit=false;uv=startUv;}
                }else uv=startUv;
            }
            TerrainPatternUpdate(uv,patternKey,pattern);
            vec2 ah=TerrainSample(terrainSurfaceAoHeight,uv,meta.x,dx,dy,pattern,0).rg;
            vec2 sampleDx=dx,sampleDy=dy;
            if(!castingShadow&&!curvedTerrain&&hitDepth>0.0){
                vec2 texel=1.0/vec2(textureSize(terrainSurfaceAoHeight,0).xy);
                vec2 epsilon=max(texel,(abs(dx)+abs(dy))*.5);
                vec2 uvX=uv+vec2(epsilon.x,0),uvY=uv+vec2(0,epsilon.y);
                vec2 neighbors=vec2(TerrainSample(terrainSurfaceAoHeight,uvX,meta.x,dx,dy,TerrainPattern(uvX),0).g,TerrainSample(terrainSurfaceAoHeight,uvY,meta.x,dx,dy,TerrainPattern(uvY),0).g);
                vec2 depthGradient=(vec2(ah.g)-neighbors)/epsilon;
                vec2 ray=raySlope*(meta.z/meta.y)*fade;
                sampleDx=TerrainPomGradient(dx,ray,(raySlopeDx*fade+raySlope*fadeDerivative.x)*(meta.z/meta.y),hitDepth,depthGradient);
                sampleDy=TerrainPomGradient(dy,ray,(raySlopeDy*fade+raySlope*fadeDerivative.y)*(meta.z/meta.y),hitDepth,depthGradient);
            }
            if(!castingShadow&&curvedTerrain&&validHit&&rayDepth>0.0){
                vec2 epsilon=max(vec2(1.0)/vec2(textureSize(terrainSurfaceAoHeight,0).xy),(abs(dx)+abs(dy))*.5);
                vec2 ux=uv+vec2(epsilon.x,0),uy=uv+vec2(0,epsilon.y);
                vec2 h=vec2(TerrainSample(terrainSurfaceAoHeight,ux,meta.x,dx,dy,TerrainPattern(ux),0).g,
                            TerrainSample(terrainSurfaceAoHeight,uy,meta.x,dx,dy,TerrainPattern(uy),0).g);
                vec2 detailGradient=(h-vec2(ah.g))/epsilon;
                vec2 macroGradient=TerrainBaseGradientCached((localOrigin-localRay*rayDepth).xz,baseCell);
                vec3 detailLocal=terrainGeometry.textureU.xyz*detailGradient.x+terrainGeometry.textureV.xyz*detailGradient.y;
                detailLocal*=meta.z*fade/(meta.y*max(terrainGeometry.info.z,1e-6));
                vec3 fieldLocal=vec3(-macroGradient.x-detailLocal.x,1.0,-macroGradient.y-detailLocal.z);
                vec3 fieldNormal=normalize(transpose(mat3(terrainGeometry.localFromWorld))*fieldLocal);
                sampleDx=TerrainRayFootprint(dx,textureVelocity/meta.y,textureVelocityDx/meta.y,positionDx,viewDx,fieldNormal,V,rayDepth);
                sampleDy=TerrainRayFootprint(dy,textureVelocity/meta.y,textureVelocityDy/meta.y,positionDy,viewDy,fieldNormal,V,rayDepth);
            }
            vec3 c=castingShadow?vec3(0):TerrainSample(terrainSurfaceColor,uv,meta.x,sampleDx,sampleDy,pattern,2).rgb;
            vec4 nr=castingShadow?vec4(.5,.5,1,1):TerrainSample(terrainSurfaceNormalRoughness,uv,meta.x,sampleDx,sampleDy,pattern,1);vec3 n=nr.xyz*2.0-1.0;
            if(!castingShadow){vec4 parameters=terrainSurfaceMaterial[id];n=normalize(vec3(n.xy*parameters.z,max(n.z,1e-4)));nr.w=clamp(nr.w*parameters.x+parameters.y,.04,1.0);}
            vec3 mappedNormal=dualU*n.x+dualV*n.y+geometric*n.z;
            if(curvedTerrain){
                vec3 textureGradientU=transpose(mat3(terrainGeometry.localFromWorld))*terrainGeometry.textureU.xyz;
                vec3 textureGradientV=transpose(mat3(terrainGeometry.localFromWorld))*terrainGeometry.textureV.xyz;
                mappedNormal=geometric*n.z+max(dot(vertical,geometric),.05)*(textureGradientU*n.x+textureGradientV*n.y);
            }
            // A fading POM miss uses the ordinary normal-mapped surface, not a fabricated hit.
            colorsHeight[count]=vec4(c,ah.g);normalsRoughness[count]=vec4(mappedNormal,nr.w);weightsAo[count]=vec2(weight,ah.r);rayDepths[count]=rayDepth;visible[count]=(validHit||fade<1.0)?1.0:0.0;++count;
            coverage+=weight;maxScore=max(maxScore,weight+ah.g*.35);
        }
    }
    float baseWeight=max(1.0-coverage,0.0),baseScore=baseWeight+.175;
    if(baseWeight>0.0)maxScore=max(maxScore,baseScore);
    float threshold=maxScore-.25,total=baseWeight*max(baseScore-threshold,0.0),surfaceTotal=0.0,visibleTotal=total,fieldTotal=total;
    for(int layer=0;layer<16;++layer){if(layer>=count)break;
        float weight=weightsAo[layer].x*max(weightsAo[layer].x+colorsHeight[layer].a*.35-threshold,0.0);
        fieldTotal+=weight;weight*=visible[layer];visibleTotal+=weight;result.rayDepth+=rayDepths[layer]*weight;result.color+=colorsHeight[layer].rgb*weight;result.normal+=normalsRoughness[layer].xyz*weight;result.roughness+=normalsRoughness[layer].w*weight;result.ao+=weightsAo[layer].y*weight;surfaceTotal+=weight;
    }
    total+=surfaceTotal;result.visibility=visibleTotal/max(fieldTotal,1e-6);result.rayDepth/=max(total,1e-6);
    if(surfaceTotal>0.0){result.color/=surfaceTotal;result.normal=normalize(result.normal);result.roughness/=surfaceTotal;result.ao/=surfaceTotal;result.coverage=surfaceTotal/max(total,1e-6);}return result;
}
#endif
#if defined(PASS_COLLISION)
in vec3 collisionColor;
out vec4 outputColor;
void main() { outputColor=vec4(collisionColor,1.0); }
#elif defined(PASS_WIREFRAME)
out vec4 outputColor;
void main() { outputColor=vec4(0.0,0.0,0.0,1.0); }
#elif defined(PASS_SELECTION)
out vec4 outputColor;
void main() { outputColor=vec4(1.0); }
#elif defined(PASS_OUTLINE)
uniform sampler2D selectionMask;
uniform sampler2D selectionDepth;
uniform sampler2D sceneDepth;
uniform vec3 outlineColor;
out vec4 outputColor;
void main()
{
    ivec2 p=ivec2(gl_FragCoord.xy);
    ivec2 size=textureSize(selectionMask,0);
    if(texelFetch(selectionMask,p,0).r>0.5) discard;
    float edge=0.0;
    for(int x=-2;x<=2;++x)
        for(int y=-2;y<=2;++y)
        {
            if(x*x+y*y>4) continue;
            ivec2 q=p+ivec2(x,y);
            if(any(lessThan(q,ivec2(0))) || any(greaterThanEqual(q,size))) continue;
            if(texelFetch(selectionMask,q,0).r<0.5) continue;
            float objectDepth=texelFetch(selectionDepth,q,0).r;
            // 不把遮挡截断处当轮廓，也不把向外扩展的线画到前景物体上。
            const float tolerance=0.000002;
            if(objectDepth>texelFetch(sceneDepth,q,0).r+tolerance) continue;
            if(objectDepth>texelFetch(sceneDepth,p,0).r+tolerance) continue;
            edge=1.0;
        }
    if(edge<0.5) discard;
    outputColor=vec4(outlineColor,1.0);
}
#elif defined(PASS_AOOPAQUE)
in vec3 aoWorld;
uniform mat4 aoViewMatrix;
layout(location=0) out float aoLinearDepth;
void main() { aoLinearDepth=max(-(aoViewMatrix*vec4(aoWorld,1.0)).z,0.0); }
#elif defined(PASS_SHADOW)
in vec2 shadowUV0,shadowUV1,shadowUV2;in float shadowAlpha;in vec3 shadowWorldPosition;
in vec3 shadowWorldNormal,shadowSurfaceUV;uniform mat4 lightSpaceMatrix;
uniform bool radialShadow;uniform vec3 shadowLightPosition;uniform float shadowFarPlane;
#if defined(PASS_AODEPTH)
layout(location=0) out float aoLinearDepth;uniform mat4 aoViewMatrix;
#endif
uniform sampler2D baseTexture;uniform bool hasBaseTexture;
uniform int alphaMode;uniform float opacity=1.0,alphaCutoff=0.5;
uniform int mapCoord[21];uniform vec4 mapTransform[21];uniform float mapRotation[21];uniform vec2 textureTiling;
void main() {
    if(alphaMode==1){vec2 uv=mapCoord[0]==1?shadowUV1:mapCoord[0]==2?shadowUV2:shadowUV0;uv*=textureTiling;vec4 t=mapTransform[0];uv*=t.zw;float c=cos(mapRotation[0]),s=sin(mapRotation[0]);uv=mat2(c,s,-s,c)*uv+t.xy;float alpha=opacity*shadowAlpha*(hasBaseTexture?texture(baseTexture,uv).a:1.0);if(alpha<alphaCutoff)discard;}
#if defined(PASS_AODEPTH)
    aoLinearDepth=-(aoViewMatrix*vec4(shadowWorldPosition,1)).z;
#else
    vec3 position=shadowWorldPosition;
    if(terrainSurfaceEnabled&&terrainPomShadows){
        bool perspectiveShadow=length(vec3(lightSpaceMatrix[0].w,lightSpaceMatrix[1].w,lightSpaceMatrix[2].w))>1e-6;
        vec3 L=(radialShadow||perspectiveShadow)?normalize(shadowLightPosition-position):-normalize(inverse(lightSpaceMatrix)[2].xyz);
        vec3 N=normalize(shadowWorldNormal);
        TerrainSurfaceResult surface=EvaluateTerrainSurface(N,(shadowUV0-vec2(.5))*200.0,position,shadowSurfaceUV,L,true);
        if(surface.visibility<.5)discard;
        position-=L*surface.rayDepth;
    }
    vec4 clip=lightSpaceMatrix*vec4(position,1);
    gl_FragDepth=radialShadow?length(position-shadowLightPosition)/shadowFarPlane:clamp(clip.z/clip.w*.5+.5,gl_FragCoord.z,1.0);
#endif
}
#else
in VS_OUT
{

    vec4 lightPosition;
    vec2 uv;
    vec2 uv1,uv2;vec4 vertexColor,worldTangent;
    vec3 worldPosition;
    vec3 terrainSurfaceUV;
    vec3 worldNormal;
    vec3 tint;
    flat vec2 surface;
} i;

uniform sampler2D baseTexture;
uniform bool hasBaseTexture;
uniform sampler2D normalTexture,metallicTexture,roughnessTexture,aoTexture,emissiveTexture;

#if defined(PASS_AODEPTH)
uniform mat4 aoViewMatrix;
#endif



uniform bool hasNormalTexture,hasMetallicTexture,hasRoughnessTexture,hasAoTexture,hasEmissiveTexture;

uniform sampler2D clearcoatTexture,clearcoatRoughnessTexture,clearcoatNormalTexture,sheenColorTexture,sheenRoughnessTexture,specularTexture,specularColorTexture,anisotropyTexture,iridescenceTexture,iridescenceThicknessTexture,transmissionTexture,thicknessTexture,diffuseTransmissionTexture,diffuseTransmissionColorTexture,retroreflectionTexture;
uniform bool hasMap[21];
uniform int mapCoord[21];
uniform vec4 mapTransform[21]=vec4[21](vec4(0,0,1,1),vec4(0,0,1,1),vec4(0,0,1,1),vec4(0,0,1,1),vec4(0,0,1,1),vec4(0,0,1,1),vec4(0,0,1,1),vec4(0,0,1,1),vec4(0,0,1,1),vec4(0,0,1,1),vec4(0,0,1,1),vec4(0,0,1,1),vec4(0,0,1,1),vec4(0,0,1,1),vec4(0,0,1,1),vec4(0,0,1,1),vec4(0,0,1,1),vec4(0,0,1,1),vec4(0,0,1,1),vec4(0,0,1,1),vec4(0,0,1,1));
uniform float mapRotation[21];
uniform int alphaMode=0;uniform float opacity=1.0,alphaCutoff=0.5;
uniform bool unlit=false;
uniform float clearcoatNormalScale=1.0;
uniform vec3 sheenColor=vec3(0),specularColor=vec3(1),attenuationColor=vec3(1),diffuseTransmissionColor=vec3(1);
uniform float sheenRoughness=0.5,specularFactor=1.0,anisotropy=0.0,anisotropyRotation=0.0;
uniform float iridescence=0.0,iridescenceIor=1.3,iridescenceThicknessMin=100.0,iridescenceThicknessMax=400.0;
uniform mat4 lightSpaceMatrix;
uniform bool hasScatterDepth=false;
uniform sampler2D scatterBackDepth;
uniform mat4 scatterInverseVP;
uniform vec2 scatterViewport;
uniform float scatterExtent=1.0;
uniform float volumeScatter=0.0,scatterAnisotropy=0.0;
uniform vec3 multiscatterColor=vec3(0);
uniform float transmission=0.0,ior=1.5,thickness=0.0,attenuationDistance=0.0,dispersion=0.0,diffuseTransmission=0.0,retroreflection=0.0;
float SpectralIor(float nd,float dispersionValue,int channel){
    if(channel<0||dispersionValue<=0.0)return max(nd,1.0);
    // Two-term Cauchy law, calibrated by dispersionValue = 20 / Abbe number.
    const float lambdaF=.48613,lambdaD=.58756,lambdaC=.65627;
    float wavelength=channel==0?lambdaC:(channel==1?lambdaD:lambdaF);
    float coefficientB=(nd-1.0)*dispersionValue*.05/(1.0/(lambdaF*lambdaF)-1.0/(lambdaC*lambdaC));
    return max(1.0,nd+coefficientB*(1.0/(wavelength*wavelength)-1.0/(lambdaD*lambdaD)));
}
uniform sampler2D sceneColor,sceneDepth,environmentCharlieLut;
uniform samplerCube environmentCharlie;
uniform float charlieMaxLod=6.0,thicknessScale=1.0;
uniform bool hasSceneColor=false;
uniform mat4 transmissionViewProjection=mat4(1);
uniform vec2 transmissionViewport=vec2(1);
uniform int punctualCount=0;
uniform vec4 punctualPositionRange[16],punctualColorIntensity[16],punctualDirectionOuter[16],punctualInnerType[16];
uniform float normalScale = 1.0;
uniform float aoStrength = 1.0;
uniform bool hasSceneReflections=false;
uniform sampler2D sceneReflectionImage;
uniform vec2 sceneReflectionViewport;
uniform mat4 reflectionViewMatrix;
uniform bool hasSceneGi=false;
uniform sampler2D sceneGiImage;
uniform vec2 sceneGiViewport;
uniform mat4 giViewMatrix;
uniform bool hasSceneAo=false;
uniform sampler2D sceneAoImage;
uniform vec2 sceneAoViewport;
uniform vec3 emissiveColor = vec3(1.0);
uniform float emissiveStrength = 0.0;
uniform vec2 textureTiling;
uniform vec2 texturePatternCells;
uniform sampler2D shadowMap;
uniform int shadowCascadeCount;
uniform mat4 shadowCascadeMatrices[4],shadowCameraView;
uniform vec4 shadowCascadeSplits,shadowCascadeBiasScales;
uniform bool hasShadowMap;
uniform float shadowStrength;
uniform float shadowBias;
uniform int shadowFilterRadius;
uniform vec3 materialColor;

vec3 shadingWorldPosition,rasterShadowReceiverPosition;
#if defined(PASS_AAINPUTS)
uniform mat4 aaPreviousViewProjection,aaPreviousView;
uniform bool aaReactive;
#endif
uniform float raySceneRadius;
uniform vec3 lightDirection;
uniform vec3 lightColor;
uniform float ambientStrength;
uniform float diffuseStrength;
uniform float specularStrength;
uniform float shininess;
uniform bool dynamicBatch;
uniform float metallic;
uniform float roughness;
uniform float clearcoat = 0.0;
uniform float clearcoatRoughness = 0.1;
uniform int metallicChannel=0,roughnessChannel=0;
// 0: Lambert + Blinn-Phong; 1: metallic-roughness Cook-Torrance GGX.
uniform int lightingModel = 1;
uniform float exposureEV = 0.76;
uniform bool hdrOutput=false;
uniform float environmentStrength = 0.60;
uniform bool hasEnvironmentMap = false;
uniform samplerCube environmentIrradiance,environmentSpecular;
uniform sampler2D environmentBrdf;
uniform float environmentMaxLod = 7.0;
uniform bool hasRayReflections=false;
uniform bool hasRayRoughReflectionReuse=false;
uniform sampler2DArray rayReflectionImage;
uniform bool showProbeLodPatches=false;
uniform vec3 probeLodLow,probeLodExtent;
uniform float probeLodFocal,probeLodTarget;
uniform int probeCascadeCount,probeGatherCascade,probeKeyLayer;
vec3 ProbeLodPatchColor(vec3 position){
    ivec3 size=textureSize(rayReflectionImage,0);
    float base=max(max(max(probeLodExtent.x,probeLodExtent.y),probeLodExtent.z)/4096.0,.0001);
    float desired=probeLodFocal>0.0?clamp(log2(probeLodTarget*max(length(position-cameraPosition),.001)/(probeLodFocal*base)),3.0,20.0):8.0;
    int level=int(floor(desired))+probeGatherCascade;
    ivec3 cell=ivec3(floor((position-probeLodLow)/(base*exp2(float(level)))));
    uint h=uint(cell.x)*73856093u^uint(cell.y)*19349663u^uint(cell.z)*83492791u^uint(level)*2654435761u;h^=h>>16;h*=2246822519u;h^=h>>13;
    int baseCapacity=524288;
    int metaCount=0,offset=0,slots=max(baseCapacity>>(2*probeGatherCascade),8);
    for(int j=0;j<probeCascadeCount;++j){int n=max(baseCapacity>>(2*j),8);metaCount+=n;if(j<probeGatherCascade)offset+=n;}
    // The bounce interval atlas follows metadata; keys are not at the image tail.
    int keyLayer=probeKeyLayer;bool allocated=false;
    for(int i=0;i<min(slots,1024);++i){int slot=offset+int((h+uint(i))&uint(slots-1));vec4 key=texelFetch(rayReflectionImage,ivec3(slot%size.x,(slot/size.x)%size.y,keyLayer+slot/(size.x*size.y)),0);if(key.w==0.0)break;if(int(key.w)==level+1&&all(equal(ivec3(key.xyz),cell))){allocated=true;break;}}
    if(!allocated)return vec3(.18);
    uint hash=uint(cell.x)*73856093u^uint(cell.y)*19349663u^uint(cell.z)*83492791u^uint(level)*2654435761u;hash^=hash>>16;hash*=2246822519u;hash^=hash>>13;
    return .2+.75*vec3(hash&255u,(hash>>8)&255u,(hash>>16)&255u)/255.0;
}
uniform int raySurfaceLayer;
uniform vec2 rayViewport;
uniform float rayPixelScale;
bool RaySurfaceValid(){
#if defined(PASS_RAYINPUTS)
    return false;
#else
    if(!hasRayReflections)return false;vec2 uv=gl_FragCoord.xy/rayViewport;vec4 surface=texture(rayReflectionImage,vec3(uv,float(raySurfaceLayer)));
    return surface.a>0.0&&distance(surface.xyz,i.worldPosition)<=(rayPixelScale>1.001?max(length(dFdx(i.worldPosition))+length(dFdy(i.worldPosition)),.003)*rayPixelScale:max(length(i.worldPosition)*.0001,.003))&&texture(rayReflectionImage,vec3(uv,3)).a>.5;
#endif
}
uniform bool hasRaySoftShadows;
float SoftShadowVisibility(int index){int group=index/3;vec4 encoded=texelFetch(rayReflectionImage,ivec3(ivec2(gl_FragCoord.xy/rayViewport*vec2(textureSize(rayReflectionImage,0).xy)),13+group/3),0);uint bits=uint(encoded[group%3]);return float((bits>>uint((index%3)*8))&255u)/255.0;}
vec4 RayLighting(){return texture(rayReflectionImage,vec3(gl_FragCoord.xy/rayViewport,4));}
vec3 ScreenReflection(vec3 environment,float strength){
    vec3 fallback=environment*strength;
    if(!hasSceneReflections||alphaMode==2||transmission>0.0||anisotropy>0.0||retroreflection>0.0)return fallback;
    vec4 local=texture(sceneReflectionImage,gl_FragCoord.xy/sceneReflectionViewport);
    return mix(fallback,local.rgb/max(local.a,1e-6),clamp(local.a,0.0,1.0));
}
vec3 ReflectionRadiance(vec3 environment,float strength){if(!RaySurfaceValid())return ScreenReflection(environment,strength);vec2 uv=gl_FragCoord.xy/rayViewport;
    vec3 radiance=texture(rayReflectionImage,vec3(uv,3)).rgb;
    if(hasRayRoughReflectionReuse){
        uint flags=uint(texture(rayReflectionImage,vec3(uv,float(raySurfaceLayer+2))).a+.5)-1u;
        if((flags&4u)!=0u){
            float r=texture(rayReflectionImage,vec3(uv,float(raySurfaceLayer+1))).w;
            // A broad dielectric specular lobe reuses incident diffuse radiance.
            // Fresnel / split-sum BRDF factors are applied by the caller once.
            radiance=mix(radiance,RayLighting().rgb,smoothstep(.55,.75,r));
        }
    }
    return radiance;
}
vec3 DiffuseRadiance(vec3 environment,float strength){return RaySurfaceValid()?RayLighting().rgb:environment*strength;}
uniform sampler2DArray punctualShadowMap;
uniform bool hasPunctualShadowMap;
uniform vec4 punctualShadowInfo[16];
uniform mat4 punctualShadowMatrix[16];
vec3 PointShadowAddress(vec3 direction){
    vec3 a=abs(direction);float face;vec2 uv;float major;
    if(a.x>=a.y&&a.x>=a.z){major=a.x;if(direction.x>=0.0){face=0.0;uv=vec2(-direction.z,-direction.y);}else{face=1.0;uv=vec2(direction.z,-direction.y);}}
    else if(a.y>=a.z){major=a.y;if(direction.y>=0.0){face=2.0;uv=vec2(direction.x,direction.z);}else{face=3.0;uv=vec2(direction.x,-direction.z);}}
    else {major=a.z;if(direction.z>=0.0){face=4.0;uv=vec2(direction.x,-direction.y);}else{face=5.0;uv=vec2(-direction.x,-direction.y);}}
    return vec3(uv/max(major,1e-8)*.5+.5,face);
}
vec3 PointShadowDirection(vec3 address){
    vec2 uv=address.xy*2.0-1.0;int face=int(address.z+.5);
    if(face==0)return normalize(vec3(1,-uv.y,-uv.x));
    if(face==1)return normalize(vec3(-1,-uv.y,uv.x));
    if(face==2)return normalize(vec3(uv.x,1,uv.y));
    if(face==3)return normalize(vec3(uv.x,-1,-uv.y));
    if(face==4)return normalize(vec3(uv.x,-uv.y,1));
    return normalize(vec3(-uv.x,-uv.y,-1));
}
float RasterPunctualVisibility(int index){
    if(!hasPunctualShadowMap)return 1.0;
    vec3 lightPosition=punctualPositionRange[index].xyz;vec3 N=normalize(i.worldNormal);if(!gl_FrontFacing)N=-N;
    vec3 receiver=rasterShadowReceiverPosition;
    vec4 info=punctualShadowInfo[index];vec3 delta=receiver-lightPosition;
    float distanceToLight=length(delta);if(distanceToLight>=info.w||distanceToLight<=info.z)return 1.0;
    float total=0.0,blocked=0.0;float texel=1.0/float(textureSize(punctualShadowMap,0).x);
    if(info.y>1.5){
        vec3 direction=delta/max(distanceToLight,1e-8);
        vec3 tangent=normalize(cross(abs(direction.y)<.99?vec3(0,1,0):vec3(1,0,0),direction));vec3 bitangent=cross(direction,tangent);
        vec3 receiverNormal=normalize(i.worldNormal);float plane=dot(delta,receiverNormal);
        float bias=max(.002,distanceToLight*.0003);
        // Re-select the cube face for every PCF tap, including seam crossings.
        for(int y=-1;y<=1;++y)for(int x=-1;x<=1;++x){
            vec3 address=PointShadowAddress(direction+2.0*texel*(float(x)*tangent+float(y)*bitangent));
            // Compare the receiver plane at the sampled texel center, rather
            // than comparing one distance against nine different plane depths.
            // This prevents striped self-shadowing without a large detach bias.
            address.xy=(clamp(floor(address.xy/texel),vec2(0),vec2(1.0/texel-1.0))+.5)*texel;
            float denominator=dot(PointShadowDirection(address),receiverNormal);float receiverDistance=distanceToLight;
            if(abs(denominator)>.05&&plane/denominator>0.0)receiverDistance=plane/denominator;
            float receiver=(receiverDistance-bias)/info.w;address.z+=info.x;
            float weight=(x==0?2.0:1.0)*(y==0?2.0:1.0);blocked+=float(receiver>texture(punctualShadowMap,address).r)*weight;total+=weight;
        }
    }else{
        vec4 projected=punctualShadowMatrix[index]*vec4(receiver,1);if(projected.w<=0.0)return 1.0;
        vec3 p=projected.xyz/projected.w*.5+.5;if(any(lessThan(p,vec3(0)))||any(greaterThan(p,vec3(1))))return 1.0;
        float slope=1.0-max(dot(normalize(i.worldNormal),normalize(-delta)),0.0);float bias=max(shadowBias,.00005)*(1.0+slope);
        for(int y=-1;y<=1;++y)for(int x=-1;x<=1;++x){vec2 uv=p.xy+vec2(x,y)*texel;float weight=(x==0?2.0:1.0)*(y==0?2.0:1.0);
            blocked+=float(p.z-bias>texture(punctualShadowMap,vec3(clamp(uv,vec2(0),vec2(1)),info.x)).r)*weight;total+=weight;}
    }
    return 1.0-blocked/max(total,1.0)*clamp(shadowStrength,0.0,1.0);
}
vec3 pomShadowPosition;float pomShadowRayDepth=0.0;
float PomHeightVisibility(vec3 lightDirectionToSource){
    if(!terrainPomShadows||!terrainSurfaceEnabled||pomShadowRayDepth<=0.0)return 1.0;
    vec3 N=normalize(i.worldNormal),L=normalize(lightDirectionToSource);
    if(dot(N,L)<=0.0)return 1.0;
    vec2 meters=(i.uv-vec2(.5))*200.0,dx=dFdx(meters),dy=dFdy(meters);
    vec3 px=dFdx(i.worldPosition),py=dFdy(i.worldPosition);float det=dx.x*dy.y-dy.x*dx.y;
    vec3 Pu=abs(det)>1e-12?(px*dy.y-py*dx.y)/det:vec3(1,0,0);
    vec3 Pv=abs(det)>1e-12?(py*dx.x-px*dy.x)/det:vec3(0,0,-1);
    mat3 dual=TerrainUvDualFrame(Pu,Pv,N);vec3 offset=pomShadowPosition-i.worldPosition;
    vec2 start=meters+vec2(dot(offset,dual[0]),dot(offset,dual[1]));
    vec2 velocity=vec2(dot(L,dual[0]),dot(L,dual[1]));
    vec3 localOrigin=(terrainGeometry.localFromWorld*vec4(pomShadowPosition,1)).xyz;
    vec3 localRay=-mat3(terrainGeometry.localFromWorld)*L;
    bool curved=terrainGeometry.info.w>.5;
    float fade=TerrainPomDistanceFade(terrainPomFadeRange,length(terrainPomFadeOrigin-i.worldPosition));
    vec2 weightDx=dFdx(i.terrainSurfaceUV.xy),weightDy=dFdy(i.terrainSurfaceUV.xy);
    float occlusion=0.0;
    for(int plane=0;plane<4;++plane){
        vec4 weights=textureGrad(terrainSurfaceWeights,vec3(i.terrainSurfaceUV.xy,i.terrainSurfaceUV.z+float(plane)),weightDx,weightDy);
        for(int channel=0;channel<4;++channel){
            int id=plane*4+channel;vec4 meta=terrainSurfaceInfo[id];float weight=weights[channel],amplitude=meta.z*fade;
            if(weight<.001||meta.x<0.0||meta.w<.5||amplitude<=1e-6)continue;
            float reach=min(amplitude/max(dot(L,N),.05),amplitude*4.0);
            TerrainBaseCell cell=TerrainBaseCache();float blocked=0.0;
            for(int step=1;step<=24;++step){
                float t=reach*float(step)/24.0;
                float depth=curved?TerrainTraceDepthCached(localOrigin,localRay,t,amplitude,cell):dot(i.worldPosition-(pomShadowPosition+L*t),dual[2])/amplitude;
                if(curved&&terrainPomFieldEnabled&&!cell.valid)break;
                if(depth<0.0)break;
                vec2 uv=(start+velocity*t)/meta.y;TerrainPatternData pattern=TerrainPattern(uv);
                vec3 lods=TerrainHeightLods(dx/meta.y,dy/meta.y,pattern);
                float mean=textureLod(terrainSurfaceAoHeight,vec3(.5,.5,meta.x),16.0).g;
                float heightDepth=1.0-TerrainHeightValue(uv,meta.x,pattern,lods,mean);
                if(depth>heightDepth+.015){blocked=1.0;break;}
            }
            occlusion+=weight*blocked;
        }
    }
    return 1.0-clamp(occlusion,0.0,1.0);
}
float PunctualVisibility(int index){float baseVisibility=!RaySurfaceValid()?RasterPunctualVisibility(index):hasRaySoftShadows?SoftShadowVisibility(index+1):((uint(RayLighting().a)&(1u<<uint(index)))!=0u?1.0:0.0);return baseVisibility*PomHeightVisibility(punctualPositionRange[index].xyz-pomShadowPosition);}
layout(location=0) out vec4 outputColor;
#if defined(PASS_GIINPUTS)
layout(location=1) out vec4 giGeometry;
#endif
#if defined(PASS_REFLECTIONINPUTS)
layout(location=1) out vec4 reflectionGeometry;
#endif
#if !defined(PASS_RAYINPUTS) && !defined(PASS_SCATTER) && !defined(PASS_SCATTERDEPTH) && !defined(PASS_GIINPUTS) && !defined(PASS_REFLECTIONINPUTS)
layout(location=1) out vec4 flareEmission;
#endif
#if defined(PASS_RAYINPUTS)
flat in float raySurfaceToken;
in vec4 rayPreviousPosition;
layout(location=3) out vec4 rayPreviousWorld;
flat in float rayCacheToken;
layout(location=1) out vec4 rayPosition;
layout(location=2) out vec4 rayNormal;
#endif

vec3 SafeNormalize(vec3 value)
{
    return value * inversesqrt(max(dot(value, value), 0.00000001));
}


vec3 LinearToSrgb(vec3 c)
{
    return mix(12.92*c,1.055*pow(c,vec3(1.0/2.4))-0.055,step(vec3(0.0031308),c));
}
float GeometryGGX(float cosine,float alpha2)
{
    return 2.0*cosine/max(cosine+sqrt(alpha2+(1.0-alpha2)*cosine*cosine),0.000001);
}

// Low-frequency sky/ground approximation; not a cubemap or prefiltered IBL.
vec3 EnvironmentColor(float up)
{
    return mix(vec3(0.12,0.10,0.08),vec3(0.25,0.30,0.40),clamp(up*0.5+0.5,0.0,1.0));
}
vec3 LocalIndirect(vec3 N,vec3 V,vec3 albedo,vec3 f0,float metal,float r,float trans){
    if(!hasSceneGi||alphaMode==2||trans>0.0)return vec3(0);
    vec3 F=f0+(max(vec3(1.0-r),f0)-f0)*pow(1.0-max(dot(N,V),0.0),5.0);
    return texture(sceneGiImage,gl_FragCoord.xy/sceneGiViewport).rgb*albedo*(1.0-F)*(1.0-metal)*(1.0-trans)*max(ambientStrength,0.0);
}
vec3 EnvironmentLight(vec3 N,vec3 V,vec3 albedo,vec3 f0,float metal,float r)
{
    float nv=max(dot(N,V),0.0);
#if !defined(CLASSIC_LIGHTING)
    if(hasEnvironmentMap&&lightingModel==1) {
        vec3 F=f0+(max(vec3(1.0-r),f0)-f0)*pow(1.0-nv,5.0);
        vec3 diffuse=(1.0-F)*(1.0-metal)*albedo*texture(environmentIrradiance,N).rgb*max(ambientStrength,0.0);
        vec3 reflected=textureLod(environmentSpecular,reflect(-V,N),r*environmentMaxLod).rgb;
        vec2 brdf=texture(environmentBrdf,vec2(nv,r)).rg;
        if(!hasRayReflections)return diffuse*max(environmentStrength,0.0)+ReflectionRadiance(reflected,max(environmentStrength,0.0))*(f0*brdf.x+brdf.y)+LocalIndirect(N,V,albedo,f0,metal,r,transmission);
        vec3 specular=ReflectionRadiance(reflected,max(environmentStrength,0.0))*(f0*brdf.x+brdf.y);
        return (RaySurfaceValid()?(1.0-F)*(1.0-metal)*albedo*RayLighting().rgb*max(ambientStrength,0.0):diffuse*max(environmentStrength,0.0))+specular;
    }
#endif
    vec3 F=f0+(max(vec3(1.0-r),f0)-f0)*pow(1.0-nv,5.0);
    vec3 diffuse=(1.0-F)*(1.0-metal)*albedo*EnvironmentColor(N.y)*max(ambientStrength,0.0);
    vec3 R=reflect(-V,N);
    vec3 reflected=mix(EnvironmentColor(R.y),EnvironmentColor(0.0),r*r);
    vec3 specular=ReflectionRadiance(reflected,max(environmentStrength,0.0))*F*(1.0-0.5*r);
    return diffuse*max(environmentStrength,0.0)+specular+LocalIndirect(N,V,albedo,f0,metal,r,transmission);
}
vec3 ClearcoatEnvironment(vec3 N,vec3 V,float r)
{
    float nv=max(dot(N,V),0.0);
    if(hasEnvironmentMap) {
        vec3 reflected=textureLod(environmentSpecular,reflect(-V,N),r*environmentMaxLod).rgb;
        vec2 brdf=texture(environmentBrdf,vec2(nv,r)).rg;
        if(!hasRayReflections)return reflected*(0.04*brdf.x+brdf.y)*max(environmentStrength,0.0);
        return ReflectionRadiance(reflected,max(environmentStrength,0.0))*(0.04*brdf.x+brdf.y);
    }
    vec3 R=reflect(-V,N);
    float F=0.04+0.96*pow(1.0-nv,5.0);
    return mix(EnvironmentColor(R.y),EnvironmentColor(0.0),r*r)*F*(1.0-0.5*r)*max(environmentStrength,0.0);
}
uniform bool hasVolumetricFog=false;
uniform sampler3D volumetricFogTexture;
uniform vec3 fogCameraForward;
uniform vec4 fogParameters;
vec4 FogAtSurface(){
    if(!hasVolumetricFog)return vec4(0,0,0,1);
    float depth=dot(i.worldPosition-cameraPosition,fogCameraForward);
    float z=clamp(log(max(depth,fogParameters.x)/fogParameters.x)/log(fogParameters.y/fogParameters.x),0.0,1.0);
    float slices=float(textureSize(volumetricFogTexture,0).z);
    return texture(volumetricFogTexture,vec3(gl_FragCoord.xy/fogParameters.zw,(z*(slices-1.0)+.5)/slices));
}
uniform sampler2D causticImage;
uniform bool hasCaustics=false;
// Retained for ray-lit jelly.
uniform int jellyCount=0;
uniform vec3 jellyCenter[4],jellyHalf[4];
uniform bool jellySurface=false;
uniform mat4 jellyFromWorld;
float jellyShade=1.0;
// Raster-only local receivers. All tile coordinates are in world space,
// so the pattern stays attached to the caster as the camera moves.
uniform int cutCount=0,gelCount=0;
uniform vec4 focusBox;
uniform vec4 cutOrigin[4],cutAxes[4],cutMix[4];
uniform vec4 gelOrigin[4],gelAxes[4],gelTint[4];
vec3 focusTile(float index,vec2 q,float lod){
    vec2 tile=vec2(mod(index,4.),floor(index*.25));
    return textureLod(causticImage,(tile+.5+q/3.6)*.25,lod).rgb;
}
vec3 localFocus(vec3 p,vec3 n,vec3 base){
    vec2 dx=dFdx(p.xz),dy=dFdy(p.xz);
    if(n.y<=.45||lightDirection.y>=0.||any(lessThan(p.xz,focusBox.xy))||
       any(greaterThan(p.xz,focusBox.zw)))return vec3(0);
    float footprint=89.*max(length(dx),length(dy));
    vec2 tilt=lightDirection.xz/max(.4,-lightDirection.y);
    vec3 total=vec3(0);
    for(int k=0;k<cutCount;++k){
        vec4 o=cutOrigin[k];
        float gap=(o.z-p.y)*o.w;
        if(gap<-.05||gap>=1.65)continue;
        vec2 rel=((p.xz-o.xy)*o.w-tilt*(gap-.08))*1.32;
        if(dot(rel,rel)>3.1)continue;
        vec4 axes=cutAxes[k],w=cutMix[k];
        vec2 q=vec2(dot(axes.xy,rel),dot(axes.zw,rel));
        float lod=clamp(log2(max(.01,footprint*o.w*1.32)),0.,4.);
        vec3 a=mix(focusTile(w.x,q,lod),focusTile(w.x+1.,q,lod),w.y);
        vec3 b=mix(focusTile(w.x+3.,q,lod),focusTile(w.x+4.,q,lod),w.y);
        vec3 c=mix(a,b,w.z);
        float gray=dot(c,vec3(.33333));
        c=max(vec3(0),mix(vec3(gray),c,2.05*w.w));
        total+=c*(4.15/(1.+2.*abs(gap)))*(1.-smoothstep(1.,1.65,gap));
    }
    for(int k=0;k<gelCount;++k){
        vec4 o=gelOrigin[k],axes=gelAxes[k],tint=gelTint[k];
        float gap=(o.z-p.y)*o.w;
        if(gap<-.28||gap>=2.)continue;
        vec2 rel=p.xz-o.xy-tilt*(max(0.,gap)+.105)/o.w;
        vec2 q=vec2(dot(rel,axes.xy),dot(rel,axes.zw));
        q*=.94;
        q+=.052*(tint.w-1.)*q.yx;
        if(dot(q,q)>3.1)continue;
        float lod=clamp(log2(max(.01,footprint*max(length(axes.xy),length(axes.zw)))),0.,4.);
        vec2 flux=focusTile(12.,q,lod).rg;
        float power=(1.-smoothstep(1.,2.,gap))/(1.+2.*max(gap,0.));
        jellyShade*=1.-flux.g*power*1.48;
        total+=tint.rgb*flux.r*power*4.8;
    }
    return total*max(lightColor,vec3(0))*sqrt(max(base,vec3(0)))*(-lightDirection.y)*smoothstep(.45,.95,n.y);
}

vec3 jellyFocus(vec3 p,vec3 normal,vec3 base)
{
    if(normal.y<.45||lightDirection.y>=0.0)return vec3(0);
    vec3 flux=vec3(0);
    for(int k=0;k<jellyCount;++k){
        vec3 h=jellyHalf[k],delta=p-jellyCenter[k];
        float gap=-delta.y-h.y;
        if(gap<-.28*h.y||gap>2.2*h.y)continue;
        vec2 q=(delta.xz-lightDirection.xz*(max(gap,0.0)+h.y*.12)/max(.35,-lightDirection.y))/h.xz;
        if(max(abs(q.x),abs(q.y))>1.85)continue;
        vec2 u=q*q;u=u*u;
        float r=pow(max(dot(u,u),1e-8),.125);
        float a=atan(q.y,q.x+.0001);
        jellyShade*=1.0-.58*(1.0-smoothstep(.85,1.55,r))*exp(-max(0.0,gap)/h.y);
        a+=.05*sin(13.0*q.x+9.0*q.y)+.06*sin(8.0*q.y);
        float wave=sin(21.0*a+1.8*sin(7.0*a+3.0*r))+sin(33.0*a-4.0*r);
        float focus=exp(-16.0*abs(r-1.012+.036*wave));
        float rays=pow(max(0.0,.5+.25*wave),4.0)*exp(-5.0*abs(r-1.12));
        float spread=exp(-4.5*abs(r-.98));
        flux+=vec3(.008,.84,1.0)*(.23*spread+2.2*focus+4.1*rays)*
              exp(-1.7*max(gap/h.y,0.0))*smoothstep(.45,.95,normal.y);
    }
    return flux*sqrt(max(base,vec3(0)))*max(lightColor,vec3(0))*max(0.0,-lightDirection.y);
}
vec3 jellyFloorLight=vec3(0);
vec3 causticResponse=vec3(0);
vec3 DisplayColor(vec3 radiance)
{
    #if defined(PASS_RAYINPUTS) || defined(PASS_REFLECTIONINPUTS)
    return min(max(radiance,vec3(0)),vec3(60000));
#endif
    radiance=radiance*jellyShade+jellyFloorLight;
    if(hasCaustics)radiance+=causticResponse*max(texelFetch(causticImage,ivec2(gl_FragCoord.xy),0).rgb,vec3(0));
    vec4 fog=FogAtSurface();radiance=radiance*fog.a+fog.rgb;
    vec3 exposed=max(radiance,vec3(0.0))*exp2(clamp(exposureEV,-6.0,6.0));
    if(hdrOutput)return min(exposed,vec3(60000.0));
    return LinearToSrgb(exposed/(1.0+exposed));
}

vec2 MapUV(int slot)
{
    vec2 uv=mapCoord[slot]==1?i.uv1:mapCoord[slot]==2?i.uv2:i.uv;
    uv*=textureTiling;vec4 transform=mapTransform[slot];uv*=transform.zw;
    float c=cos(mapRotation[slot]),s=sin(mapRotation[slot]);return mat2(c,s,-s,c)*uv+transform.xy;
}
mat3 TangentFrame(vec3 N,vec2 uv)
{
    if(abs(i.worldTangent.w)>0.5){vec3 T=SafeNormalize(i.worldTangent.xyz-N*dot(N,i.worldTangent.xyz));return mat3(T,cross(N,T)*sign(i.worldTangent.w),N);}
    vec3 dx=dFdx(i.worldPosition),dy=dFdy(i.worldPosition);vec2 tx=dFdx(uv),ty=dFdy(uv);
    float determinant=tx.x*ty.y-tx.y*ty.x;
    if(abs(determinant)>1e-10){vec3 T=(dx*ty.y-dy*tx.y)/determinant;vec3 B=(dy*tx.x-dx*ty.x)/determinant;T-=N*dot(N,T);if(dot(T,T)>1e-12){T=SafeNormalize(T);return mat3(T,cross(N,T)*(dot(cross(N,T),B)<0.0?-1.0:1.0),N);}}
    vec3 up=abs(N.y)<0.99?vec3(0,1,0):vec3(1,0,0);vec3 T=SafeNormalize(cross(up,N));return mat3(T,cross(N,T),N);
}
vec3 MapNormal(vec3 N,sampler2D image,int slot,float strength)
{
    vec2 uv=MapUV(slot);vec3 value=texture(image,uv).xyz*2.0-1.0;value.xy*=max(strength,0.0);return dot(value,value)>1e-12?SafeNormalize(TangentFrame(N,uv)*value):N;
}

// Coordinates remain local to a cascade until the final atlas lookup. Clamp
// each PCF tap inside its own tile so neighboring cascades never leak in.
int DirectionalCascade(float depth){
    if(shadowCascadeCount<=1)return 0;
    return depth<shadowCascadeSplits.y?1:depth<shadowCascadeSplits.z?2:3;
}
float NearShadowWeight(vec3 world){
    vec4 clip=shadowCascadeMatrices[0]*vec4(world,1);vec3 p=clip.xyz/clip.w*.5+.5;
    if(clip.w<=0.0||p.z<0.0||p.z>1.0)return 0.0;
    float edge=min(min(p.x,p.y),min(1.0-p.x,1.0-p.y));
    // Only the outer 1.26m of the 36m legacy footprint changes resolution.
    // A covered receiver never drops to a coarse map just past 16m view depth.
    float depthMargin=1.26*shadowCascadeBiasScales.x/99.0;
    return smoothstep(.001,.035,edge)*smoothstep(0.0,depthMargin,min(p.z,1.0-p.z));
}
vec4 DirectionalTile(int cascade){
    if(shadowCascadeCount<=1)return vec4(0,0,1,1);
    if(cascade==0)return vec4(0,0,.5,1);
    return vec4(.5+float((cascade-1)%2)*.25,float((cascade-1)/2)*.5,.25,.5);
}
float DirectionalCascadeSample(int cascade,vec3 world,vec3 worldDx,vec3 worldDy,float normalDotLight,int radius,bool curved){
    mat4 matrix=shadowCascadeCount>1?shadowCascadeMatrices[cascade]:lightSpaceMatrix;
    vec4 clip=matrix*vec4(world,1);vec3 projected=clip.xyz/clip.w*.5+.5;
    vec3 dx=(matrix*vec4(worldDx,0)).xyz*.5,dy=(matrix*vec4(worldDy,0)).xyz*.5;
    float determinant=dx.x*dy.y-dx.y*dy.x;vec2 gradient=vec2(0);
    if(abs(determinant)>1e-12)gradient=vec2(dy.y*dx.z-dx.y*dy.z,dx.x*dy.z-dy.x*dx.z)/determinant;
    if(any(lessThan(projected,vec3(0)))||any(greaterThan(projected,vec3(1))))return 0.0;
    float scale=shadowCascadeCount>1?shadowCascadeBiasScales[cascade]:1.0;
    float bias=max(max(shadowBias,0.0)*(1.0-normalDotLight),max(shadowBias,.00005)*.5)*scale;
    vec4 tile=DirectionalTile(cascade);
    vec2 tileSize=vec2(textureSize(shadowMap,0))*tile.zw,texel=1.0/tileSize;
    // A compact 4x4 tent also filters the near cascade instead of a single bilinear cell.
    if(shadowCascadeCount>1)radius=min(radius,1);
    vec2 texelPosition=projected.xy*tileSize-.5,base=floor(texelPosition),fraction=fract(texelPosition);
    float support=float(radius+1),shadow=0,total=0;
    for(int x=-radius;x<=radius+1;++x)for(int y=-radius;y<=radius+1;++y){
        vec2 weightXY=max(vec2(support)-abs(vec2(x,y)-fraction),vec2(0));float weight=weightXY.x*weightXY.y;
        vec2 local=clamp((base+vec2(x,y)+.5)*texel,texel*.5,vec2(1)-texel*.5);
        float depth=texture(shadowMap,tile.xy+local*tile.zw).r;
        float correction=dot(gradient,local-projected.xy);
        // A tangent plane extrapolated across curved silhouettes can cross unrelated facets.
        if(curved)correction=clamp(correction,-bias,bias);
        shadow+=float(projected.z+correction-bias>depth)*weight;total+=weight;
    }
    return shadow/max(total,1e-8);
}
// Keep planar/synthetic callers on exact receiver-plane correction.
float DirectionalCascadeSample(int cascade,vec3 world,vec3 worldDx,vec3 worldDy,float normalDotLight,int radius){
    return DirectionalCascadeSample(cascade,world,worldDx,worldDy,normalDotLight,radius,false);
}
float DirectionalShadowAt(vec3 world,vec3 worldDx,vec3 worldDy,float normalDotLight,int radius,bool curved){
    if(!hasShadowMap)return 0.0;
    if(shadowCascadeCount<=1)return DirectionalCascadeSample(0,world,worldDx,worldDy,normalDotLight,radius,curved)*clamp(shadowStrength,0.0,1.0);
    float depth=-(shadowCameraView*vec4(world,1)).z,nearWeight=NearShadowWeight(world),shadow=0.0;
    if(nearWeight<1.0){
        int cascade=DirectionalCascade(depth);
        shadow=DirectionalCascadeSample(cascade,world,worldDx,worldDy,normalDotLight,radius,curved);
        if(cascade<3){
            float begin=cascade==1?0.0:shadowCascadeSplits[cascade-1],end=shadowCascadeSplits[cascade];
            float blend=smoothstep(end-(end-begin)*.1,end,depth);
            if(blend>0.0)shadow=mix(shadow,DirectionalCascadeSample(cascade+1,world,worldDx,worldDy,normalDotLight,radius,curved),blend);
        }
    }
    if(nearWeight>0.0)shadow=mix(shadow,DirectionalCascadeSample(0,world,worldDx,worldDy,normalDotLight,radius,curved),nearWeight);
    float end=shadowCascadeSplits.w,fade=smoothstep(end-(end-shadowCascadeSplits.z)*.1,end,depth);
    return shadow*(1.0-fade)*clamp(shadowStrength,0.0,1.0);
}
float DirectionalShadowAt(vec3 world,vec3 worldDx,vec3 worldDy,float normalDotLight,int radius){
    return DirectionalShadowAt(world,worldDx,worldDy,normalDotLight,radius,false);
}
float CalculateShadow(vec3 N,vec3 L){
    vec3 dx=dFdx(i.worldPosition),dy=dFdy(i.worldPosition);
    vec3 nx=dFdx(N),ny=dFdy(N);
    bool curved=dot(nx,nx)+dot(ny,ny)>1e-12;
    if(RaySurfaceValid())return 1.0-(hasRaySoftShadows?SoftShadowVisibility(0):float(uint(RayLighting().a)>>16)/255.0)*PomHeightVisibility(L);
    return DirectionalShadowAt(rasterShadowReceiverPosition,dx,dy,max(dot(N,L),0.0),clamp(shadowFilterRadius,0,3),curved);
}
// Thin-film interference adapted from Khronos glTF-Sample-Renderer (Apache-2.0).
// Adapted from Khronos glTF-Sample-Renderer; see Licenses/glTF-Sample-Renderer.txt.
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

vec3 evalIridescence(float outsideIOR, float eta2, float cosTheta1, float thinFilmThickness, vec3 baseF0) {
    vec3 I;

    // Force iridescenceIor -> outsideIOR when thinFilmThickness -> 0.0
    float iridescenceIor = mix(outsideIOR, eta2, smoothstep(0.0, 0.03, thinFilmThickness));
    // Evaluate the cosTheta on the base layer (Snell law)
    float sinTheta2Sq = sq(outsideIOR / iridescenceIor) * (1.0 - sq(cosTheta1));

    // Handle TIR:
    float cosTheta2Sq = 1.0 - sinTheta2Sq;
    if (cosTheta2Sq < 0.0) {
        return vec3(1.0);
    }

    float cosTheta2 = sqrt(cosTheta2Sq);

    // First interface
    float R0 = IorToFresnel0(iridescenceIor, outsideIOR);
    float R12 = F_Schlick(R0, cosTheta1);
    float R21 = R12;
    float T121 = 1.0 - R12;
    float phi12 = 0.0;
    if (iridescenceIor < outsideIOR) phi12 = M_PI;
    float phi21 = M_PI - phi12;

    // Second interface
    vec3 baseIOR = Fresnel0ToIor(clamp(baseF0, 0.0, 0.9999)); // guard against 1.0
    vec3 R1 = IorToFresnel0(baseIOR, iridescenceIor);
    vec3 R23 = F_Schlick(R1, cosTheta2);
    vec3 phi23 = vec3(0.0);
    if (baseIOR[0] < iridescenceIor) phi23[0] = M_PI;
    if (baseIOR[1] < iridescenceIor) phi23[1] = M_PI;
    if (baseIOR[2] < iridescenceIor) phi23[2] = M_PI;

    // Phase shift
    float OPD = 2.0 * iridescenceIor * thinFilmThickness * cosTheta2;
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
    for (int m = 1; m <= 2; ++m)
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
    float scatterWeight,scatterOpticalDepth;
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
    if(s.film>0.0)f=mix(f,evalIridescence(1.0,iridescenceIor,cosine,s.filmThickness,s.f0),s.film);
    return clamp(f,0.0,1.0);
}
float GgxSpecular(Surface s,vec3 V,vec3 L,vec3 H)
{
    float nv=max(dot(s.N,V),0.0),nl=max(dot(s.N,L),0.0),nh=max(dot(s.N,H),0.0);
    float alpha=max(s.r*s.r,0.001);
    if(s.aniso>0.0){float at=mix(alpha,1.0,s.aniso*s.aniso),ab=alpha;vec3 f=vec3(ab*dot(s.T,H),at*dot(s.B,H),at*ab*nh);float w=at*ab/max(dot(f,f),0.000000000001);float D=at*ab*w*w/M_PI;float g=nl*length(vec3(at*dot(s.T,V),ab*dot(s.B,V),nv))+nv*length(vec3(at*dot(s.T,L),ab*dot(s.B,L),nl));return D*0.5/max(g,0.000001);}
    float a2=alpha*alpha;float denom=nh*nh*(a2-1.0)+1.0;float D=a2/max(M_PI*denom*denom,0.000000000001);// Cancel the Smith cosine factors before division. Clamping 4*NdotV*NdotL
    // separately suppresses highlights abruptly at grazing shading normals.
    return D/max((nv+sqrt(a2+(1.0-a2)*nv*nv))*(nl+sqrt(a2+(1.0-a2)*nl*nl)),0.000001);
}
vec3 ScatterBackLight(Surface s,vec3 V,vec3 L)
{
    float back=max(-dot(s.N,L),0.0);
    float forward=pow(max(dot(-L,V),0.0),mix(2.0,8.0,clamp(scatterAnisotropy*.5+.5,0.0,1.0)));
    float through=exp(-s.scatterOpticalDepth/max(back,0.2));
    vec3 F=Fresnel(s,max(dot(s.N,V),0.0));
    return (1.0-F)*(1.0-s.metal)*multiscatterColor*back*through*(1.0+forward*3.0)/M_PI;
}
float BackShadow(vec3 position)
{
    if(!hasShadowMap)return 0.0;
    return DirectionalShadowAt(position,dFdx(position),dFdy(position),0.0,1);
}
vec3 ScatterLight(Surface s,vec3 V,vec3 L)
{
    float front=clamp((dot(s.N,L)+0.5)/1.5,0.0,1.0);
    vec3 F=Fresnel(s,max(dot(s.N,V),0.0));
    return (1.0-F)*(1.0-s.metal)*multiscatterColor*front/M_PI+ScatterBackLight(s,V,L);
}
vec3 EvaluatePunctual(Surface s,vec3 V,vec3 L)
{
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
    if(sheenMax>0.0){float energy=max(texture(environmentCharlieLut,vec2(nv,s.sheenR)).b,texture(environmentCharlieLut,vec2(nl,s.sheenR)).r);result*=max(1.0-sheenMax*energy,0.0);result+=s.sheen*CharlieDistribution(max(dot(s.N,H),0.0),s.sheenR)*SheenVisibility(nl,nv,s.sheenR)*nl;}
    if(s.coat>0.0){float cnv=max(dot(s.C,V),0.0),cnl=max(dot(s.C,L),0.0),cnh=max(dot(s.C,H),0.0);float a2=pow(s.coatR,4.0),denom=cnh*cnh*(a2-1.0)+1.0;float Fc=F_Schlick(0.04,cnv);float spec=a2/max(M_PI*denom*denom,0.000000000001)*GeometryGGX(cnv,a2)*GeometryGGX(cnl,a2)/max(4.0*cnv*cnl,0.000001);result=result*(1.0-s.coat*Fc)+vec3(s.coat*Fc*spec*cnl);}
    return result;
}
void CausticReceiver(Surface s,vec3 V,vec3 L){
    if(!hasCaustics||s.trans>.001){causticResponse=vec3(0);return;}
    vec3 F=Fresnel(s,max(dot(V,SafeNormalize(V+L)),0.0));
    causticResponse=(1.0-F)*(1.0-s.metal)*(1.0-s.trans)*s.base*(1.0-s.dt)/M_PI;
    causticResponse*=1.0-s.scatterWeight;
    causticResponse*=1.0-s.coat*F_Schlick(.04,max(dot(s.C,V),0.0));
}
void GetPunctualLight(int index,out vec3 L,out vec3 radiance)
{
    vec4 position=punctualPositionRange[index],color=punctualColorIntensity[index];
    vec4 direction=punctualDirectionOuter[index],kind=punctualInnerType[index];
    vec3 toLight=position.xyz-i.worldPosition;
    float distance2=max(dot(toLight,toLight),0.000001);
    L=kind.y<0.5?-direction.xyz:SafeNormalize(toLight);
    float attenuation=kind.y<0.5?1.0:1.0/distance2;
    if(position.w>0.0&&kind.y>=0.5)
        attenuation*=pow(clamp(1.0-pow(sqrt(distance2)/position.w,4.0),0.0,1.0),2.0);
    if(kind.y>1.5) {
        float angle=dot(-L,direction.xyz);
        attenuation*=pow(clamp((angle-direction.w)/max(kind.x-direction.w,0.000001),0.0,1.0),2.0);
    }
    radiance=color.rgb*color.a*attenuation*PunctualVisibility(index);
}
vec3 BlinnPhongLight(vec3 N,vec3 V,vec3 L,vec3 albedo,float exponent,float strength)
{
    float nl=max(dot(N,L),0.0),nh=max(dot(N,SafeNormalize(L+V)),0.0);
    return max(diffuseStrength,0.0)*albedo*nl+max(strength,0.0)*(nl>0.0?pow(nh,max(exponent,1.0)):0.0);
}
vec3 PunctualBlinnPhongLighting(vec3 N,vec3 V,vec3 albedo,float exponent,float strength)
{
    vec3 result=vec3(0);
    for(int index=0;index<min(punctualCount,16);++index) {
        vec3 L,radiance;GetPunctualLight(index,L,radiance);
        result+=BlinnPhongLight(N,V,L,albedo,exponent,strength)*radiance;
    }
    return result;
}
vec3 PunctualLighting(Surface s,vec3 V)
{
    vec3 result=vec3(0);
    for(int index=0;index<min(punctualCount,16);++index) {
        vec3 L,radiance;GetPunctualLight(index,L,radiance);
        result+=EvaluatePunctual(s,V,L)*radiance;
    }
    return result;
}
vec3 Absorption(vec3 value,float distance)
{
    return attenuationDistance>0.0?value*pow(clamp(attenuationColor,vec3(0.000001),vec3(1)),vec3(distance/attenuationDistance)):value;
}
vec3 InverseDisplay(vec3 color)
{
    if(hdrOutput)return max(color,vec3(0))/exp2(clamp(exposureEV,-6.0,6.0));
    vec3 linear=SrgbToLinear(clamp(color,0.0,0.9999));return linear/max(vec3(1.0)-linear,vec3(0.0001))/exp2(clamp(exposureEV,-6.0,6.0));
}
// Screen-space exit estimate for closed, scattering volumes. The depth image
// belongs to this draw only. Reject missing samples at silhouettes.
bool ShellPoint(vec2 uv,out vec3 point)
{
    if(any(lessThan(uv,vec2(0)))||any(greaterThanEqual(uv,vec2(1))))return false;
    uv=(floor(uv*scatterViewport)+0.5)/scatterViewport;
    float z=textureLod(scatterBackDepth,uv,0.0).r;
    if(z>=1.0)return false;
    vec4 p=scatterInverseVP*vec4(uv*2.0-1.0,z*2.0-1.0,1);
    if(p.w<=0.000001)return false;
    point=p.xyz/p.w;
    return true;
}
bool ShellUV(vec3 point,out vec2 uv)
{
    vec4 clip=transmissionViewProjection*vec4(point,1);
    if(clip.w<=0.000001)return false;
    uv=clip.xy/clip.w*0.5+0.5;
    return all(greaterThanEqual(uv,vec2(0)))&&all(lessThan(uv,vec2(1)));
}
bool ShellTransmission(vec3 V,vec3 inside,float eta,float rough,float chord,
                       out vec3 radiance,inout float path)
{
    // Project onto the rear plane, then refine against the depth at the displaced pixel.
    float advance=max(dot(inside,-V),0.25);
    float t=chord/advance;
    vec2 uv;
    vec3 rear;
    if(!ShellUV(i.worldPosition+inside*t,uv)||!ShellPoint(uv,rear))return false;
    vec2 stepUV=2.0/scatterViewport;
    vec3 a,b,c,d;
    if(!ShellPoint(uv-vec2(stepUV.x,0),a)||!ShellPoint(uv+vec2(stepUV.x,0),b)||
       !ShellPoint(uv-vec2(0,stepUV.y),c)||!ShellPoint(uv+vec2(0,stepUV.y),d))return false;
    vec3 inward=SafeNormalize(cross(b-a,d-c));
    if(dot(inward,V)<0.0)inward=-inward;
    float cosine=-dot(inside,inward);
    if(cosine<0.05)return false;
    float refined=dot(i.worldPosition-rear,inward)/cosine;
    if(refined<=0.0||refined>t*2.0)return false;
    vec3 exitPoint=i.worldPosition+inside*refined;
    vec3 outgoing=refract(inside,inward,eta);
    // No further interface is available for internal bounces.
    if(dot(outgoing,outgoing)<0.001)return false;
    if(!ShellUV(exitPoint,uv))return false;
    float z=textureLod(sceneDepth,uv,0.0).r;
    if(z<=gl_FragCoord.z)return false;
    vec4 bg=scatterInverseVP*vec4(uv*2.0-1.0,z*2.0-1.0,1);
    if(z<1.0&&bg.w>0.000001){
        float gap=dot(bg.xyz/bg.w-exitPoint,-V);
        vec2 shifted;
        float confidence=smoothstep(0.1,0.65,-dot(outgoing,inward))*smoothstep(0.1,0.6,dot(outgoing,-V));
        if(gap>0.0&&ShellUV(exitPoint+outgoing*min(gap/max(dot(outgoing,-V),0.2),0.65*chord),shifted)
           &&textureLod(sceneDepth,shifted,0.0).r>gl_FragCoord.z)uv=mix(uv,shifted,confidence);
    }
    float lod=rough*rough*max(log2(max(transmissionViewport.x,transmissionViewport.y))-2.0,0.0);
    radiance=InverseDisplay(textureLod(sceneColor,uv,lod).rgb);
    // Fade the correction when the inferred exit hits an adjacent face or
    // approaches total internal reflection. The measured chord stays continuous.
    float agreement=smoothstep(0.0,0.5,-dot(outgoing,inward))*
                    (1.0-smoothstep(0.08,0.42,abs(refined-t)/max(t,0.0001)));
    path=mix(chord,refined,agreement);
    return true;
}
vec3 TransmissionSample(vec3 N,vec3 V,float r,float eta,float distance)
{
    if(RaySurfaceValid()){vec4 traced=texture(rayReflectionImage,vec3(gl_FragCoord.xy/rayViewport,5));if(traced.a>.5)return traced.rgb;}
    vec3 ray=refract(-V,N,1.0/max(eta,1.0));if(dot(ray,ray)<0.000001)ray=reflect(-V,N);
    vec3 environment=hasEnvironmentMap?textureLod(environmentSpecular,ray,r*environmentMaxLod).rgb*max(environmentStrength,0.0):EnvironmentColor(ray.y);
    if(!hasSceneColor)return environment;
    vec4 end=transmissionViewProjection*vec4(i.worldPosition+ray*distance,1.0);
    vec2 uv=end.xy/max(end.w,0.000001)*0.5+0.5;
    if(end.w<=0.0||any(lessThan(uv,vec2(0)))||any(greaterThan(uv,vec2(1))))return environment;
    if(texture(sceneDepth,uv).r<gl_FragCoord.z-0.0001)uv=gl_FragCoord.xy/transmissionViewport;
    float lod=r*r*max(log2(max(transmissionViewport.x,transmissionViewport.y))-2.0,0.0);
    return InverseDisplay(textureLod(sceneColor,uv,lod).rgb);
}
#if defined(PASS_LIT) && !defined(BASIC_PBR) && !defined(PASS_RAYINPUTS) && !defined(PASS_SCATTER) && !defined(PASS_SCATTERDEPTH)
#define SPECIAL_TRANSPARENT_PASS
// Planes are local. Directions and interface angles stay in world space:
// the local ray parameter is world distance even under non-uniform scale.
uniform int diamondCount=0;
uniform vec4 diamondPlanes[80];
uniform mat4 diamondInverse;
vec3 diamondSky(vec3 ray,vec3 L)
{
    vec3 sky=hasEnvironmentMap?textureLod(environmentSpecular,ray,roughness*environmentMaxLod).rgb*
        max(environmentStrength,0.0):EnvironmentColor(ray.y);
    float sun=pow(clamp(dot(ray,L),0.0,1.0),mix(1200.0,120.0,clamp(roughness*6.0,0.0,1.0)));
    // Broad key and rim reflectors keep the cut readable against flat skies.
    float key=pow(max(0.0,dot(ray,normalize(vec3(-.6,.55,.43)))),34.0);
    float rim=pow(max(0.0,dot(ray,normalize(vec3(.82,.28,-.42)))),62.0);
    float strip=exp(-28.0*abs(ray.y-.26+.23*ray.x))*smoothstep(-.5,.5,ray.z);
    float band=smoothstep(-.09,.18,ray.y);
    vec3 reflected=sky*mix(.45,1.02,band);
    return reflected+max(lightColor,vec3(0))*(sun*5.0+key*1.7+rim*2.2+strip*.72);
}
vec3 diamondExit(vec3 exitPoint,vec3 ray,vec3 L)
{
    vec3 env=diamondSky(ray,L);
    if(!hasSceneColor)return env;
    // Reproject a nearby scene receiver. Reject samples outside the screen,
    // in front of the gem, or behind the camera.
    vec2 uv;
    if(!ShellUV(exitPoint+ray*max(.12,thicknessScale*.58),uv))return env;
    float depth=textureLod(sceneDepth,uv,0.0).r;
    if(depth>=1.0||depth<=gl_FragCoord.z)return env;
    float border=min(min(uv.x,uv.y),min(1.0-uv.x,1.0-uv.y));
    vec3 receiver=InverseDisplay(textureLod(sceneColor,uv,0.0).rgb);
    return mix(env,receiver,.64*smoothstep(0.0,.055,border));
}
float diamondPath(vec3 N,vec3 V,vec3 L,int channel,float eta)
{
    vec3 ray=refract(-V,N,1.0/eta);
    vec3 origin=(diamondInverse*vec4(i.worldPosition,1)).xyz;
    vec3 world=i.worldPosition;
    float travel=0.0;
    for(int bounce=0;bounce<8;++bounce){
        vec3 d=mat3(diamondInverse)*ray;
        // Only positive exit distances can win. On internal reflection
        // dot(ray, previousNormal) is negative, so the previous face drops
        // out naturally. Process the tail separately (73 or 25 facets).
        vec4 nearest=vec4(0),winner=vec4(-1);
        vec4 o=vec4(-origin,1),dir=vec4(d,0);
        int full=diamondCount&~3;
        for(int face=0;face<full;face+=4){
            mat4 hull=mat4(diamondPlanes[face],diamondPlanes[face+1],
                           diamondPlanes[face+2],diamondPlanes[face+3]);
            vec4 gap=o*hull;
            vec4 invT=(dir*hull)/max(gap,vec4(1e-10));
            invT=mix(invT,vec4(0),lessThanEqual(gap,vec4(0)));
            winner=mix(winner,vec4(float(face))+vec4(0,1,2,3),greaterThan(invT,nearest));
            nearest=max(invT,nearest);
        }
        float invBest=max(max(nearest.x,nearest.y),max(nearest.z,nearest.w));
        int hit=int(invBest==nearest.x?winner.x:invBest==nearest.y?winner.y:
                    invBest==nearest.z?winner.z:winner.w);
        for(int face=full;face<diamondCount;++face){
            vec4 plane=diamondPlanes[face];
            float gap=dot(o,plane);
            float invT=dot(dir,plane)/max(1e-10,gap);
            if(gap>0.0&&invT>invBest){invBest=invT;hit=face;}
        }
        if(invBest<=0.0)break;
        float best=1.0/invBest;
        travel+=best;
        world+=ray*best;
        origin+=d*best;
        vec3 inward=-normalize(transpose(mat3(diamondInverse))*diamondPlanes[hit].xyz);
        vec3 outgoing=refract(ray,inward,eta);
        if(dot(outgoing,outgoing)>.00001){
            float f0=(eta-1.0)/(eta+1.0);
            float F=F_Schlick(f0*f0,max(dot(outgoing,-inward),0.0));
            vec3 value=mix(diamondExit(world,outgoing,L),diamondSky(reflect(ray,inward),L),F);
            return Absorption(value,travel)[channel];
        }
        ray=reflect(ray,inward);
    }
    return Absorption(diamondSky(ray,L),travel)[channel];
}
vec3 diamondRadiance(vec3 N,vec3 V,vec3 L,vec3 tint)
{
    vec3 inner;
    for(int c=0;c<3;++c)inner[c]=diamondPath(N,V,L,c,SpectralIor(ior,dispersion,c));
    vec3 reflection=diamondSky(reflect(-V,N),L);
    float f0=(ior-1.0)/(ior+1.0);
    float F=F_Schlick(f0*f0,max(dot(N,V),0.0));
    return mix(inner*tint,reflection,F);
}
// Trace only the cells crossed by the refracted segment. Each cell contains
// at most one analytic air sphere, fully inside the cell, with no extra meshes.
vec4 jellyRandom(ivec3 cell)
{
    uvec3 p=uvec3(cell);
    uint n=p.x*73856093u ^ p.y*19349663u ^ p.z*83492791u;
    n=(n^(n>>16))*0x7feb352du;
    n=(n^(n>>15))*0x846ca68bu;
    n^=n>>16;
    return vec4((uvec4(n)>>uvec4(0,8,16,24))&255u)/255.0;
}
vec3 jellyAir(vec3 tint,vec3 start,vec3 delta,float footprint)
{
    vec3 o=(start+.5)*8.0,d=delta*8.0;
    float len=length(d);
    if(len<.001||footprint>.055)return tint;
    d/=len;
    vec3 dir=mix(vec3(-1),vec3(1),greaterThanEqual(d,vec3(0)));
    vec3 stride=1.0/max(abs(d),vec3(.00001));
    ivec3 cell=ivec3(floor(o));
    vec3 nextFace=(.5+dir*(.5-fract(o)))*stride;
    for(int j=0;j<24;++j){
        vec4 h=jellyRandom(cell);
        vec3 center=vec3(cell)+.18+.64*h.xyz;
        vec3 c=center-o;
        float t=dot(c,d);
        float radius=.019+.155*pow(h.w,6.0);
        vec3 diff=d*t-c;
        float rr=dot(diff,diff);
        if(rr<radius*radius&&t>radius&&t<len-radius&&
           all(lessThan(abs(center-4.0),vec3(3.62)))){
            vec3 n=diff/radius;
            float edge=dot(n,n);
            vec3 bn=n-d*sqrt(max(0.0,1.0-edge));
            vec3 refl=reflect(d,bn);
            float sparkle=pow(max(dot(refl,normalize(vec3(-.32,.72,.62))),0.0),14.0);
            float band=smoothstep(.64,.98,abs(refl.y));
            vec3 air=tint*(.62-.59*smoothstep(.25,.78,edge))+
                     vec3(.45,1,1)*(.18*band+1.45*pow(edge,12.0))+vec3(7.0)*sparkle;
            return mix(tint,air,smoothstep(.12,1.0,radius/max(.001,footprint*8.0))*
                                (1.0-.46*t/len));
        }
        float tNext=min(nextFace.x,min(nextFace.y,nextFace.z));
        if(tNext>len)break;
        vec3 stepAxis=step(nextFace,vec3(tNext));
        cell+=ivec3(stepAxis*dir);
        nextFace+=stepAxis*stride;
    }
    return tint;
}
vec3 jellyRadiance(vec3 N,vec3 V,vec3 L,vec3 albedo,float shadow)
{
    vec3 p=i.worldPosition;
    vec3 local=(jellyFromWorld*vec4(p,1)).xyz;
    float footprint=max(length(dFdx(local)),length(dFdy(local)));
    float eta=max(1.001,ior);
    vec3 ray=refract(-V,N,1.0/eta);
    float path=thickness*thicknessScale;
    vec2 uv=gl_FragCoord.xy/max(transmissionViewport,vec2(1));
    if(hasScatterDepth){
        vec3 rear;
        if(ShellPoint(uv,rear)&&dot(p-rear,V)>0.0)path=length(p-rear);
    }
    float size=max(.001,thicknessScale);
    float depth=clamp(path/size,0.0,1.65);
    vec3 inner=mat3(jellyFromWorld)*ray;
    vec3 R=reflect(-V,N);
    float nv=clamp(dot(N,V),0.0,1.0);
    float rim=pow(1.0-nv,3.0);
    float fresnel=F_Schlick(.028,nv);
    // A short second projection approximates the exit interface; fall back to
    // a single offset near silhouettes and reject foreground leaks.
    vec3 behind;
    float adjusted=path;
    if(!hasSceneColor||!ShellTransmission(V,ray,eta,roughness,path,behind,adjusted))
        behind=TransmissionSample(N,V,roughness,eta,path);
    float optical=mix(depth,clamp(adjusted/size,0.0,1.6),.4);
    vec3 opticalTint=Absorption(vec3(1),optical*size);
    vec3 body=behind*opticalTint*albedo*transmission;
    // A second, tinted image of the opposed wall. Approximate the dominant
    // internal reflection using the exit in the moving jelly frame.
    // Keep the virtual rear wall continuous when the depth lookup switches
    // to its silhouette fallback. Limit it to the local unit cage.
    vec3 planes=(.5*sign(inner)-local)*sign(inner)/max(abs(inner),vec3(.0001));
    float cagePath=max(.001,min(planes.x,min(planes.y,planes.z)));
    vec3 exitLocal=local+inner*min(path,cagePath);
    vec3 boundary=abs(exitLocal);
    vec3 wall=SafeNormalize(sign(exitLocal)*pow(boundary,vec3(5.0)));
    vec3 bounce=reflect(inner,wall);
    float boundaryF=1.0-smoothstep(.52,.83,abs(dot(normalize(inner),wall)));
    vec3 mirror=hasEnvironmentMap?textureLod(environmentSpecular,reflect(ray,N),roughness*environmentMaxLod).rgb:
                                  EnvironmentColor(bounce.y);
    float internal=pow(max(0.0,1.0-abs(bounce.y+.46+.12*sin(9.0*exitLocal.x))),14.0);
    body=mix(body,mirror*opticalTint*vec3(.15,.40,.48)*environmentStrength,.65*boundaryF);
    body*=vec3(.22,.94,.86);
    vec3 env=hasEnvironmentMap?textureLod(environmentSpecular,R,roughness*environmentMaxLod).rgb:
                              EnvironmentColor(R.y);
    vec3 power=max(lightColor,vec3(0))*(1.0-shadow);
    vec3 key=power*.55+vec3(max(0.0,ambientStrength))*.75;
    vec3 aqua=vec3(.004,.81,1.0);
    float base=1.0-smoothstep(.055,.28,local.y+.5);
    float bend=clamp(length(N.xz)*abs(N.y)*2.0,0.0,1.0);
    float line=exp(-24.0*abs(N.y+.39+.12*sin(local.x*16.0+local.z*7.0)));
    float focus=base*(.07+1.25*pow(bend,5.0)+2.9*line);
    float edge=smoothstep(.28,.49,max(abs(local.x),abs(local.z)))*(1.0-nv);
    float ripple=sin(12.0*local.x+9.0*local.z)+.48*cos(26.0*local.x-18.0*local.z);
    float streak=pow(.5+.5*sin(6.0*R.x+3.0*R.z+5.0*R.y+2.5*ripple),3.0);
    float curved=pow(1.0-abs(dot(N,normalize(vec3(.001,1,.001)))),3.0);
    float edgeBand=exp(-22.0*abs(nv-.59));
    body*=.58+.20*curved-.34*edgeBand;
    body+=key*aqua*(internal*(.08+.6*base)*boundaryF);
    float pool=exp(-18.0*abs(local.y+.413+.023*ripple+.016*R.y));
    body+=key*vec3(.024,.94,1.0)*(base*(.19+.74*streak)*(.25+.75*bend)+
                                   pool*(.16+2.0*streak));
    body+=key*vec3(.32,1,1)*base*pow(streak,4.0)*bend*2.45;
    body+=key*aqua*(.034*optical+.10*rim+focus*(.15+1.38*streak)+edge*streak*.17);
    body=jellyAir(body,local,inner*min(path,cagePath),footprint);
    // Soft overhead strips model the broad highlights of a studio light rig.
    float strip=exp(-65.0*abs(R.y-.48-.18*R.x))*(.09+.91*smoothstep(-.6,.86,R.x))+
                .48*exp(-18.0*abs(R.z-.36))*smoothstep(.3,.82,R.y)+
                .78*exp(-65.0*abs(R.x+.55))*smoothstep(.0,.48,R.y);
    float glint=pow(clamp(dot(R,L),0.0,1.0),mix(550.0,36.0,roughness));
    vec3 sheen=env*max(environmentStrength,0.0)*(.023+.72*fresnel)*vec3(.37,.86,1.0)+
               key*strip*(.55+3.8*clearcoat)+power*(glint*3.2);
    return max(vec3(0),body*(1.0-.62*fresnel)+sheen);
}
#endif
vec3 EnvironmentSurface(Surface s,vec3 V,float ao)
{
    float nv=max(dot(s.N,V),0.0);vec3 F=s.f0+(max(vec3(1.0-s.r),s.f0)-s.f0)*pow(1.0-nv,5.0);
    vec3 diffuseRadiance=hasEnvironmentMap?texture(environmentIrradiance,s.N).rgb:EnvironmentColor(s.N.y);
    vec3 backRadiance=hasEnvironmentMap?texture(environmentIrradiance,-s.N).rgb:EnvironmentColor(-s.N.y);
    vec3 diffuse=(1.0-F)*(1.0-s.metal)*(1.0-s.trans)*(s.base*diffuseRadiance*(1.0-s.dt)+s.diffuseColor*backRadiance*s.dt)*max(ambientStrength,0.0);
#if !defined(BASIC_PBR)
    if(s.scatterWeight>0.0) {
        vec3 scattered=(1.0-F)*(1.0-s.metal)*multiscatterColor*
            (diffuseRadiance*0.65+backRadiance*0.35)*max(ambientStrength,0.0);
        diffuse=mix(diffuse,scattered,s.scatterWeight);
    }
#endif
    vec3 reflectionNormal=s.N;
    if(s.aniso>0.0){vec3 bent=SafeNormalize(cross(cross(s.B,V),s.B));float blend=pow(1.0-s.aniso*(1.0-s.r),4.0);reflectionNormal=SafeNormalize(mix(bent,s.N,blend));}
    vec3 R=reflect(-V,reflectionNormal);if(s.retro>0.0)R=SafeNormalize(mix(R,V,s.retro));vec3 reflected=hasEnvironmentMap?textureLod(environmentSpecular,R,s.r*environmentMaxLod).rgb:mix(EnvironmentColor(R.y),EnvironmentColor(0.0),s.r*s.r);
    vec3 f0=s.f0;if(s.film>0.0){float power=clamp(pow(1.0-nv,5.0),0.0,0.9999);vec3 film0=clamp((evalIridescence(1.0,iridescenceIor,nv,s.filmThickness,s.f0)-power)/max(1.0-power,0.0001),0.0,1.0);f0=mix(f0,film0,s.film);}
    vec2 brdf=hasEnvironmentMap?texture(environmentBrdf,vec2(nv,s.r)).rg:vec2(1.0-0.5*s.r,0.0);
    vec3 specular=ReflectionRadiance(reflected,max(environmentStrength,0.0))*(f0*brdf.x+vec3(s.specWeight)*brdf.y);
    vec3 tracedDiffuse=diffuse;if(RaySurfaceValid()){vec3 irradiance=hasEnvironmentMap?texture(environmentIrradiance,s.N).rgb:EnvironmentColor(s.N.y);tracedDiffuse=diffuse/max(irradiance,vec3(.00001))*RayLighting().rgb;}else tracedDiffuse*=max(environmentStrength,0.0);
    vec3 result=(tracedDiffuse+specular)*ao;
    result+=LocalIndirect(s.N,V,s.base,s.f0,s.metal,s.r,s.trans)*ao*(1.0-s.dt)*(1.0-s.scatterWeight);
    float sheenMax=max(max(s.sheen.r,s.sheen.g),s.sheen.b);
    if(sheenMax>0.0){float energy=texture(environmentCharlieLut,vec2(nv,s.sheenR)).b;vec3 sheenRadiance=hasEnvironmentMap?textureLod(environmentCharlie,reflect(-V,s.N),s.sheenR*charlieMaxLod).rgb:EnvironmentColor(s.N.y);result=result*max(1.0-sheenMax*energy,0.0)+sheenRadiance*s.sheen*energy*max(environmentStrength,0.0)*ao;}
    return result;
}
#if defined(PASS_REFLECTIONINPUTS)
vec2 ReflectionNormal(vec3 n){n/=abs(n.x)+abs(n.y)+abs(n.z);return n.z>=0.0?n.xy:(1.0-abs(n.yx))*mix(vec2(-1),vec2(1),greaterThanEqual(n.xy,vec2(0)));}
void StoreReflectionGeometry(vec3 n,vec3 position){
    float r=unlit?-1.0:clamp(roughness*(hasRoughnessTexture?texture(roughnessTexture,MapUV(3))[clamp(roughnessChannel,0,3)]:1.0),.04,1.0);
    reflectionGeometry=vec4(ReflectionNormal(SafeNormalize(mat3(reflectionViewMatrix)*n)),r,max(-(reflectionViewMatrix*vec4(position,1)).z,0.0));
}
#endif

void main()
{
    gl_FragDepth=gl_FragCoord.z;
#if defined(PASS_RAYINPUTS)
    #if !defined(PASS_AAINPUTS)
    if(raySceneRadius>0.0&&distance(i.worldPosition,cameraPosition)>raySceneRadius)discard;
    #endif
    rayPreviousWorld=rayPreviousPosition;
    rayPosition=vec4(i.worldPosition,max(raySurfaceToken,1.0));rayNormal=vec4(SafeNormalize(i.worldNormal),roughness);
#endif
    vec3 geometric=SafeNormalize(i.worldNormal);if(!gl_FrontFacing)geometric=-geometric;
    vec4 baseSample=hasBaseTexture?texture(baseTexture,MapUV(0)):vec4(1);
    float alpha=clamp(opacity*baseSample.a*i.vertexColor.a,0.0,1.0);if(alphaMode==1&&alpha<alphaCutoff)discard;
#if defined(PASS_SCATTERDEPTH)
    outputColor=vec4(0);return;
#endif
    TerrainSurfaceResult terrainSurface=EvaluateTerrainSurface(geometric,(i.uv-vec2(.5))*200.0,i.worldPosition,i.terrainSurfaceUV,normalize(cameraPosition-i.worldPosition),false);
    if(terrainSurface.visibility<.5)discard;
    vec3 surfacePosition=i.worldPosition;
    // Every raster pass uses PDO visibility, including ray-lighting preparation.
    // RayInputs retains geometric positions below so ray origins still match BVH hits.
    if(terrainSurface.rayDepth>0.0){
        vec3 candidate=i.worldPosition-normalize(cameraPosition-i.worldPosition)*terrainSurface.rayDepth;
        vec4 clip=terrainViewProjection*vec4(candidate,1);
        if(clip.w>0.0){
            float depth=clip.z/clip.w*.5+.5;
            if(depth>=gl_FragCoord.z&&depth<=1.0){
                gl_FragDepth=depth;
#if defined(PASS_RAYINPUTS) && !defined(PASS_AAINPUTS)
                // Preserve the motion-valid sign and previous position. The spare
                // magnitude carries PDO depth only for primary shadow queries.
                if(terrainPomShadows)rayPreviousWorld.w=(rayPreviousWorld.w>.5?1.0:-1.0)*(1.0+terrainSurface.rayDepth);
#endif
#if !defined(PASS_RAYINPUTS) || defined(PASS_AAINPUTS)
                surfacePosition=candidate;
#endif
            }
        }
    }
    shadingWorldPosition=surfacePosition;
    pomShadowPosition=surfacePosition;pomShadowRayDepth=terrainSurface.rayDepth;
    // Coarse terrain shadows are projected onto the same geometric receiver.
    // A recessed PDO receiver would otherwise sit behind its own coarse caster.
    rasterShadowReceiverPosition=TerrainShadowReceiver(i.worldPosition,surfacePosition,terrainSurface.coverage,terrainPomShadows);
#if defined(PASS_AODEPTH)
    outputColor=vec4(max(-(aoViewMatrix*vec4(surfacePosition,1)).z,0.0));return;
#endif
#if !defined(PASS_RAYINPUTS) && !defined(PASS_SCATTER) && !defined(PASS_SCATTERDEPTH) && !defined(PASS_GIINPUTS) && !defined(PASS_REFLECTIONINPUTS)
    if(hasRayReflections&&showProbeLodPatches){flareEmission=vec4(0);outputColor=vec4(ProbeLodPatchColor(i.worldPosition),1);return;}
#endif
#if defined(PASS_REFLECTIONINPUTS)
    if(alphaMode==2||(!unlit&&transmission>0.0))discard;
    StoreReflectionGeometry(geometric,surfacePosition);
#endif
#if defined(PASS_AAINPUTS)
    if(alpha<=.001)discard;
    vec3 previousPosition=rayPreviousPosition.xyz+(surfacePosition-i.worldPosition);
    vec4 previousClip=aaPreviousViewProjection*vec4(previousPosition,1);
    bool valid=rayPreviousPosition.w>.5&&previousClip.w>0.0&&alphaMode!=2&&transmission<=0.0&&!aaReactive;
    outputColor=vec4(previousClip.xy/max(previousClip.w,1e-6)*.5+.5,-(aaPreviousView*vec4(previousPosition,1)).z,valid?1.0:0.0);return;
#endif
    vec3 albedo=SrgbToLinear(clamp(materialColor*i.tint,0.0,1.0))*SrgbToLinear(baseSample.rgb)*i.vertexColor.rgb;
    if(terrainSurface.coverage>0.0)albedo=mix(albedo,terrainSurface.color*SrgbToLinear(clamp(materialColor*i.tint,0.0,1.0))*i.vertexColor.rgb,terrainSurface.coverage);
    if(jellyCount>0&&!unlit&&transmission<=.001)
        jellyFloorLight+=jellyFocus(i.worldPosition,geometric,albedo);
    if(hasCaustics&&!unlit&&transmission<=.001){float metal=clamp(metallic*(hasMetallicTexture?texture(metallicTexture,MapUV(2))[clamp(metallicChannel,0,3)]:1.0),0.0,1.0);causticResponse=albedo*(1.0-metal)/3.141592654;}
    vec3 emission=SrgbToLinear(clamp(emissiveColor,0.0,1.0))*max(emissiveStrength,0.0);if(hasEmissiveTexture)emission*=SrgbToLinear(texture(emissiveTexture,MapUV(5)).rgb);
#if !defined(PASS_RAYINPUTS)
#if !defined(PASS_RAYINPUTS) && !defined(PASS_SCATTER) && !defined(PASS_SCATTERDEPTH) && !defined(PASS_GIINPUTS) && !defined(PASS_REFLECTIONINPUTS)
    flareEmission=vec4(0,0,0,alphaMode==2?alpha:1.0);
#endif
#if !defined(PASS_GIINPUTS)
    if(unlit){outputColor=vec4(DisplayColor(albedo+emission),alphaMode==2?alpha:1.0);return;}
#endif
#endif
    vec3 N=hasNormalTexture?MapNormal(geometric,normalTexture,1,normalScale):geometric;
    if(terrainSurface.coverage>0.0)N=normalize(mix(N,terrainSurface.normal,terrainSurface.coverage));
#if defined(PASS_REFLECTIONINPUTS)
    StoreReflectionGeometry(N,surfacePosition);reflectionGeometry.z=clamp(mix(reflectionGeometry.z,terrainSurface.roughness,terrainSurface.coverage),.04,1.0);
#endif
#if defined(PASS_RAYINPUTS)
    rayNormal=vec4(N,clamp(mix(roughness*(hasRoughnessTexture?texture(roughnessTexture,MapUV(3))[clamp(roughnessChannel,0,3)]:1.0),terrainSurface.roughness,terrainSurface.coverage),0.04,1.0));
#endif
#if defined(PASS_RAYINPUTS)
    if(lightingModel==0){float exponent=dynamicBatch?i.surface.y:shininess;rayNormal.w=clamp(pow(2.0/(max(exponent,1.0)+2.0),.25),.04,1.0);}
    vec3 faceCross=cross(dFdx(i.worldPosition),dFdy(i.worldPosition));
    vec3 faceNormal=dot(faceCross,faceCross)>1e-30?faceCross*inversesqrt(dot(faceCross,faceCross)):geometric;if(dot(faceNormal,geometric)<0.0)faceNormal=-faceNormal;
    // Match PBR shading: the metallic factor alone does not describe textured materials.
    float rayMetallic=clamp(metallic*(hasMetallicTexture?texture(metallicTexture,MapUV(2))[clamp(metallicChannel,0,3)]:1.0),0.0,1.0);
    bool roughReusable=lightingModel!=0&&!unlit&&rayMetallic<=.05&&transmission<=0.0&&clearcoat<=0.0&&dot(sheenColor,sheenColor)<=0.0&&anisotropy<=0.0&&iridescence<=0.0&&diffuseTransmission<=0.0&&retroreflection<=0.0&&volumeScatter<=0.0;
    outputColor=vec4(faceNormal,1.0+(roughReusable?4.0:0.0)+(lightingModel!=0&&transmission>0.0?1.0:0.0)+(unlit?2.0:0.0)+16.0*rayCacheToken);return;
#endif
    vec3 L=SafeNormalize(-lightDirection),V=SafeNormalize(cameraPosition-i.worldPosition);float shadow=CalculateShadow(geometric,L);
#ifdef SPECIAL_TRANSPARENT_PASS
    if(diamondCount>0){
        outputColor=vec4(DisplayColor(diamondRadiance(geometric,V,L,albedo)+emission),1.0);
        return;
    }
    if(jellySurface){
        outputColor=vec4(DisplayColor(jellyRadiance(N,V,L,albedo,shadow)+emission),alphaMode==2?alpha:1.0);
        return;
    }
#endif
#if !defined(PASS_GIINPUTS) && !defined(PASS_RAYINPUTS) && !defined(PASS_REFLECTIONINPUTS) && !defined(PASS_SCATTER) && !defined(PASS_SCATTERDEPTH)
    if((gelCount+cutCount)>0&&!hasCaustics&&!unlit&&transmission<=.001)
        jellyFloorLight+=localFocus(i.worldPosition,geometric,albedo);
#endif
#if defined(PASS_GIINPUTS)
    if(alphaMode==2||transmission>0.0)discard;
    giGeometry=vec4(SafeNormalize(mat3(giViewMatrix)*N),max(-(giViewMatrix*vec4(surfacePosition,1)).z,0.0));
    vec3 source=emission;
    if(!unlit){
        float metal=clamp(metallic*(hasMetallicTexture?texture(metallicTexture,MapUV(2))[clamp(metallicChannel,0,3)]:1.0),0.0,1.0);
        vec3 diffuseWeight=albedo*.96*(1.0-metal)*(1.0-clamp(diffuseTransmission,0.0,1.0))/3.141592654;
        vec3 skyDiffuse=hasEnvironmentMap?texture(environmentIrradiance,N).rgb:EnvironmentColor(N.y);
        float sourceAo=hasAoTexture?mix(1.0,texture(aoTexture,MapUV(4)).r,clamp(aoStrength,0.0,1.0)):1.0;
        sourceAo*=mix(1.0,terrainSurface.ao,terrainSurface.coverage);
        source+=diffuseWeight*3.141592654*skyDiffuse*max(ambientStrength,0.0)*max(environmentStrength,0.0)*sourceAo;
        source+=diffuseWeight*max(dot(N,L),0.0)*(1.0-shadow)*max(lightColor,vec3(0));
        for(int index=0;index<min(punctualCount,16);++index){vec3 localL,radiance;GetPunctualLight(index,localL,radiance);source+=diffuseWeight*max(dot(N,localL),0.0)*radiance;}
    }
    // Includes first-bounce sky diffuse; excludes specular, exposure, fog and GI feedback.
    outputColor=vec4(clamp(source,vec3(0),vec3(64)),1);return;
#endif
    float ao=hasAoTexture?mix(1.0,texture(aoTexture,MapUV(4)).r,clamp(aoStrength,0.0,1.0)):1.0;
    ao*=mix(1.0,terrainSurface.ao,terrainSurface.coverage);
    if(hasSceneAo&&alphaMode!=2&&transmission<=0.0)ao*=texture(sceneAoImage,gl_FragCoord.xy/sceneAoViewport).r;
#if defined(CLASSIC_LIGHTING)
    {
#else
    if(lightingModel==0) {
#endif
        float exponent=dynamicBatch?i.surface.y:shininess;
        float strength=dynamicBatch?i.surface.x:specularStrength;
        vec3 illumination=max(lightColor,vec3(0));
        vec3 ambient=(max(ambientStrength,0.0)*albedo*illumination+EnvironmentLight(N,V,albedo,vec3(0.04),0.0,0.5))*ao;
        if(RaySurfaceValid())ambient=(max(ambientStrength,0.0)*albedo*RayLighting().rgb+max(strength,0.0)*texture(rayReflectionImage,vec3(gl_FragCoord.xy/rayViewport,3)).rgb)*ao;
        vec3 color=ambient+(1.0-shadow)*BlinnPhongLight(N,V,L,albedo,exponent,strength)*illumination+emission;
#if !defined(BASIC_PBR) || defined(PASS_LITBASICPUNCTUAL) || defined(PASS_LITCLASSICPUNCTUAL)
        color+=PunctualBlinnPhongLighting(N,V,albedo,exponent,strength);
#endif
        outputColor=vec4(DisplayColor(color),alphaMode==2?alpha:1.0);
        return;
    }
#if !defined(CLASSIC_LIGHTING)
#if defined(BASIC_PBR)
    float metal=clamp(metallic*(hasMetallicTexture?texture(metallicTexture,MapUV(2))[clamp(metallicChannel,0,3)]:1.0),0.0,1.0);
    float r=clamp(mix(roughness*(hasRoughnessTexture?texture(roughnessTexture,MapUV(3))[clamp(roughnessChannel,0,3)]:1.0),terrainSurface.roughness,terrainSurface.coverage),0.04,1.0);
    vec3 f0=mix(vec3(0.04),albedo,metal);
    vec3 color=EnvironmentLight(N,V,albedo,f0,metal,r)*ao;
    Surface s;s.base=albedo;s.N=N;s.C=N;s.T=vec3(1,0,0);s.B=vec3(0,1,0);s.f0=f0;s.sheen=vec3(0);s.diffuseColor=vec3(1);
    s.metal=metal;s.r=r;s.coat=0.0;s.coatR=0.1;s.sheenR=0.5;s.aniso=0.0;s.film=0.0;s.filmThickness=0.0;s.trans=0.0;s.dt=0.0;s.retro=0.0;s.specWeight=1.0;s.scatterWeight=0.0;s.scatterOpticalDepth=0.0;
    CausticReceiver(s,V,L);color+=(1.0-shadow)*EvaluatePunctual(s,V,L)*max(lightColor,vec3(0));
#if defined(PASS_LITBASICPUNCTUAL)
    color+=PunctualLighting(s,V);
#endif
    outputColor=vec4(DisplayColor(color+emission),alphaMode==2?alpha:1.0);
#else
    Surface s;s.base=albedo;s.N=N;s.C=hasMap[8]?MapNormal(geometric,clearcoatNormalTexture,8,clearcoatNormalScale):geometric;
    s.metal=clamp(metallic*(hasMetallicTexture?texture(metallicTexture,MapUV(2))[clamp(metallicChannel,0,3)]:1.0),0.0,1.0);
    s.r=clamp(mix(roughness*(hasRoughnessTexture?texture(roughnessTexture,MapUV(3))[clamp(roughnessChannel,0,3)]:1.0),terrainSurface.roughness,terrainSurface.coverage),0.04,1.0);
    float specFactor=specularFactor*(hasMap[11]?texture(specularTexture,MapUV(11)).a:1.0);vec3 specColor=specularColor*(hasMap[12]?SrgbToLinear(texture(specularColorTexture,MapUV(12)).rgb):vec3(1));float dielectricF0=sq((max(ior,1.0)-1.0)/(max(ior,1.0)+1.0));s.f0=mix(min(vec3(dielectricF0)*specColor,vec3(1))*specFactor,albedo,s.metal);s.specWeight=mix(specFactor,1.0,s.metal);
    s.coat=clamp(clearcoat*(hasMap[6]?texture(clearcoatTexture,MapUV(6)).r:1.0),0.0,1.0);s.coatR=clamp(clearcoatRoughness*(hasMap[7]?texture(clearcoatRoughnessTexture,MapUV(7)).g:1.0),0.04,1.0);
    s.sheen=sheenColor*(hasMap[9]?SrgbToLinear(texture(sheenColorTexture,MapUV(9)).rgb):vec3(1));s.sheenR=clamp(sheenRoughness*(hasMap[10]?texture(sheenRoughnessTexture,MapUV(10)).a:1.0),0.04,1.0);
    vec3 anisoMap=hasMap[13]?texture(anisotropyTexture,MapUV(13)).rgb:vec3(1,0.5,1);s.aniso=clamp(anisotropy*anisoMap.b,0.0,1.0);vec2 anisoDirection=anisoMap.rg*2.0-1.0;anisoDirection=dot(anisoDirection,anisoDirection)>0.000001?normalize(anisoDirection):vec2(1,0);float c=cos(anisotropyRotation),sn=sin(anisotropyRotation);anisoDirection=mat2(c,sn,-sn,c)*anisoDirection;mat3 frame=TangentFrame(N,hasMap[13]?MapUV(13):i.uv);s.T=SafeNormalize(frame[0]*anisoDirection.x+frame[1]*anisoDirection.y);s.B=SafeNormalize(cross(N,s.T));
    s.film=clamp(iridescence*(hasMap[14]?texture(iridescenceTexture,MapUV(14)).r:1.0),0.0,1.0);s.filmThickness=hasMap[15]?mix(iridescenceThicknessMin,iridescenceThicknessMax,texture(iridescenceThicknessTexture,MapUV(15)).g):iridescenceThicknessMax;
    s.trans=clamp(transmission*(hasMap[16]?texture(transmissionTexture,MapUV(16)).r:1.0),0.0,1.0);s.dt=clamp(diffuseTransmission*(hasMap[18]?texture(diffuseTransmissionTexture,MapUV(18)).a:1.0),0.0,1.0);s.diffuseColor=diffuseTransmissionColor*(hasMap[19]?SrgbToLinear(texture(diffuseTransmissionColorTexture,MapUV(19)).rgb):vec3(1));s.retro=clamp(retroreflection*(hasMap[20]?texture(retroreflectionTexture,MapUV(20)).r:1.0),0.0,1.0);
    s.scatterWeight=0.0;s.scatterOpticalDepth=0.0;
    float chord=0.0;
    float backVisibility=1.0-shadow;
    if(volumeScatter>0.0) {
        float distance=thickness*(hasMap[17]?texture(thicknessTexture,MapUV(17)).g:1.0)*max(thicknessScale,0.0);
        if(hasScatterDepth) {
            vec2 pixel=gl_FragCoord.xy/scatterViewport;float backDepth=texture(scatterBackDepth,pixel).r;
            if(backDepth>gl_FragCoord.z+0.000001&&backDepth<0.999999) {
                vec4 backWorld=scatterInverseVP*vec4(pixel*2.0-1.0,backDepth*2.0-1.0,1.0);
                if(abs(backWorld.w)>0.000001) {
                    vec3 backPosition=backWorld.xyz/backWorld.w;
                    float geometricThickness=length(backPosition-i.worldPosition);
                    if(s.trans>0.0){
                        chord=geometricThickness;
                        distance=chord*(hasMap[17]?textureLod(thicknessTexture,MapUV(17),0.0).g:1.0);
                    }else distance*=clamp(geometricThickness/max(scatterExtent,0.001),0.001,1.0);
                    backVisibility=1.0-BackShadow(backPosition);
                }
            }
        }
        float opticalDepth=distance/(attenuationDistance>0.0?attenuationDistance:1.0);
        s.scatterOpticalDepth=clamp(opticalDepth,0.0,80.0);
        s.scatterWeight=distance>0.0?clamp(volumeScatter,0.0,1.0):0.0;
        // Only the scattered fraction leaves the direct transmission lobe.
        if(s.trans>0.0)s.scatterWeight*=1.0-exp(-0.18*s.scatterOpticalDepth);
    }
#if defined(PASS_SCATTER)
    if(s.scatterWeight<=0.0||s.metal>=1.0)discard;
    float nv=max(dot(N,V),0.0);vec3 F=s.f0+(max(vec3(1.0-s.r),s.f0)-s.f0)*pow(1.0-nv,5.0);
    vec3 frontRadiance=hasEnvironmentMap?texture(environmentIrradiance,N).rgb:EnvironmentColor(N.y);
    vec3 backRadiance=hasEnvironmentMap?texture(environmentIrradiance,-N).rgb:EnvironmentColor(-N.y);
    vec3 scattered=(1.0-F)*(1.0-s.metal)*multiscatterColor*(frontRadiance*0.65+backRadiance*0.35)*max(ambientStrength,0.0)*max(environmentStrength,0.0)*ao;
    scattered+=((1.0-shadow)*ScatterLight(s,V,L)+(backVisibility-(1.0-shadow))*ScatterBackLight(s,V,L))*max(lightColor,vec3(0));
    for(int index=0;index<min(punctualCount,16);++index){vec3 l,radiance;GetPunctualLight(index,l,radiance);scattered+=ScatterLight(s,V,l)*radiance;}
    scattered*=FogAtSurface().a*s.scatterWeight*(1.0-s.coat*F_Schlick(0.04,nv));
    outputColor=vec4(max(scattered,vec3(0)),max(attenuationDistance>0?attenuationDistance:0.1,0.001)*max(thicknessScale,0.001));return;
#endif
    CausticReceiver(s,V,L);vec3 color=EnvironmentSurface(s,V,ao)+(1.0-shadow)*EvaluatePunctual(s,V,L)*max(lightColor,vec3(0));
    color+=PunctualLighting(s,V);
    if(s.scatterWeight>0.0)color+=(backVisibility-(1.0-shadow))*ScatterBackLight(s,V,L)*max(lightColor,vec3(0))*s.scatterWeight*(1.0-s.coat*F_Schlick(0.04,max(dot(s.C,V),0.0)));
    if(s.trans>0.0){
        float volumeThickness=thickness*(hasMap[17]?texture(thicknessTexture,MapUV(17)).g:1.0)*thicknessScale;
        vec3 refracted=refract(-V,N,1.0/max(ior,1.0));
        float path=chord>0.0?chord:volumeThickness/max(abs(dot(refracted,N)),0.1);
        vec3 transmitted;
        bool traced=RaySurfaceValid()&&texture(rayReflectionImage,vec3(gl_FragCoord.xy/rayViewport,5)).a>.5;
        if(dispersion>0.0){
            vec3 red=TransmissionSample(N,V,s.r,SpectralIor(ior,dispersion,0),path);
            vec3 green=TransmissionSample(N,V,s.r,SpectralIor(ior,dispersion,1),path);
            vec3 blue=TransmissionSample(N,V,s.r,SpectralIor(ior,dispersion,2),path);
            transmitted=vec3(red.r,green.g,blue.b);
        }else if(traced||chord<=0.0||!hasSceneColor||
                 !ShellTransmission(V,refracted,max(ior,1.0),s.r,chord,transmitted,path)){
            transmitted=TransmissionSample(N,V,s.r,ior,path);
        }
        vec3 weight=(1.0-Fresnel(s,max(dot(N,V),0.0)))*(1.0-s.metal)*s.trans*(1.0-s.scatterWeight);
        float coatF=F_Schlick(0.04,max(dot(s.C,V),0.0));
        color+=(traced?transmitted:Absorption(transmitted,path))*albedo*weight*(1.0-s.coat*coatF);
    }
    color+=emission*(1.0-s.coat*F_Schlick(0.04,max(dot(s.C,V),0.0)));
    // The clearcoat contribution to IBL is layered over the base and transmission.
    if(s.coat>0.0){float F=F_Schlick(0.04,max(dot(s.C,V),0.0));vec3 baseEnvironment=EnvironmentSurface(s,V,ao);color-=baseEnvironment*s.coat*F;color+=ClearcoatEnvironment(s.C,V,s.coatR)*s.coat*ao;}
    outputColor=vec4(DisplayColor(max(color,vec3(0))),alphaMode==2?alpha:1.0);
#endif
#endif
}


#endif
#endif

#endif // PASS_PROBEDEBUG
