int rcLevels(){return clamp(int(sun.w),1,7);}
int rcGather(){return clamp(int(previousEye.w),0,rcLevels()-1);}
ivec3 rcGrid(int level){return max(ivec3(16,8,16)>>level,ivec3(1));}
int rcCount(int level){if(level==0&&dataFloat(93).w>0.0)return 18432;ivec3 g=rcGrid(level);return g.x*g.y*g.z;}
int rcSide(int level){return 8<<level;}
int rcEntries(int level){int side=rcSide(level);return rcCount(level)*side*side;}
int rcBase(){return eye.w>0.0?15:13;}
int rcOffset(int level){int offset=rcBase(),capacity=dimensions.x*dimensions.y;for(int i=0;i<level;++i)offset+=((i==0?1179648:rcEntries(i))+capacity-1)/capacity;return offset;}
int rcReservedCount(){int n=18432;for(int i=1;i<rcLevels();++i)n+=rcCount(i);return n;}
int rcSHLayers(){return (rcReservedCount()*9+dimensions.x*dimensions.y-1)/(dimensions.x*dimensions.y);}
ivec3 rcAddress(int layer,int index){return ivec3(index%dimensions.x,(index/dimensions.x)%dimensions.y,layer+index/(dimensions.x*dimensions.y));}
int rcProbe(ivec3 cell,int level){ivec3 g=rcGrid(level);return (cell.z*g.y+cell.y)*g.x+cell.x;}
ivec3 rcCell(int probe,int level){ivec3 g=rcGrid(level);return ivec3(probe%g.x,(probe/g.x)%g.y,probe/(g.x*g.y));}
vec3 rcLow(){return dataFloat(93).xyz;}
vec3 rcExtent(){return dataFloat(94).xyz;}
vec3 rcStep(int level){return rcExtent()/vec3(rcGrid(level));}
vec3 rcPosition(ivec3 cell,int level){return rcLow()+(vec3(cell)+.5)*rcStep(level);}
int rcMetaIndex(int probe,int level){for(int i=0;i<level;++i)probe+=(i==0?18432:rcCount(i));return probe;}
vec4 rcMeta(int probe,int level){return imageLoad(surfaces,rcAddress(rcOffset(rcLevels())+rcSHLayers()*2+(16384+dimensions.x*dimensions.y-1)/(dimensions.x*dimensions.y),rcMetaIndex(probe,level)));}
vec3 rcDirection(int direction,int level){int side=rcSide(level);float z=1.0-2.0*(float(direction/side)+.5)/float(side),phi=2.0*M_PI*(float(direction%side)+.5)/float(side);float r=sqrt(max(1.0-z*z,0.0));return vec3(r*cos(phi),z,r*sin(phi));}
float rcBegin(int level){return level==0?0.0:length(rcStep(0))*exp2(float(level-1))*clamp(dataFloat(70).z,.05,4.0);}
float rcEnd(int level){return level==rcLevels()-1?10000.0:rcBegin(level+1);}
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
vec3 rcIrradianceFixed(vec3 position,vec3 normal,bool first,out float support){
    int level=rcGather();vec3 coordinate=(position-rcLow())/rcStep(level)-.5;ivec3 cell=ivec3(floor(coordinate));vec3 blend=fract(coordinate),sum=vec3(0);support=0.0;
    float epsilon=max(.0004,length(position)*.000008);vec3 origin=position+normal*epsilon;
    for(int z=0;z<2;++z)for(int y=0;y<2;++y)for(int x=0;x<2;++x){
        ivec3 c=cell+ivec3(x,y,z);if(any(lessThan(c,ivec3(0)))||any(greaterThanEqual(c,rcGrid(level))))continue;
        int probe=rcProbe(c,level);vec4 meta=rcMeta(probe,level);if(meta.w<256.0||dot(meta.xyz-origin,normal)<=0.0)continue;
        float weight=(x==0?1.0-blend.x:blend.x)*(y==0?1.0-blend.y:blend.y)*(z==0?1.0-blend.z:blend.z);if(weight<.0001||!rcVisible(origin,meta.xyz))continue;
        vec3 value=vec3(0);int layer=rcOffset(rcLevels())+(first?0:rcSHLayers());
        for(int k=0;k<9;++k)value+=imageLoad(surfaces,rcAddress(layer,rcMetaIndex(probe,level)*9+k)).rgb*rcBasis(k,normal)*(k==0?1.0:k<4?2.0/3.0:.25);
        sum+=max(value,vec3(0))*weight;support+=weight;
    }
    return support>.0001?sum/max(support,.0001):vec3(0);
}
layout(std430,set=0,binding=7) buffer SparseProbeRequests {uint sparseWords[];};
float rcFineBase(){return max(max(max(rcExtent().x,rcExtent().y),rcExtent().z)/4096.0,.0001);}
int rcFineLod(vec3 position){
    float base=rcFineBase();
    for(int lod=20;lod>=3;--lod){float step=base*exp2(float(lod));vec3 center=rcLow()+(floor((position-rcLow())/step)+.5)*step;
        if(step*dataFloat(93).w<=dataFloat(94).w*max(length(center-eye.xyz),.001))return lod;}
    return 3;
}
float rcFineStep(int lod){return rcFineBase()*exp2(float(lod));}
uint rcHash(ivec3 c,int lod){uint h=uint(c.x)*73856093u^uint(c.y)*19349663u^uint(c.z)*83492791u^uint(lod)*2654435761u;h^=h>>16;h*=2246822519u;return h^(h>>13);}
uint rcPackedKey(ivec3 cell,int lod){return uint(cell.x)|(uint(cell.y)<<9)|(uint(cell.z)<<18)|(uint(lod)<<27);}
bool rcKeyInBounds(ivec3 cell){return all(greaterThanEqual(cell,ivec3(0)))&&all(lessThan(cell,ivec3(512)));}
int rcFineFind(ivec3 cell,int lod){if(!rcKeyInBounds(cell))return -1;uint key=rcPackedKey(cell,lod),bucket=(rcHash(cell,lod)&2047u)*8u;for(uint i=0u;i<8u;++i)if(sparseWords[bucket+i]==key)return 2048+int(bucket+i);return -1;}
int rcKeyLayer(){return rcOffset(rcLevels())+2*rcSHLayers();}
int rcMetaLayer(){return rcKeyLayer()+(16384+dimensions.x*dimensions.y-1)/(dimensions.x*dimensions.y);}
void rcFineRequest(ivec3 cell,int lod){if(!rcKeyInBounds(cell))return;uint key=rcPackedKey(cell,lod),bucket=(rcHash(cell,lod)&2047u)*8u;for(uint i=0u;i<8u;++i){uint old=atomicMin(sparseWords[bucket+i],key);if(old==key||old==0xffffffffu)return;key=max(old,key);}}
vec3 rcIrradiance(vec3 position,vec3 normal,bool first,out float support){
    if(dataFloat(93).w>0.0&&rcGather()==0){int lod=rcFineLod(position);vec3 origin=position+normal*max(.0004,length(position)*.000008);int layer=rcOffset(rcLevels())+(first?0:rcSHLayers());vec3 accumulated=vec3(0);float remaining=1.0,coverage=0.0;
        for(int choice=0;choice<2;++choice){int level=lod+choice;float step=rcFineStep(level);vec3 coordinate=(position-rcLow())/step-.5,blend=fract(coordinate);ivec3 cell=ivec3(floor(coordinate));vec3 sum=vec3(0);support=0.0;
            for(int z=0;z<2;++z)for(int y=0;y<2;++y)for(int x=0;x<2;++x){int probe=rcFineFind(cell+ivec3(x,y,z),level);if(probe<0)continue;vec4 meta=rcMeta(probe,0);if(meta.w<256.0||dot(meta.xyz-origin,normal)<=0.0)continue;float weight=(x==0?1.0-blend.x:blend.x)*(y==0?1.0-blend.y:blend.y)*(z==0?1.0-blend.z:blend.z);if(weight<.0001||!rcVisible(origin,meta.xyz))continue;vec3 value=vec3(0);for(int k=0;k<9;++k)value+=imageLoad(surfaces,rcAddress(layer,probe*9+k)).rgb*rcBasis(k,normal)*(k==0?1.0:k<4?2.0/3.0:.25);sum+=max(value,vec3(0))*weight;support+=weight;}
            float confidence=smoothstep(.05,.3,support),weight=remaining*confidence;
            accumulated+=sum/max(support,.0001)*weight;coverage+=weight;remaining*=1.0-confidence;
            if(remaining<.001){support=coverage;return accumulated/max(coverage,.0001);}
        }
        float fixedSupport;vec3 fixedValue=rcIrradianceFixed(position,normal,first,fixedSupport);float fixedWeight=remaining*smoothstep(.05,.3,fixedSupport);
        accumulated+=fixedValue*fixedWeight;coverage+=fixedWeight;support=coverage;
        return coverage>.0001?accumulated/coverage:vec3(0);
    }
    return rcIrradianceFixed(position,normal,first,support);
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
    vec3 coordinate=(meta.xyz-rcLow())/rcStep(parent)-.5;ivec3 cell=ivec3(floor(coordinate));vec3 blend=fract(coordinate);vec4 sum=vec4(0);float total=0,geometrySupport=0;int mask=int(meta.w)-256;
    RAY_LOOP for(int z=0;z<2;++z)for(int y=0;y<2;++y)for(int x=0;x<2;++x){
        int bit=(z*2+y)*2+x;if((mask&(1<<bit))==0)continue;
        ivec3 c=cell+ivec3(x,y,z);int donor=rcProbe(c,parent);if(rcMeta(donor,parent).w<256.0)continue;
        float weight=(x==0?1.0-blend.x:blend.x)*(y==0?1.0-blend.y:blend.y)*(z==0?1.0-blend.z:blend.z);vec4 angular=vec4(0);
        geometrySupport+=weight;float angularSupport=0.0;
        RAY_LOOP for(int dy=0;dy<2;++dy)for(int dx=0;dx<2;++dx){int child=(direction/side*2+dy)*parentSide+direction%side*2+dx;vec4 interval=imageLoad(surfaces,rcAddress(rcOffset(parent),donor*parentSide*parentSide+child));float valid=step(0.0,interval.a);angular+=interval*(valid*.25);angularSupport+=valid*.25;}
        // Normalize once across all valid angular and spatial weights; a donor
        // with only one valid direction must weigh less than a complete donor.
        sum+=angular*weight;total+=weight*angularSupport;
    }
    // All visible donor intervals blocked their own prefixes: keep the
    // conservative zero instead of launching a full far trace per fine probe.
    if(total<.0001&&geometrySupport>.0001)return vec4(0);
    if(total<.0001)return rcInterval(meta.xyz,rcDirection(direction,level),rcEnd(level),10000.0);
    return sum/total;
}
vec3 rcFallback(ivec2 pixel,int bounces){
    vec3 position=inputAt(pixel,0).xyz,normal=SafeNormalize(inputAt(pixel,2).xyz);float epsilon=max(.0002,length(position)*.000004);vec3 origin=position+normal*epsilon,ray=SafeNormalize(position-eye.xyz);Hit primary;vec3 start=position-ray*max(.001,length(position)*.00001);
    if(!trace(start,ray,primary))return vec3(0);RaySurface surface=loadSurface(primary,start,ray,.0001);if(distance(surface.position,position)>max(length(position)*.0001,.003))return vec3(0);
    surface.s.N=SafeNormalize(inputAt(pixel,1).xyz);surface.s.r=inputAt(pixel,1).w;mat3 frame=basis(surface.s.N);surface.s.T=frame[0];surface.s.B=frame[1];
    randomState=uint(pixel.x)+uint(pixel.y)*uint(dimensions.x)+uint(frameNumber())*9781u+0x735a2d97u;vec4 selected;
    return sampledIndirectBudget(surface.s,normal,position,origin,.0001,int(dataFloat(95).w),bounces,selected);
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
shared uint rcVisibleCount,rcFallbackCount;
#endif
#if defined(PASS_PROBECASCADEINTEGRATE) || defined(PASS_PROBECASCADEBOUNCEINTEGRATE)
// One workgroup per probe. Every lane reaches the reduction barriers.
shared vec3 rcPartialSH[64*9];
#endif
void main(){
    ivec2 pixel=ivec2(gl_GlobalInvocationID.xy);
#if !defined(PASS_PROBECASCADERESOLVE) && !defined(PASS_PROBECASCADEBOUNCERESOLVE) && !defined(PASS_PROBECASCADEINTEGRATE) && !defined(PASS_PROBECASCADEBOUNCEINTEGRATE)
    if(pixel.x>=dimensions.x)return;
#endif
    int index=pixel.y*dimensions.x+pixel.x;
#if defined(PASS_PROBECASCREQUEST)
    if(dataFloat(93).w<=0.0||pixel.y>=dimensions.y||(pixel.x&3)!=0||(pixel.y&3)!=0)return;vec4 surface=inputAt(pixel,0);if(surface.a<=0.0)return;int lod=rcFineLod(surface.xyz);
    for(int choice=0;choice<2;++choice){int level=lod+choice;ivec3 cell=ivec3(floor((surface.xyz-rcLow())/rcFineStep(level)-.5));for(int z=0;z<2;++z)for(int y=0;y<2;++y)for(int x=0;x<2;++x)rcFineRequest(cell+ivec3(x,y,z),level);}
#elif defined(PASS_PROBECASCADEPREPARE)
    int level=int(gl_GlobalInvocationID.z);if(level>=rcLevels()||index>=rcCount(level))return;vec3 origin;float checkDistance=length(rcStep(level));bool valid=true;int lod=0;
    if(level==0&&index>=2048){int slot=index-2048;uint key=sparseWords[slot];if(key==0xffffffffu){imageStore(surfaces,rcAddress(rcKeyLayer(),slot),vec4(0));imageStore(surfaces,rcAddress(rcMetaLayer(),index),vec4(0));return;}ivec3 c=ivec3(key&511u,(key>>9)&511u,(key>>18)&511u);lod=int(key>>27);imageStore(surfaces,rcAddress(rcKeyLayer(),slot),vec4(c,float(lod+1)));origin=rcLow()+(vec3(c)+.5)*rcFineStep(lod);checkDistance=rcFineStep(lod)*1.732;}
    else origin=rcPosition(rcCell(index,level),level);
    float closest=10000.0;bool interior=false;
    for(int axis=0;axis<6;++axis){vec3 direction=vec3(0);direction[axis/2]=(axis&1)==0?1.0:-1.0;Hit hit;if(trace(origin,direction,checkDistance,hit)&&hit.t<closest){RaySurface surface=loadSurface(hit,origin,direction,.0001);closest=hit.t;interior=!surface.front&&!surface.doubleSided;}}
    valid=!interior;int mask=0;
    if(valid&&level<rcLevels()-1){vec3 coordinate=(origin-rcLow())/rcStep(level+1)-.5;ivec3 base=ivec3(floor(coordinate));for(int z=0;z<2;++z)for(int y=0;y<2;++y)for(int x=0;x<2;++x){ivec3 p=base+ivec3(x,y,z);if(any(lessThan(p,ivec3(0)))||any(greaterThanEqual(p,rcGrid(level+1))))continue;if(rcVisible(origin,rcPosition(p,level+1)))mask|=1<<((z*2+y)*2+x);}}
    imageStore(surfaces,rcAddress(rcMetaLayer(),rcMetaIndex(index,level)),vec4(origin,valid?256+mask+(index>=2048&&level==0?512*lod:0):0));
#elif defined(PASS_PROBECASCADETRACE) || defined(PASS_PROBECASCADEBOUNCETRACE)
    int level=int(gl_GlobalInvocationID.z);
#if defined(PASS_PROBECASCADEBOUNCETRACE)
#endif
    if(level>=rcLevels()||index>=rcEntries(level))return;int side=rcSide(level),probe=index/(side*side);vec4 meta=rcMeta(probe,level);randomState=uint(index)+uint(level)*0x735a2d97u;vec4 value=vec4(0);
    if(meta.w>=256.0){
#if defined(PASS_PROBECASCADEBOUNCETRACE)
        value=rcInterval(meta.xyz,rcDirection(index%(side*side),level),0.0,10000.0);
#else
        value=rcInterval(meta.xyz,rcDirection(index%(side*side),level),rcBegin(level),rcEnd(level));
#endif
    }
    imageStore(surfaces,rcAddress(rcOffset(level),index),value);
#elif defined(PASS_PROBECASCADEMERGEFAR) || defined(PASS_PROBECASCADEMERGENEAR)
    int level=int(gl_GlobalInvocationID.z);if(level>=rcLevels()-1)return;
    if(index>=rcEntries(level))return;int side=rcSide(level),probe=index/(side*side);vec4 near=imageLoad(surfaces,rcAddress(rcOffset(level),index));
    if(near.a>0.0){randomState=uint(index)+uint(level)*0x735a2d97u;vec4 far=rcParent(probe,index%(side*side),level);near=vec4(near.rgb+near.a*far.rgb,near.a*far.a);}
    imageStore(surfaces,rcAddress(rcOffset(level),index),near);
#elif defined(PASS_PROBECASCADEINTEGRATE) || defined(PASS_PROBECASCADEBOUNCEINTEGRATE)
    int level=int(gl_WorkGroupID.z),probe=int(gl_WorkGroupID.x);
    if(level>=rcLevels()||probe>=rcCount(level))return;
    int lane=int(gl_LocalInvocationIndex),side=rcSide(level),directions=side*side;
    vec3 coefficients[9];for(int k=0;k<9;++k)coefficients[k]=vec3(0);
    RAY_LOOP for(int i=lane;i<directions;i+=64){vec3 radiance=imageLoad(surfaces,rcAddress(rcOffset(level),probe*directions+i)).rgb,direction=rcDirection(i,level);for(int k=0;k<9;++k)coefficients[k]+=radiance*rcBasis(k,direction)*(4.0*M_PI/float(directions));}
    for(int k=0;k<9;++k)rcPartialSH[lane*9+k]=coefficients[k];
    barrier();
    for(int stride=32;stride>0;stride>>=1){if(lane<stride)for(int k=0;k<9;++k)rcPartialSH[lane*9+k]+=rcPartialSH[(lane+stride)*9+k];barrier();}
    if(lane!=0)return;
    for(int k=0;k<9;++k)coefficients[k]=rcPartialSH[k];
#if !defined(PASS_PROBECASCADEBOUNCEINTEGRATE)
    vec4 meta=rcMeta(probe,level);int emitterSamples=meta.w>=256.0?rcEmitterSH(meta.xyz,coefficients):0;
#endif
    for(int k=0;k<9;++k){int shIndex=rcMetaIndex(probe,level)*9+k;vec3 value=coefficients[k];
#if defined(PASS_PROBECASCADEBOUNCEINTEGRATE)
        value+=imageLoad(surfaces,rcAddress(rcOffset(rcLevels()),shIndex)).rgb;
#else
        imageStore(surfaces,rcAddress(rcOffset(rcLevels()),shIndex),vec4(value,k==0?float(emitterSamples):1.0));
#endif
        imageStore(surfaces,rcAddress(rcOffset(rcLevels())+rcSHLayers(),shIndex),vec4(value,1));
    }
#else
    bool validPixel=all(lessThan(pixel,dimensions.xy));vec4 position=validPixel?inputAt(pixel,0):vec4(0);float visibility=validPixel?inputAt(pixel,4).a:0.0;vec3 value=vec3(0);float probeSupport=0.0,fallback=0.0;
    if(position.a>0.0){float support;value=rcIrradiance(position.xyz,SafeNormalize(inputAt(pixel,2).xyz),false,support);probeSupport=support;if(support<.0001){fallback=1.0;value=rcFallback(pixel,material.y>0.0?2:1);}}
    if(any(isnan(value))||any(isinf(value)))value=vec3(0);
    if(validPixel){imageStore(surfaces,ivec3(pixel,4),vec4(max(value,vec3(0)),visibility));imageStore(surfaces,ivec3(pixel,layerIndex(6)),vec4(0));imageStore(surfaces,ivec3(pixel,layerIndex(7)),vec4(0,1,fallback,probeSupport));}
    if(material.w>0.0){
        if(gl_LocalInvocationIndex==0u){rcVisibleCount=0u;rcFallbackCount=0u;}barrier();
        if(position.a>0.0){atomicAdd(rcVisibleCount,1u);if(fallback>0.5)atomicAdd(rcFallbackCount,1u);}barrier();
        if(gl_LocalInvocationIndex==0u){atomicAdd(sparseWords[16384],rcVisibleCount);atomicAdd(sparseWords[16385],rcFallbackCount);}
    }
#endif
}
