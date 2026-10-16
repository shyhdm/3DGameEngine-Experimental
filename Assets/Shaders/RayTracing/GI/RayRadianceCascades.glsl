int rcLevels(){return clamp(int(sun.w),1,7);}
int rcGather(){return clamp(int(previousEye.w),0,rcLevels()-1);}
// Logical hash slots are cheap and independent of the viewport. Only occupied
// slots receive physical directional/SH storage from the bounded world pool.
int rcCapacityBase(){return 524288;}
int rcPoolCount(int level){return cascadePools[level/4][level%4];}
layout(std430,set=0,binding=10) buffer CascadeRadiance {vec4 rcRadiance[];};
vec4 rcLoad(int offset,int index){return rcRadiance[offset+index];}
void rcStore(int offset,int index,vec4 value){rcRadiance[offset+index]=value;}
int rcCount(int level){return max(rcCapacityBase()>>(2*level),8);}
int rcSide(int level){return 8<<level;}
int rcEntries(int level){int side=rcSide(level);return rcPoolCount(level)*side*side;}
int rcBase(){return eye.w>0.0?15:13;}
int rcOffset(int level){int offset=0;for(int i=0;i<level;++i)offset+=rcEntries(i);return offset;}
int rcReservedCount(){int n=0;for(int i=0;i<rcLevels();++i)n+=rcCount(i);return n;}
int rcSHLayers(){int n=0;for(int i=0;i<rcLevels();++i)n+=rcPoolCount(i);return n*9;}
ivec3 rcAddress(int layer,int index){return ivec3(index%dimensions.x,(index/dimensions.x)%dimensions.y,layer+index/(dimensions.x*dimensions.y));}
vec3 rcLow(){return dataFloat(93).xyz;}
vec3 rcExtent(){return dataFloat(94).xyz;}
int rcMetaIndex(int probe,int level){for(int i=0;i<level;++i)probe+=rcCount(i);return probe;}
int rcKeyLayer(){return rcBase();}
int rcMetaLayer(){return rcKeyLayer()+(rcReservedCount()+dimensions.x*dimensions.y-1)/(dimensions.x*dimensions.y);}
vec4 rcMeta(int probe,int level){return imageLoad(surfaces,rcAddress(rcMetaLayer(),rcMetaIndex(probe,level)));}
layout(std430,set=0,binding=7) buffer SparseProbeRequests {uint sparseWords[];};
int rcStateOffset(){int n=0;for(int level=0;level<7;++level)n+=rcCount(level);return n;}
int rcStatsOffset(){return 2*rcStateOffset();}
int rcPoolMapOffset(){return rcStatsOffset()+80+13*rcStateOffset();}
int rcPoolCounterOffset(){return rcPoolMapOffset()+rcStateOffset();}
int rcPhysical(int probe,int level){return int(sparseWords[rcPoolMapOffset()+rcMetaIndex(probe,level)]);}
int rcPhysicalSH(int probe,int level){int n=rcPhysical(probe,level);for(int i=0;i<level;++i)n+=rcPoolCount(i);return n*9;}

// Prepare runs once per logical slot after request-set closure. A failed
// reservation never publishes a mapping; reconstruction uses tracing fallback.
bool rcAllocate(int probe,int level){
    int slot=rcPoolMapOffset()+rcMetaIndex(probe,level);
    if(sparseWords[slot]!=0xffffffffu)return true;
    uint physical=atomicAdd(sparseWords[rcPoolCounterOffset()+level],1u);
    atomicMax(sparseWords[rcStatsOffset()+72+level],physical+1u);
    if(physical>=uint(rcPoolCount(level)))return false;
    sparseWords[slot]=physical;return true;
}

// Queue header after the existing statistics: counts [16..22], indirect
// trace/integrate arguments [24..65], reconstruction counters [68..71].
int rcWorkCount(int level){return int(sparseWords[rcStatsOffset()+16+level]);}
int rcWorkOffset(int level){return rcStatsOffset()+80+rcMetaIndex(0,level);}
int rcWorkProbe(int item,int level){return int(sparseWords[rcWorkOffset(level)+item]);}
#if defined(PASS_PROBECASCADETRACE) || defined(PASS_PROBECASCADEBOUNCETRACE) || defined(PASS_PROBECASCADEMERGEFAR) || defined(PASS_PROBECASCADEMERGENEAR) || defined(PASS_PROBECASCADEINTEGRATE) || defined(PASS_PROBECASCADEBOUNCEINTEGRATE)
#define RC_COMPACT_DISPATCH 1
layout(push_constant) uniform CascadeDispatch {int dispatchLevel;};
#endif
bool rcComplete(int probe,int level){return sparseWords[rcStateOffset()+rcMetaIndex(probe,level)]!=0u;}

