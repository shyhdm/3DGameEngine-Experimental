ivec3 rcGrid(int level){return ivec3(16,8,16)>>level;}
int rcCount(int level){ivec3 g=rcGrid(level);return g.x*g.y*g.z;}
int rcSide(int level){return 8<<level;}
int rcEntries(int level){int side=rcSide(level);return rcCount(level)*side*side;}
int rcBase(){return eye.w>0.0?15:13;}
int rcOffset(int level){int offset=rcBase(),capacity=dimensions.x*dimensions.y;for(int i=0;i<level;++i)offset+=(rcEntries(i)+capacity-1)/capacity;return offset;}
int rcSHLayers(){return (rcCount(0)*9+dimensions.x*dimensions.y-1)/(dimensions.x*dimensions.y);}
ivec3 rcAddress(int layer,int index){return ivec3(index%dimensions.x,(index/dimensions.x)%dimensions.y,layer+index/(dimensions.x*dimensions.y));}
int rcProbe(ivec3 cell,int level){ivec3 g=rcGrid(level);return (cell.z*g.y+cell.y)*g.x+cell.x;}
ivec3 rcCell(int probe,int level){ivec3 g=rcGrid(level);return ivec3(probe%g.x,(probe/g.x)%g.y,probe/(g.x*g.y));}
vec3 rcLow(){return dataFloat(93).xyz;}
vec3 rcExtent(){return dataFloat(94).xyz;}
vec3 rcStep(int level){return rcExtent()/vec3(rcGrid(level));}
vec3 rcPosition(ivec3 cell,int level){return rcLow()+(vec3(cell)+.5)*rcStep(level);}
int rcMetaIndex(int probe,int level){for(int i=0;i<level;++i)probe+=rcCount(i);return probe;}
vec4 rcMeta(int probe,int level){return imageLoad(surfaces,rcAddress(rcOffset(3)+rcSHLayers()*2,rcMetaIndex(probe,level)));}
vec3 rcDirection(int direction,int level){int side=rcSide(level);float z=1.0-2.0*(float(direction/side)+.5)/float(side),phi=2.0*M_PI*(float(direction%side)+.5)/float(side);float r=sqrt(max(1.0-z*z,0.0));return vec3(r*cos(phi),z,r*sin(phi));}
float rcBegin(int level){return level==0?0.0:length(rcStep(level-1));}
float rcEnd(int level){return level==2?10000.0:length(rcStep(level));}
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
    vec3 coordinate=(position-rcLow())/rcStep(0)-.5;ivec3 cell=ivec3(floor(coordinate));vec3 blend=fract(coordinate),sum=vec3(0);support=0.0;
    float epsilon=max(.0004,length(position)*.000008);vec3 origin=position+normal*epsilon;
    for(int z=0;z<2;++z)for(int y=0;y<2;++y)for(int x=0;x<2;++x){
        ivec3 c=cell+ivec3(x,y,z);if(any(lessThan(c,ivec3(0)))||any(greaterThanEqual(c,rcGrid(0))))continue;
        int probe=rcProbe(c,0);vec4 meta=rcMeta(probe,0);if(meta.w<256.0||dot(meta.xyz-origin,normal)<=0.0)continue;
        float weight=(x==0?1.0-blend.x:blend.x)*(y==0?1.0-blend.y:blend.y)*(z==0?1.0-blend.z:blend.z);if(weight<.0001||!rcVisible(origin,meta.xyz))continue;
        vec3 value=vec3(0);int layer=rcOffset(3)+(first?0:rcSHLayers());
        for(int k=0;k<9;++k)value+=imageLoad(surfaces,rcAddress(layer,probe*9+k)).rgb*rcBasis(k,normal)*(k==0?1.0:k<4?2.0/3.0:.25);
        sum+=max(value,vec3(0))*weight;support+=weight;
    }
    return support>.0001?sum/support:vec3(0);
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
    Hit hit;if(start>0.0&&trace(origin,direction,start,hit))return vec4(0);
    origin+=direction*start;
    if(trace(origin,direction,end-start,hit)){
        RaySurface surface=loadSurface(hit,origin,direction,.0001);
        if(!surface.front&&!surface.doubleSided)return vec4(0);
        return vec4(max(rcShade(surface,direction),vec3(0)),0);
    }
#if defined(PASS_PROBECASCADEBOUNCETRACE)
    return vec4(0);
#else
    return end>=10000.0?vec4(environmentRadiance(direction,0.0),0):vec4(0,0,0,1);
#endif
}
vec4 rcParent(int probe,int direction,int level){
    int parent=level+1,side=rcSide(level),parentSide=rcSide(parent);vec4 meta=rcMeta(probe,level);
    vec3 coordinate=(meta.xyz-rcLow())/rcStep(parent)-.5;ivec3 cell=ivec3(floor(coordinate));vec3 blend=fract(coordinate);vec4 sum=vec4(0);float total=0;int mask=int(meta.w)-256;
    for(int z=0;z<2;++z)for(int y=0;y<2;++y)for(int x=0;x<2;++x){
        int bit=(z*2+y)*2+x;if((mask&(1<<bit))==0)continue;
        ivec3 c=cell+ivec3(x,y,z);int donor=rcProbe(c,parent);if(rcMeta(donor,parent).w<256.0)continue;
        float weight=(x==0?1.0-blend.x:blend.x)*(y==0?1.0-blend.y:blend.y)*(z==0?1.0-blend.z:blend.z);vec4 angular=vec4(0);
        for(int dy=0;dy<2;++dy)for(int dx=0;dx<2;++dx){int child=(direction/side*2+dy)*parentSide+direction%side*2+dx;angular+=imageLoad(surfaces,rcAddress(rcOffset(parent),donor*parentSide*parentSide+child))*.25;}
        sum+=angular*weight;total+=weight;
    }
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
void main(){
    ivec2 pixel=ivec2(gl_GlobalInvocationID.xy);if(pixel.x>=dimensions.x)return;int index=pixel.y*dimensions.x+pixel.x;
#if defined(PASS_PROBECASCADEPREPARE)
    int level=int(gl_GlobalInvocationID.z);if(level>=3||index>=rcCount(level))return;ivec3 c=rcCell(index,level);vec3 origin=rcPosition(c,level);bool valid=true;float closest=10000.0;bool interior=false;
    for(int axis=0;axis<6;++axis){vec3 direction=vec3(0);direction[axis/2]=(axis&1)==0?1.0:-1.0;Hit hit;if(trace(origin,direction,length(rcStep(level)),hit)&&hit.t<closest){RaySurface surface=loadSurface(hit,origin,direction,.0001);closest=hit.t;interior=!surface.front&&!surface.doubleSided;}}
    valid=!interior;int mask=0;
    if(valid&&level<2){vec3 coordinate=(origin-rcLow())/rcStep(level+1)-.5;ivec3 base=ivec3(floor(coordinate));for(int z=0;z<2;++z)for(int y=0;y<2;++y)for(int x=0;x<2;++x){ivec3 p=base+ivec3(x,y,z);if(any(lessThan(p,ivec3(0)))||any(greaterThanEqual(p,rcGrid(level+1))))continue;if(rcVisible(origin,rcPosition(p,level+1)))mask|=1<<((z*2+y)*2+x);}}
    imageStore(surfaces,rcAddress(rcOffset(3)+rcSHLayers()*2,rcMetaIndex(index,level)),vec4(origin,valid?256+mask:0));
#elif defined(PASS_PROBECASCADETRACE) || defined(PASS_PROBECASCADEBOUNCETRACE)
    int level=int(gl_GlobalInvocationID.z);
#if defined(PASS_PROBECASCADEBOUNCETRACE)
    if(level>0)return;
#endif
    if(level>=3||index>=rcEntries(level))return;int side=rcSide(level),probe=index/(side*side);vec4 meta=rcMeta(probe,level);randomState=uint(index)+uint(level)*0x735a2d97u;vec4 value=vec4(0);
    if(meta.w>=256.0){
#if defined(PASS_PROBECASCADEBOUNCETRACE)
        value=rcInterval(meta.xyz,rcDirection(index%(side*side),level),0.0,10000.0);
#else
        value=rcInterval(meta.xyz,rcDirection(index%(side*side),level),rcBegin(level),rcEnd(level));
#endif
    }
    imageStore(surfaces,rcAddress(rcOffset(level),index),value);
#elif defined(PASS_PROBECASCADEMERGEFAR) || defined(PASS_PROBECASCADEMERGENEAR)
#if defined(PASS_PROBECASCADEMERGEFAR)
    int level=1;
#else
    int level=0;
#endif
    if(index>=rcEntries(level))return;int side=rcSide(level),probe=index/(side*side);vec4 near=imageLoad(surfaces,rcAddress(rcOffset(level),index));
    if(near.a>0.0){randomState=uint(index)+uint(level)*0x735a2d97u;vec4 far=rcParent(probe,index%(side*side),level);near=vec4(near.rgb+near.a*far.rgb,near.a*far.a);}
    imageStore(surfaces,rcAddress(rcOffset(level),index),near);
#elif defined(PASS_PROBECASCADEINTEGRATE) || defined(PASS_PROBECASCADEBOUNCEINTEGRATE)
    if(index>=rcCount(0)*9)return;int probe=index/9,k=index%9;vec3 value=vec3(0);for(int i=0;i<64;++i)value+=imageLoad(surfaces,rcAddress(rcOffset(0),probe*64+i)).rgb*rcBasis(k,rcDirection(i,0))*(4.0*M_PI/64.0);
#if defined(PASS_PROBECASCADEBOUNCEINTEGRATE)
    value+=imageLoad(surfaces,rcAddress(rcOffset(3),index)).rgb;
#else
    imageStore(surfaces,rcAddress(rcOffset(3),index),vec4(value,1));
#endif
    imageStore(surfaces,rcAddress(rcOffset(3)+rcSHLayers(),index),vec4(value,1));
#else
    if(pixel.y>=dimensions.y)return;vec4 position=inputAt(pixel,0);float visibility=inputAt(pixel,4).a;vec3 value=vec3(0);
    if(position.a>0.0){float support;value=rcIrradiance(position.xyz,SafeNormalize(inputAt(pixel,2).xyz),false,support);if(support<.0001)value=rcFallback(pixel,material.y>0.0?2:1);}
    if(any(isnan(value))||any(isinf(value)))value=vec3(0);
    imageStore(surfaces,ivec3(pixel,4),vec4(max(value,vec3(0)),visibility));imageStore(surfaces,ivec3(pixel,layerIndex(6)),vec4(0));imageStore(surfaces,ivec3(pixel,layerIndex(7)),vec4(0,1,0,0));
#endif
}