// Dependency envelopes contain the ray segments actually queried, clipped at
// their first accepted hit, plus all reused donors. Ordered floats permit
// atomic min/max for negative as well as positive world coordinates.
uint rcOrdered(float value){uint bits=floatBitsToUint(value);return (bits&0x80000000u)!=0u?~bits:bits^0x80000000u;}
float rcUnordered(uint value){return uintBitsToFloat((value&0x80000000u)!=0u?value^0x80000000u:~value);}
int rcDependencyOffset(int probe,int level){return rcStatsOffset()+80+rcStateOffset()+rcMetaIndex(probe,level)*6;}
vec3 rcDependencyLow(int probe,int level){int offset=rcDependencyOffset(probe,level);return vec3(rcUnordered(sparseWords[offset]),rcUnordered(sparseWords[offset+1]),rcUnordered(sparseWords[offset+2]));}
vec3 rcDependencyHigh(int probe,int level){int offset=rcDependencyOffset(probe,level)+3;return vec3(rcUnordered(sparseWords[offset]),rcUnordered(sparseWords[offset+1]),rcUnordered(sparseWords[offset+2]));}
void rcIncludeDependencies(int probe,int level){
    if(rcRecordingDependencies){rcTraceLow=min(rcTraceLow,rcDependencyLow(probe,level));rcTraceHigh=max(rcTraceHigh,rcDependencyHigh(probe,level));}
}
// Freeze first-bounce dependencies before parallel second-bounce sampling.
// Readers must not race atomic expansion of their donors' final envelopes.
void rcFreezeDependencies(int probe,int level){int offset=rcDependencyOffset(probe,level);for(int i=0;i<6;++i)sparseWords[offset+6*rcStateOffset()+i]=sparseWords[offset+i];}
void rcIncludeIrradianceDependencies(int probe,int level){
    if(rcRecordingDependencies){
        int offset=rcDependencyOffset(probe,level)+6*rcStateOffset();
        vec3 low=vec3(rcUnordered(sparseWords[offset]),rcUnordered(sparseWords[offset+1]),rcUnordered(sparseWords[offset+2]));
        vec3 high=vec3(rcUnordered(sparseWords[offset+3]),rcUnordered(sparseWords[offset+4]),rcUnordered(sparseWords[offset+5]));
        rcTraceLow=min(rcTraceLow,low);rcTraceHigh=max(rcTraceHigh,high);
    }
}
void rcStartRecording(vec3 origin){rcRecordingDependencies=true;rcTraceLow=origin;rcTraceHigh=origin;}
void rcResetDependencies(int probe,int level,vec3 origin){int offset=rcDependencyOffset(probe,level);for(int axis=0;axis<3;++axis){sparseWords[offset+axis]=rcOrdered(origin[axis]);sparseWords[offset+axis+3]=rcOrdered(origin[axis]);}}
void rcSaveDependencies(int probe,int level,vec3 low,vec3 high){int offset=rcDependencyOffset(probe,level);for(int axis=0;axis<3;++axis){atomicMin(sparseWords[offset+axis],rcOrdered(low[axis]));atomicMax(sparseWords[offset+axis+3],rcOrdered(high[axis]));}}
bool rcDependenciesDirty(int probe,int level){
    vec3 low=rcDependencyLow(probe,level),high=rcDependencyHigh(probe,level);
    for(int i=0;i<clamp(int(dataFloat(70).x),0,12);++i){
        vec3 changedLow=dataFloat(71+i*2).xyz,changedHigh=dataFloat(72+i*2).xyz;
        if(all(lessThanEqual(low,changedHigh))&&all(greaterThanEqual(high,changedLow)))return true;
    }
    return false;
}
int rcBounceOffset(){return rcOffset(rcLevels())+2*rcSHLayers();}
int rcTraceOffset(int level){
#if defined(PASS_PROBECASCADEBOUNCETRACE) || defined(PASS_PROBECASCADEBOUNCEINTEGRATE)
    return rcBounceOffset();
#else
    return rcOffset(level);
#endif
}
#if defined(PASS_PROBECASCADETRACE) || defined(PASS_PROBECASCADEBOUNCETRACE) || defined(PASS_PROBECASCADEMERGEFAR) || defined(PASS_PROBECASCADEMERGENEAR)
shared vec3 rcGroupLow[64],rcGroupHigh[64];
void rcSaveGroupDependencies(int probe,int level){
    int lane=int(gl_LocalInvocationIndex);rcGroupLow[lane]=rcTraceLow;rcGroupHigh[lane]=rcTraceHigh;barrier();
    for(int stride=32;stride>0;stride>>=1){if(lane<stride){rcGroupLow[lane]=min(rcGroupLow[lane],rcGroupLow[lane+stride]);rcGroupHigh[lane]=max(rcGroupHigh[lane],rcGroupHigh[lane+stride]);}barrier();}
    if(lane==0)rcSaveDependencies(probe,level,rcGroupLow[0],rcGroupHigh[0]);
}
#endif

float rcFineBase(){return max(max(max(rcExtent().x,rcExtent().y),rcExtent().z)/4096.0,.0001);}
float rcDesiredLod(vec3 position){
    if(dataFloat(93).w<=0.0)return 8.0;
    // Spherical shells around the camera. Use the receiving position so that
    // rotating the camera cannot change a stationary surface's spatial LOD.
    float distanceToCamera=max(length(position-eye.xyz),.001);
    return clamp(log2(dataFloat(94).w*distanceToCamera/(dataFloat(93).w*rcFineBase())),3.0,20.0);
}
int rcFineLod(vec3 position){return int(floor(rcDesiredLod(position)));}
float rcFineStep(int lod){return rcFineBase()*exp2(float(lod));}
uint rcHash(ivec3 c,int lod){uint h=uint(c.x)*73856093u^uint(c.y)*19349663u^uint(c.z)*83492791u^uint(lod)*2654435761u;h^=h>>16;h*=2246822519u;return h^(h>>13);}
uint rcPackedKey(ivec3 cell,int lod){return uint(cell.x)|(uint(cell.y)<<9)|(uint(cell.z)<<18)|(uint(lod)<<27);}
bool rcKeyInBounds(ivec3 cell){return all(greaterThanEqual(cell,ivec3(0)))&&all(lessThan(cell,ivec3(512)));}
ivec3 rcKeyCell(uint key){return ivec3(key&511u,(key>>9)&511u,(key>>18)&511u);}
// Open addressing uses free slots across the table, instead of dropping a
// request merely because its original eight-slot bucket is full.
int rcFind(ivec3 cell,int lod,int level){
    if(!rcKeyInBounds(cell))return -1;
    uint key=rcPackedKey(cell,lod),mask=uint(rcCount(level)-1),start=rcHash(cell,lod)&mask;
    int offset=rcMetaIndex(0,level),limit=min(rcCount(level),1024);
    RAY_LOOP for(int i=0;i<limit;++i){int slot=int((start+uint(i))&mask);uint stored=sparseWords[offset+slot];if(stored==key)return slot;if(stored==0xffffffffu)return -1;}
    return -1;
}
void rcRequest(ivec3 cell,int lod,int level){
    if(!rcKeyInBounds(cell)||lod>26)return;
    uint key=rcPackedKey(cell,lod),mask=uint(rcCount(level)-1),start=rcHash(cell,lod)&mask;
    int offset=rcMetaIndex(0,level),limit=min(rcCount(level),1024);
    RAY_LOOP for(int i=0;i<limit;++i){int slot=int((start+uint(i))&mask);uint old=atomicCompSwap(sparseWords[offset+slot],0xffffffffu,key);if(old==key||old==0xffffffffu)return;}
    atomicAdd(sparseWords[rcStatsOffset()+2+level],1u);
}
uint rcSeed(int probe,int direction,int level){return sparseWords[rcMetaIndex(probe,level)]^uint(direction)*9781u^uint(level)*0x735a2d97u;}
void rcRequestNeighbours(vec3 position,int lod,int level){
    ivec3 cell=ivec3(floor((position-rcLow())/rcFineStep(lod)-.5));
    RAY_LOOP for(int z=0;z<2;++z)for(int y=0;y<2;++y)for(int x=0;x<2;++x)rcRequest(cell+ivec3(x,y,z),lod,level);
}
int rcProbeLod(vec4 meta){return int(meta.w)/512;}
vec3 rcDirection(int direction,int level){int side=rcSide(level);float z=1.0-2.0*(float(direction/side)+.5)/float(side),phi=2.0*M_PI*(float(direction%side)+.5)/float(side);float r=sqrt(max(1.0-z*z,0.0));return vec3(r*cos(phi),z,r*sin(phi));}
float rcBegin(int level,int lod){return level==0?0.0:rcFineStep(lod)*.8660254*clamp(dataFloat(70).z,.05,4.0);}
float rcEnd(int level,int lod){return level==rcLevels()-1?10000.0:rcFineStep(lod)*1.7320508*clamp(dataFloat(70).z,.05,4.0);}
float rcBasis(int i,vec3 d){
    if(i==0)return .282094792;
    if(i==1)return .488602512*d.y;
    if(i==2)return .488602512*d.z;
    if(i==3)return .488602512*d.x;
    if(i==4)return 1.092548431*d.x*d.y;
    if(i==5)return 1.092548431*d.y*d.z;
    if(i==6)return .315391565*(3.0*d.z*d.z-1.0);
    if(i==7)return 1.092548431*d.x*d.z;
    return .546274215*(d.x*d.x-d.y*d.y);
}
bool rcVisible(vec3 origin,vec3 target){vec3 delta=target-origin;float distance=length(delta);if(distance<.0005)return true;Hit hit;return !trace(origin,delta/distance,max(distance-.0003,.0001),hit);}
vec3 rcIrradiance(vec3 position,vec3 normal,bool first,out float support){
    int cascade=rcGather();float desired=rcDesiredLod(position);int lod=int(floor(desired))+cascade;
    vec3 origin=position+normal*max(.0004,length(position)*.000008);
    int layer=rcOffset(rcLevels())+(first?0:rcSHLayers());vec3 accumulated=vec3(0);float coverage=0.0;
    // Blend adjacent desired resolutions, using only visible, allocated donors.
    RAY_LOOP for(int choice=0;choice<2;++choice){int resolution=lod+choice;float step=rcFineStep(resolution);
        vec3 coordinate=(position-rcLow())/step-.5,blend=fract(coordinate);ivec3 cell=ivec3(floor(coordinate));
        vec3 sum=vec3(0);float available=0.0;
        RAY_LOOP for(int z=0;z<2;++z)for(int y=0;y<2;++y)for(int x=0;x<2;++x){
            int probe=rcFind(cell+ivec3(x,y,z),resolution,cascade);if(probe<0)continue;
            vec4 meta=rcMeta(probe,cascade);if(meta.w<256.0||dot(meta.xyz-origin,normal)<=0.0)continue;
            float weight=(x==0?1.0-blend.x:blend.x)*(y==0?1.0-blend.y:blend.y)*(z==0?1.0-blend.z:blend.z);
            if(weight<.0001||!rcVisible(origin,meta.xyz))continue;
            rcIncludeIrradianceDependencies(probe,cascade);
            vec3 value=vec3(0);
            for(int k=0;k<9;++k)value+=rcLoad(layer,rcPhysicalSH(probe,cascade)+k).rgb*rcBasis(k,normal)*(k==0?1.0:k<4?2.0/3.0:.25);
            sum+=max(value,vec3(0))*weight;available+=weight;
        }
        float requested=choice==0?1.0-fract(desired):fract(desired);
        // If a resolution is absent, retain the supported other resolution.
        float weight=max(requested,.001)*smoothstep(.0001,.05,available);
        accumulated+=sum/max(available,.0001)*weight;coverage+=weight;
    }
    support=coverage;return coverage>.0001?accumulated/coverage:vec3(0);
}
vec3 rcShade(RaySurface surface,vec3 ray){
#if defined(PASS_PROBECASCADEBOUNCETRACE)
    Surface s=surface.s;if(surface.unlit||s.metal>=1.0||s.trans>=1.0)return vec3(0);
    float support;vec3 irradiance=rcIrradiance(surface.position,surface.geometric,true,support);
    vec3 F=Fresnel(s,max(dot(s.N,-ray),0.0));return (1.0-F)*(1.0-s.metal)*(1.0-s.trans)*(1.0-s.dt)*s.base*surface.ao*irradiance;
#else
    return shadeSurface(surface,ray,false);
#endif
}
vec4 rcInterval(vec3 origin,vec3 direction,float start,float end){
    // A blocked prefix makes this interval unusable at a different probe origin.
    // Keep it distinct from a valid interval that hit an opaque black surface.
    Hit hit;if(start>0.0&&trace(origin,direction,start,hit))return vec4(0,0,0,-1);
    origin+=direction*start;
    if(trace(origin,direction,end-start,hit)){
        RaySurface surface=loadSurface(hit,origin,direction,.0001);
        if(!surface.front&&!surface.doubleSided)return vec4(0);
        vec3 radiance=rcShade(surface,direction);
#if !defined(PASS_PROBECASCADEBOUNCETRACE)
        if(neeEmitterPdf(hit,origin,surface.position,direction)>0.0)radiance-=surface.emission;
#endif
        return vec4(max(radiance,vec3(0)),0);
    }
#if defined(PASS_PROBECASCADEBOUNCETRACE)
    return vec4(0);
#else
    return end>=10000.0?vec4(environmentRadiance(direction,0.0),0):vec4(0,0,0,1);
#endif
}
vec4 rcParent(int probe,int direction,int level){
    int parent=level+1,side=rcSide(level),parentSide=rcSide(parent);vec4 meta=rcMeta(probe,level);
    int parentLod=rcProbeLod(meta)+1;vec3 coordinate=(meta.xyz-rcLow())/rcFineStep(parentLod)-.5;ivec3 cell=ivec3(floor(coordinate));vec3 blend=fract(coordinate);vec4 sum=vec4(0);float total=0,geometrySupport=0;int mask=int(meta.w)-256;
    RAY_LOOP for(int z=0;z<2;++z)for(int y=0;y<2;++y)for(int x=0;x<2;++x){
        int bit=(z*2+y)*2+x;if((mask&(1<<bit))==0)continue;
        ivec3 c=cell+ivec3(x,y,z);int donor=rcFind(c,parentLod,parent);if(donor<0||rcMeta(donor,parent).w<256.0)continue;
        float weight=(x==0?1.0-blend.x:blend.x)*(y==0?1.0-blend.y:blend.y)*(z==0?1.0-blend.z:blend.z);vec4 angular=vec4(0);
        geometrySupport+=weight;float angularSupport=0.0;
        RAY_LOOP for(int dy=0;dy<2;++dy)for(int dx=0;dx<2;++dx){int child=(direction/side*2+dy)*parentSide+direction%side*2+dx;vec4 interval=rcLoad(rcOffset(parent),rcPhysical(donor,parent)*parentSide*parentSide+child);float valid=step(0.0,interval.a);angular+=interval*(valid*.25);angularSupport+=valid*.25;}
        // Normalize once across all valid angular and spatial weights; a donor
        // with only one valid direction must weigh less than a complete donor.
        if(angularSupport>0.0&&weight>0.0)rcIncludeDependencies(donor,parent);
        sum+=angular*weight;total+=weight*angularSupport;
    }
    // All visible donor intervals blocked their own prefixes: keep the
    // conservative zero instead of launching a full far trace per fine probe.
    if(total<.0001&&geometrySupport>.0001)return vec4(0);
    if(total<.0001)return rcInterval(meta.xyz,rcDirection(direction,level),rcEnd(level,rcProbeLod(meta)),10000.0);
    return sum/total;
}
vec3 rcFallback(ivec2 pixel,int bounces,out float hitDistance){
    hitDistance=0.0;
    vec3 position=inputAt(pixel,0).xyz,normal=SafeNormalize(inputAt(pixel,2).xyz);float epsilon=max(.0002,length(position)*.000004);vec3 origin=position+normal*epsilon,ray=SafeNormalize(position-eye.xyz);Hit primary;vec3 start=position-ray*max(.001,length(position)*.00001);
    if(!trace(start,ray,primary))return vec3(0);RaySurface surface=loadSurface(primary,start,ray,.0001);if(distance(surface.position,position)>max(length(position)*.0001,.003))return vec3(0);
    surface.s.N=SafeNormalize(inputAt(pixel,1).xyz);surface.s.r=inputAt(pixel,1).w;mat3 frame=basis(surface.s.N);surface.s.T=frame[0];surface.s.B=frame[1];
    randomState=uint(pixel.x)+uint(pixel.y)*uint(dimensions.x)+uint(frameNumber())*9781u+0x735a2d97u;vec4 selected;
    vec3 value=sampledIndirectBudget(surface.s,normal,position,origin,.0001,int(dataFloat(95).w),bounces,selected);hitDistance=selected.w;return value;
}
int rcEmitterSH(vec3 origin,inout vec3 coefficients[9]){
    int offset=int(textureAt(1).z),count=int(textureAt(1).w);if(count<=0)return 0;
    bool exhaustive=count<=16;int samples=exhaustive?count:64,points=exhaustive?4:1;
    for(int i=0;i<samples;++i){
        int selected=i;float weight=1.0;
        if(!exhaustive){
            float sumWeight=0.0,selectedWeight=0.0;
            for(int candidate=0;candidate<2;++candidate){
                int entry=neeCdfIndex(offset,count,fract(.5+float(i+candidate*64)*.61803398875),true);vec4 proposal=dataFloat(offset+entry);
                Hit candidateHit;candidateHit.instanceIndex=int(proposal.y);candidateHit.triangleIndex=int(proposal.x);candidateHit.t=0.0;
                vec3 ca,cb,cc;neeTriangle(candidateHit,ca,cb,cc);vec3 crossArea=cross(cb-ca,cc-ca);float area=.5*length(crossArea);int cm=materialIndex(candidateHit);
                float candidateWeight=0.0;
                if(area>1e-12&&(dataFloat(cm+8).w>=.5||dot(crossArea,origin-(ca+cb+cc)/3.0)>0.0)){
                    vec3 delta=origin-(ca+cb+cc)/3.0;float distanceSquared=max(dot(delta,delta),area*.25);
                    candidateWeight=abs(dot(crossArea,delta))/(2.0*area*distanceSquared*sqrt(distanceSquared));
                }
                sumWeight+=candidateWeight;
                float pick=fract(.5+float(i)*.41421356237);
                if(candidateWeight>0.0&&(selectedWeight==0.0||pick*sumWeight<candidateWeight)){selected=entry;selectedWeight=candidateWeight;}
            }
            if(selectedWeight<=0.0)continue;
            vec4 proposal=dataFloat(offset+selected);weight=sumWeight/(2.0*selectedWeight*max(proposal.w,1e-12)*float(samples));
        }
        vec4 row=dataFloat(offset+selected);Hit hit;hit.instanceIndex=int(row.y);hit.triangleIndex=int(row.x);hit.t=0.0;
        vec3 a,b,c;neeTriangle(hit,a,b,c);int m=materialIndex(hit);vec3 normal=SafeNormalize(cross(b-a,c-a)),center=(a+b+c)/3.0;
        if(dataFloat(m+8).w<.5&&dot(normal,origin-center)<=0.0)continue;
        vec3 da=SafeNormalize(a-origin),db=SafeNormalize(b-origin),dc=SafeNormalize(c-origin);
        float solidAngle=2.0*atan(abs(dot(da,cross(db,dc))),1.0+dot(da,db)+dot(db,dc)+dot(dc,da));if(solidAngle<=0.0)continue;
        for(int j=0;j<points;++j){
            int point=exhaustive?j:i%4;hit.bary=point==0?vec2(1.0/3.0):point==1?vec2(1.0/6.0):point==2?vec2(2.0/3.0,1.0/6.0):vec2(1.0/6.0,2.0/3.0);
            vec3 target=a*(1.0-hit.bary.x-hit.bary.y)+b*hit.bary.x+c*hit.bary.y,delta=target-origin;float distance=length(delta);if(distance<.0004)continue;vec3 direction=delta/distance;
            float coverage=dataFloat(m+8).x*mapSample(hit,0,.0001,direction).a*vertexAlpha(hit),mode=dataFloat(m+8).z;if(mode>.5&&mode<1.5&&coverage<dataFloat(m+8).y)continue;
            if(!rcVisible(origin,target))continue;
            vec3 emission=dataFloat(m+11).rgb*linearColor(mapSample(hit,5,.0001,direction).rgb)*(mode>1.5?coverage:1.0);
            for(int k=0;k<9;++k)coefficients[k]+=emission*(solidAngle/float(points)*weight*rcBasis(k,direction));
        }
    }
    return exhaustive?samples*points:samples;
}
#if defined(PASS_PROBECASCADERESOLVE) || defined(PASS_PROBECASCADEBOUNCERESOLVE)
shared uint rcVisibleCount,rcFallbackCount,rcEvaluationCount,rcFallbackEvaluationCount,rcShared2Count,rcShared4Count;
shared vec4 rcPositions[64],rcNormals[64],rcFaces[64],rcResults[64];
shared float rcHitDistances[64];
shared uint rcOwners[64],rcRates[64],rcFallbacks[64];
int rcResolveRate(vec3 position){
    if(dataFloat(93).w<=0.0)return 1;
    // Scene-relative near range, scaled by the same user-controlled spacing
    // as the world grid. Doubling spacing can move a region from 1x to 2x to 4x.
    // The longest hall dimension must not keep the whole room in the near
    // tier. Use its narrowest dimension; preserve a half-unit near field.
    float nearRange=max(min(min(rcExtent().x,rcExtent().y),rcExtent().z)*.25,.5);
    float budget=length(position-eye.xyz)/nearRange*(dataFloat(94).w/64.0);
    return budget>=4.0?4:budget>=2.0?2:1;
}
bool rcUniformBlock(ivec2 corner,int size){
    ivec2 representative=corner+ivec2((size-1)/2);int first=representative.y*8+representative.x;
    vec4 position=rcPositions[first],normal=rcNormals[first],face=rcFaces[first];
    if(position.a<=0.0)return false;
    float tolerance=max(.0002,length(position.xyz-eye.xyz)/max(dataFloat(93).w,1.0)*.35);
    for(int y=0;y<size;++y)for(int x=0;x<size;++x){int other=(corner.y+y)*8+corner.x+x;
        if(rcPositions[other].a<=0.0||rcRates[other]<uint(size)||rcFaces[other].w!=face.w)return false;
        if(dot(rcFaces[other].xyz,face.xyz)<.999)return false;
        vec3 delta=rcPositions[other].xyz-position.xyz;
        if(abs(dot(face.xyz,delta))>tolerance||abs(dot(rcFaces[other].xyz,delta))>tolerance)return false;
    }
    return true;
}
void rcAssignBlock(ivec2 corner,int size){
    ivec2 representative=corner+ivec2((size-1)/2);uint owner=uint(representative.y*8+representative.x);
    for(int y=0;y<size;++y)for(int x=0;x<size;++x){int other=(corner.y+y)*8+corner.x+x;rcOwners[other]=owner;}
}
#endif
#if defined(PASS_PROBECASCADEINTEGRATE) || defined(PASS_PROBECASCADEBOUNCEINTEGRATE)
// One workgroup per probe. Every lane reaches the reduction barriers.
shared vec3 rcPartialSH[64*9];
#endif
void main(){
    ivec2 pixel=ivec2(gl_GlobalInvocationID.xy);
#if !defined(PASS_PROBECASCADERESOLVE) && !defined(PASS_PROBECASCADEBOUNCERESOLVE) && !defined(RC_COMPACT_DISPATCH) && !defined(PASS_PROBECASCADEARGS)
    if(pixel.x>=dimensions.x)return;
#endif
    int index=pixel.y*dimensions.x+pixel.x;
#if defined(PASS_PROBECASCADEARGS)
    int level=int(gl_GlobalInvocationID.x);if(level>=rcLevels()||gl_GlobalInvocationID.y!=0u)return;
    uint count=uint(rcWorkCount(level)),groups=count*uint(rcSide(level)*rcSide(level)/64);
    int args=rcStatsOffset()+24+level*6;
    sparseWords[args]=min(groups,1024u);sparseWords[args+1]=(groups+1023u)/1024u;sparseWords[args+2]=1u;
    sparseWords[args+3]=min(count,1024u);sparseWords[args+4]=(count+1023u)/1024u;sparseWords[args+5]=1u;
#elif defined(PASS_PROBECASCREQUEST)
    int cascade=int(gl_GlobalInvocationID.z);if(cascade>=rcLevels())return;
    if(cascade==0){
        if(pixel.y>=dimensions.y)return;
        vec4 surface=inputAt(pixel,0);if(surface.a<=0.0)return;
        float desired=rcDesiredLod(surface.xyz);int lod=int(floor(desired));
        // Every visible pixel requests its actual tile, including thin geometry
        // and LOD boundaries skipped by the previous four-pixel request grid.
        RAY_LOOP for(int choice=0;choice<2;++choice){int resolution=lod+choice;
            ivec3 cell=ivec3(floor((surface.xyz-rcLow())/rcFineStep(resolution)));
            rcRequest(cell,resolution,0);
            if(rcGather()>0)rcRequest(ivec3(floor((surface.xyz-rcLow())/rcFineStep(resolution+rcGather()))),resolution+rcGather(),rcGather());
        }
        // Keep interpolation support around sampled pixels. Tiny numerical
        // differences at an exact cell boundary must not create debug holes.
        bool boundary=fract(desired)<.001;
        if((pixel.x&3)==0&&(pixel.y&3)==0||boundary){
            RAY_LOOP for(int choice=boundary?-1:0;choice<2;++choice){int resolution=max(lod+choice,3);
                rcRequestNeighbours(surface.xyz,resolution,0);
                if(rcGather()>0)rcRequestNeighbours(surface.xyz,resolution+rcGather(),rcGather());}
        }
    }else{
        // Close the request set from fine to coarse before tracing any interval.
        // Parent requests are generated from the final child hash slots.
        if(index>=rcCount(cascade-1))return;
        uint key=sparseWords[rcMetaIndex(index,cascade-1)];if(key==0xffffffffu)return;
        int lod=int(key>>27);vec3 origin=rcLow()+(vec3(rcKeyCell(key))+.5)*rcFineStep(lod);
        rcRequestNeighbours(origin,lod+1,cascade);
    }
#elif defined(PASS_PROBECASCADEPREPARE)
    int level=int(gl_GlobalInvocationID.z);if(level>=rcLevels()||index>=rcCount(level))return;
    int slot=rcMetaIndex(index,level);uint key=sparseWords[slot];
    if(key==0xffffffffu){imageStore(surfaces,rcAddress(rcKeyLayer(),slot),vec4(0));imageStore(surfaces,rcAddress(rcMetaLayer(),slot),vec4(0));return;}
    atomicAdd(sparseWords[rcStatsOffset()+9+level],1u);
    ivec3 c=rcKeyCell(key);int lod=int(key>>27);float step=rcFineStep(lod);
    imageStore(surfaces,rcAddress(rcKeyLayer(),slot),vec4(c,float(lod+1)));
    if(!rcAllocate(index,level)){
        imageStore(surfaces,rcAddress(rcMetaLayer(),slot),vec4(0));return;
    }
    if(rcComplete(index,level)){
        if(!rcDependenciesDirty(index,level))return;
        sparseWords[rcStateOffset()+slot]=0u;
    }
    vec3 origin=rcLow()+(vec3(c)+.5)*step;float closest=10000.0;bool interior=false;
    rcResetDependencies(index,level,origin);rcStartRecording(origin);
    for(int axis=0;axis<6;++axis){vec3 direction=vec3(0);direction[axis/2]=(axis&1)==0?1.0:-1.0;
        Hit hit;if(trace(origin,direction,step*1.732,hit)&&hit.t<closest){RaySurface surface=loadSurface(hit,origin,direction,.0001);closest=hit.t;interior=!surface.front&&!surface.doubleSided;}}
    int mask=0;
    if(!interior&&level<rcLevels()-1){
        float parentStep=step*2.0;ivec3 base=ivec3(floor((origin-rcLow())/parentStep-.5));
        RAY_LOOP for(int z=0;z<2;++z)for(int y=0;y<2;++y)for(int x=0;x<2;++x){ivec3 p=base+ivec3(x,y,z);
            if(rcFind(p,lod+1,level+1)>=0&&rcVisible(origin,rcLow()+(vec3(p)+.5)*parentStep))mask|=1<<((z*2+y)*2+x);}
    }
    rcSaveDependencies(index,level,rcTraceLow,rcTraceHigh);rcRecordingDependencies=false;
    imageStore(surfaces,rcAddress(rcMetaLayer(),slot),vec4(origin,interior?0:256+mask+512*lod));
    if(interior)sparseWords[rcStateOffset()+slot]=1u;
    else {uint item=atomicAdd(sparseWords[rcStatsOffset()+16+level],1u);sparseWords[rcWorkOffset(level)+int(item)]=uint(index);}
#elif defined(PASS_PROBECASCADETRACE) || defined(PASS_PROBECASCADEBOUNCETRACE)
    int level=dispatchLevel,side=rcSide(level),groupsPerProbe=side*side/64;
    int group=int(gl_WorkGroupID.y)*1024+int(gl_WorkGroupID.x),item=group/groupsPerProbe;
    if(item>=rcWorkCount(level))return;
    int probe=rcWorkProbe(item,level),direction=(group%groupsPerProbe)*64+int(gl_LocalInvocationIndex);
    index=rcPhysical(probe,level)*side*side+direction;vec4 meta=rcMeta(probe,level);randomState=rcSeed(probe,direction,level);vec4 value=vec4(0);
    if(meta.w<256.0||rcComplete(probe,level))return;
    rcStartRecording(meta.xyz);
    {
#if defined(PASS_PROBECASCADEBOUNCETRACE)
        value=rcInterval(meta.xyz,rcDirection(index%(side*side),level),0.0,10000.0);
#else
        value=rcInterval(meta.xyz,rcDirection(index%(side*side),level),rcBegin(level,rcProbeLod(meta)),rcEnd(level,rcProbeLod(meta)));
#endif
    }
    rcStore(rcTraceOffset(level),index,value);
    rcSaveGroupDependencies(probe,level);
#elif defined(PASS_PROBECASCADEMERGEFAR) || defined(PASS_PROBECASCADEMERGENEAR)
    int level=dispatchLevel;if(level>=rcLevels()-1)return;
    int side=rcSide(level),groupsPerProbe=side*side/64,group=int(gl_WorkGroupID.y)*1024+int(gl_WorkGroupID.x),item=group/groupsPerProbe;
    if(item>=rcWorkCount(level))return;
    int probe=rcWorkProbe(item,level);index=rcPhysical(probe,level)*side*side+(group%groupsPerProbe)*64+int(gl_LocalInvocationIndex);
    if(rcMeta(probe,level).w<256.0||rcComplete(probe,level))return;vec4 near=rcLoad(rcOffset(level),index);
    rcStartRecording(rcMeta(probe,level).xyz);
    if(near.a>0.0){randomState=rcSeed(probe,index%(side*side),level);vec4 far=rcParent(probe,index%(side*side),level);near=vec4(near.rgb+near.a*far.rgb,near.a*far.a);}
    rcStore(rcOffset(level),index,near);
    rcSaveGroupDependencies(probe,level);
#elif defined(PASS_PROBECASCADEINTEGRATE) || defined(PASS_PROBECASCADEBOUNCEINTEGRATE)
    int level=dispatchLevel,item=int(gl_WorkGroupID.x)+int(gl_WorkGroupID.y)*1024;
    if(item>=rcWorkCount(level))return;
    int probe=rcWorkProbe(item,level);
    int lane=int(gl_LocalInvocationIndex),side=rcSide(level),directions=side*side;
    vec3 coefficients[9];for(int k=0;k<9;++k)coefficients[k]=vec3(0);
    bool validProbe=rcMeta(probe,level).w>=256.0;
    // All lanes in this workgroup share the same probe. Empty groups can exit
    // before the reduction barriers; their SH is never read by reconstruction.
    if(!validProbe||rcComplete(probe,level))return;
    RAY_LOOP for(int i=lane;validProbe&&i<directions;i+=64){vec3 radiance=rcLoad(rcTraceOffset(level),rcPhysical(probe,level)*directions+i).rgb,direction=rcDirection(i,level);for(int k=0;k<9;++k)coefficients[k]+=radiance*rcBasis(k,direction)*(4.0*M_PI/float(directions));}
    for(int k=0;k<9;++k)rcPartialSH[lane*9+k]=coefficients[k];
    barrier();
    for(int stride=32;stride>0;stride>>=1){if(lane<stride)for(int k=0;k<9;++k)rcPartialSH[lane*9+k]+=rcPartialSH[(lane+stride)*9+k];barrier();}
    if(lane!=0)return;
    for(int k=0;k<9;++k)coefficients[k]=rcPartialSH[k];
#if !defined(PASS_PROBECASCADEBOUNCEINTEGRATE)
    vec4 meta=rcMeta(probe,level);rcStartRecording(meta.xyz);
    int emitterSamples=meta.w>=256.0?rcEmitterSH(meta.xyz,coefficients):0;
    rcSaveDependencies(probe,level,rcTraceLow,rcTraceHigh);rcRecordingDependencies=false;
    rcFreezeDependencies(probe,level);
#endif
    for(int k=0;k<9;++k){int shIndex=rcPhysicalSH(probe,level)+k;vec3 value=coefficients[k];
#if defined(PASS_PROBECASCADEBOUNCEINTEGRATE)
        value+=rcLoad(rcOffset(rcLevels()),shIndex).rgb;
#else
        rcStore(rcOffset(rcLevels()),shIndex,vec4(value,k==0?float(emitterSamples):1.0));
#endif
        rcStore(rcOffset(rcLevels())+rcSHLayers(),shIndex,vec4(value,1));
    }
#if defined(PASS_PROBECASCADEBOUNCEINTEGRATE)
    sparseWords[rcStateOffset()+rcMetaIndex(probe,level)]=1u;
#else
    if(material.y<=0.0||level!=rcGather())sparseWords[rcStateOffset()+rcMetaIndex(probe,level)]=1u;
#endif
#else
    bool validPixel=all(lessThan(pixel,dimensions.xy));vec4 position=validPixel?inputAt(pixel,0):vec4(0);float visibility=validPixel?inputAt(pixel,4).a:0.0;
    uint lane=gl_LocalInvocationIndex;ivec2 local=ivec2(gl_LocalInvocationID.xy);
    rcPositions[lane]=position;rcNormals[lane]=validPixel?inputAt(pixel,1):vec4(0);rcFaces[lane]=validPixel?inputAt(pixel,2):vec4(0);
    rcRates[lane]=position.a>0.0?uint(rcResolveRate(position.xyz)):1u;rcOwners[lane]=lane;
    barrier();
    if((local.x&3)==0&&(local.y&3)==0&&rcUniformBlock(local,4))rcAssignBlock(local,4);
    barrier();
    if((local.x&1)==0&&(local.y&1)==0){
        bool unassigned=true;
        for(int y=0;y<2;++y)for(int x=0;x<2;++x){uint other=uint((local.y+y)*8+local.x+x);if(rcOwners[other]!=other)unassigned=false;}
        if(unassigned&&rcUniformBlock(local,2))rcAssignBlock(local,2);
    }
    barrier();
    uint owner=rcOwners[lane];vec3 value=vec3(0);float probeSupport=0.0,fallback=0.0,hitDistance=0.0;
    // Only the representative traces visibility or fallback paths. All lanes,
    // including partial viewport groups, must participate in the barriers.
    if(owner==lane){
        if(position.a>0.0){value=rcIrradiance(position.xyz,SafeNormalize(rcFaces[lane].xyz),false,probeSupport);if(probeSupport<.0001)fallback=1.0;}
        if(any(isnan(value))||any(isinf(value)))value=vec3(0);
        rcResults[lane]=vec4(value,probeSupport);rcFallbacks[lane]=uint(fallback);rcHitDistances[lane]=0.0;
    }
    barrier();
    value=rcResults[owner].rgb;probeSupport=rcResults[owner].a;fallback=float(rcFallbacks[owner]);
    // Supported SH reconstruction depends on geometric normals, not material
    // roughness or normal maps. Fallback paths do use those shading guides.
    bool ownFallback=owner!=lane&&fallback>.5&&position.a>0.0&&
        (dot(rcNormals[lane].xyz,rcNormals[owner].xyz)<.995||abs(rcNormals[lane].w-rcNormals[owner].w)>.02);
    bool evaluated=owner==lane||ownFallback;
    // Keep one fallback call site to avoid duplicating the large tracing path.
    if(evaluated&&position.a>0.0&&fallback>.5){
        value=rcFallback(pixel,material.y>0.0?2:1,hitDistance);
        if(any(isnan(value))||any(isinf(value)))value=vec3(0);
        if(owner==lane){rcResults[lane]=vec4(value,probeSupport);rcHitDistances[lane]=hitDistance;}
    }
    barrier();
    if(!ownFallback){value=rcResults[owner].rgb;hitDistance=rcHitDistances[owner];}
    if(validPixel){imageStore(surfaces,ivec3(pixel,4),vec4(max(value,vec3(0)),visibility));imageStore(surfaces,ivec3(pixel,layerIndex(6)),vec4(0,0,0,hitDistance));imageStore(surfaces,ivec3(pixel,layerIndex(7)),vec4(0,1,fallback,probeSupport));}
    if(material.w>0.0){
        if(lane==0u){rcVisibleCount=0u;rcFallbackCount=0u;rcEvaluationCount=0u;rcFallbackEvaluationCount=0u;rcShared2Count=0u;rcShared4Count=0u;}barrier();
        if(position.a>0.0){
            atomicAdd(rcVisibleCount,1u);if(fallback>0.5)atomicAdd(rcFallbackCount,1u);
            if(evaluated){atomicAdd(rcEvaluationCount,1u);if(fallback>0.5)atomicAdd(rcFallbackEvaluationCount,1u);}
            // 4x4 representatives have odd coordinates; 2x2 representatives
            // are even. Unshared pixels are excluded by checking their owner.
            if(!evaluated){ivec2 representative=ivec2(int(owner)%8,int(owner)/8);if((representative.x&1)!=0)atomicAdd(rcShared4Count,1u);else atomicAdd(rcShared2Count,1u);}
        }barrier();
        if(lane==0u){
            atomicAdd(sparseWords[rcStatsOffset()],rcVisibleCount);atomicAdd(sparseWords[rcStatsOffset()+1],rcFallbackCount);
            atomicAdd(sparseWords[rcStatsOffset()+68],rcEvaluationCount);atomicAdd(sparseWords[rcStatsOffset()+69],rcFallbackEvaluationCount);
            atomicAdd(sparseWords[rcStatsOffset()+70],rcShared2Count);atomicAdd(sparseWords[rcStatsOffset()+71],rcShared4Count);
        }
    }
#endif
}
