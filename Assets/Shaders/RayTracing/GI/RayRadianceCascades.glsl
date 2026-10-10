int rcSpacing(int level){return 12<<level;}
int rcSide(int level){return 8<<level;}
ivec2 rcGrid(int level){int spacing=rcSpacing(level);return (dimensions.xy+spacing-1)/spacing;}
int rcEntries(int level){ivec2 grid=rcGrid(level);int side=rcSide(level);return grid.x*grid.y*side*side;}
int rcBase(){return eye.w>0.0?15:13;}
int rcOffset(int level){int offset=rcBase(),capacity=dimensions.x*dimensions.y;for(int i=0;i<level;++i)offset+=(rcEntries(i)+capacity-1)/capacity;return offset;}
ivec3 rcAddress(int level,int index){int capacity=dimensions.x*dimensions.y;return ivec3(index%dimensions.x,(index/dimensions.x)%dimensions.y,rcOffset(level)+index/capacity);}
ivec2 rcAnchor(ivec2 cell,int level){return min(cell*rcSpacing(level)+rcSpacing(level)/2,dimensions.xy-1);}
vec3 rcDirection(int direction,int level){int side=rcSide(level);float z=1.0-2.0*(float(direction/side)+.5)/float(side),phi=2.0*M_PI*(float(direction%side)+.5)/float(side);float r=sqrt(max(1.0-z*z,0.0));return vec3(r*cos(phi),z,r*sin(phi));}
float rcBegin(int level){return level==0?0.0:level==1?2.0:8.0;}
float rcEnd(int level){return level==0?2.0:level==1?8.0:10000.0;}
vec3 rcShade(RaySurface surface,vec3 ray){
    vec3 value=vec3(0);
#if defined(PASS_PROBECASCADEBOUNCETRACE) || defined(PASS_PROBECASCADEBOUNCEMERGEFAR) || defined(PASS_PROBECASCADEBOUNCEMERGENEAR) || defined(PASS_PROBECASCADEBOUNCERESOLVE)
    Surface s=surface.s;if(surface.unlit||s.metal>=1.0||s.trans>=1.0)return value;
    vec4 clip=viewProjection*vec4(surface.position,1);if(clip.w<=0.0)return value;
    vec2 coordinate=(clip.xy/clip.w*.5+.5)*vec2(dimensions.xy)-.5;ivec2 base=ivec2(floor(coordinate));vec2 blend=fract(coordinate);
    vec3 irradiance=vec3(0);float total=0.0;
    float tolerance=clamp(length(surface.position-eye.xyz)*.004,.01,.15);
    for(int y=0;y<2;++y)for(int x=0;x<2;++x){
        ivec2 pixel=base+ivec2(x,y);if(any(lessThan(pixel,ivec2(0)))||any(greaterThanEqual(pixel,dimensions.xy)))continue;
        vec4 position=inputAt(pixel,0);if(position.a<=0.0||length(position.xyz-surface.position)>tolerance||dot(inputAt(pixel,2).xyz,surface.geometric)<.95)continue;
        vec4 cached=imageLoad(surfaces,ivec3(pixel,rcOffset(3)+1));if(cached.a<=0.0)continue;
        float weight=(x==0?1.0-blend.x:blend.x)*(y==0?1.0-blend.y:blend.y);irradiance+=cached.rgb*weight;total+=weight;
    }
    if(total>.1){vec3 F=Fresnel(s,max(dot(s.N,-ray),0.0));value+=(1.0-F)*(1.0-s.metal)*(1.0-s.trans)*(1.0-s.dt)*s.base*surface.ao*irradiance/total;}
#else
    value=shadeSurface(surface,ray,false);
#endif
    return value;
}
vec4 rcInterval(ivec2 pixel,vec3 direction,float start,float end){
    vec4 position=inputAt(pixel,0);if(position.a<=0.0)return vec4(0);
    vec3 geometric=SafeNormalize(inputAt(pixel,2).xyz);
    if(dot(geometric,direction)<=0.0)return vec4(0);
    float epsilon=max(.0002,length(position.xyz)*.000004);
    vec3 origin=position.xyz+geometric*epsilon;
    randomState=uint(pixel.x)+uint(pixel.y)*uint(dimensions.x)+0x735a2d97u;
    Hit hit;
    if(start>0.0&&trace(origin,direction,start,hit)){RaySurface surface=loadSurface(hit,origin,direction,.0001);return vec4(max(rcShade(surface,direction),vec3(0)),0);}
    origin+=direction*start;
    if(trace(origin,direction,end-start,hit)){
        RaySurface surface=loadSurface(hit,origin,direction,.0001);
        return vec4(max(rcShade(surface,direction),vec3(0)),0);
    }
#if defined(PASS_PROBECASCADEBOUNCETRACE) || defined(PASS_PROBECASCADEBOUNCERESOLVE)
    return vec4(0);
#else
    return end>=10000.0?vec4(environmentRadiance(direction,0.0),0):vec4(0,0,0,1);
#endif
}
bool rcCompatible(ivec2 receiver,ivec2 donor,float range){
    vec4 p=inputAt(receiver,0),q=inputAt(donor,0);if(p.a<=0.0||q.a<=0.0)return false;
    uint a=(uint(inputAt(receiver,2).a+.5)-1u)>>4u,b=(uint(inputAt(donor,2).a+.5)-1u)>>4u;
    vec3 n=inputAt(receiver,1).xyz,m=inputAt(donor,1).xyz,delta=q.xyz-p.xyz;
    return a==b&&dot(n,m)>.97&&abs(dot(n,delta))<max(.005,range*.005)&&length(delta)<=range;
}
vec4 rcParent(ivec2 pixel,int direction,int level){
    int parent=level+1,parentSide=rcSide(parent),side=rcSide(level),spacing=rcSpacing(parent);
    vec2 coordinates=(vec2(pixel)-vec2(spacing/2))/float(spacing);ivec2 cell=ivec2(floor(coordinates));vec2 blend=fract(coordinates);
    vec4 sum=vec4(0);float total=0.0;
    for(int y=0;y<2;++y)for(int x=0;x<2;++x){
        ivec2 c=cell+ivec2(x,y),grid=rcGrid(parent);if(any(lessThan(c,ivec2(0)))||any(greaterThanEqual(c,grid)))continue;
        ivec2 donor=rcAnchor(c,parent);if(!rcCompatible(pixel,donor,rcEnd(level)*.5))continue;
        float weight=(x==0?1.0-blend.x:blend.x)*(y==0?1.0-blend.y:blend.y);
        vec4 angular=vec4(0);
        for(int dy=0;dy<2;++dy)for(int dx=0;dx<2;++dx){
            int child=(direction/side*2+dy)*parentSide+direction%side*2+dx;
            int index=(c.y*grid.x+c.x)*parentSide*parentSide+child;
            angular+=imageLoad(surfaces,rcAddress(parent,index))*.25;
        }
        sum+=angular*weight;total+=weight;
    }
    if(total<.05)return rcInterval(pixel,rcDirection(direction,level),rcEnd(level),10000.0);
    return sum/total;
}
vec3 rcExact(ivec2 pixel){
    vec3 n=inputAt(pixel,1).xyz,result=vec3(0);
    for(int i=0;i<64;++i){vec3 direction=rcDirection(i,0);result+=rcInterval(pixel,direction,0.0,10000.0).rgb*max(dot(n,direction),0.0)*.0625;}
    return result;
}
void main(){
    ivec2 dispatch=ivec2(gl_GlobalInvocationID.xy);
    if(any(greaterThanEqual(dispatch,dimensions.xy)))return;
    int index=dispatch.y*dimensions.x+dispatch.x;
#if defined(PASS_PROBECASCADETRACE) || defined(PASS_PROBECASCADEBOUNCETRACE)
    int level=int(gl_GlobalInvocationID.z);if(level>=3||index>=rcEntries(level))return;
    int side=rcSide(level),directions=side*side,probe=index/directions;ivec2 grid=rcGrid(level),cell=ivec2(probe%grid.x,probe/grid.x);
    ivec2 pixel=rcAnchor(cell,level);vec3 direction=rcDirection(index%directions,level);
    #if defined(PASS_PROBECASCADEBOUNCETRACE)
    imageStore(surfaces,rcAddress(level,index),rcInterval(pixel,direction,0.0,10000.0));
#else
    imageStore(surfaces,rcAddress(level,index),rcInterval(pixel,direction,rcBegin(level),rcEnd(level)));
#endif
#elif defined(PASS_PROBECASCADEMERGEFAR) || defined(PASS_PROBECASCADEMERGENEAR) || defined(PASS_PROBECASCADEBOUNCEMERGEFAR) || defined(PASS_PROBECASCADEBOUNCEMERGENEAR)
#if defined(PASS_PROBECASCADEMERGEFAR) || defined(PASS_PROBECASCADEBOUNCEMERGEFAR)
    int level=1;
#else
    int level=0;
#endif
    if(index>=rcEntries(level))return;int side=rcSide(level),directions=side*side,probe=index/directions;ivec2 grid=rcGrid(level),cell=ivec2(probe%grid.x,probe/grid.x);
    vec4 near=imageLoad(surfaces,rcAddress(level,index));
    if(near.a>0.0){vec4 far=rcParent(rcAnchor(cell,level),index%directions,level);near=vec4(near.rgb+near.a*far.rgb,near.a*far.a);}
    imageStore(surfaces,rcAddress(level,index),near);
#elif defined(PASS_PROBECASCADEINTEGRATE) || defined(PASS_PROBECASCADEBOUNCEINTEGRATE)
    ivec2 grid=rcGrid(0);if(index>=grid.x*grid.y)return;
    ivec2 cell=ivec2(index%grid.x,index/grid.x),pixel=rcAnchor(cell,0);vec4 position=inputAt(pixel,0);vec3 value=vec3(0),normal=inputAt(pixel,1).xyz;
    if(position.a>0.0)for(int i=0;i<64;++i)value+=imageLoad(surfaces,rcAddress(0,index*64+i)).rgb*max(dot(normal,rcDirection(i,0)),0.0)*.0625;
#if defined(PASS_PROBECASCADEBOUNCEINTEGRATE)
    value+=imageLoad(surfaces,ivec3(dispatch,rcOffset(3))).rgb;
#endif
    imageStore(surfaces,ivec3(dispatch,rcOffset(3)),vec4(value,position.a>0.0?1.0:0.0));
#else
    ivec2 pixel=dispatch;vec4 position=inputAt(pixel,0);float visibility=inputAt(pixel,4).a;if(position.a<=0.0){imageStore(surfaces,ivec3(pixel,4),vec4(0));
#if defined(PASS_PROBECASCADERESOLVE)
        imageStore(surfaces,ivec3(pixel,rcOffset(3)+1),vec4(0));
#endif
        return;}
    vec2 coordinates=(vec2(pixel)-vec2(6))/12.0;ivec2 cell=ivec2(floor(coordinates));vec2 blend=fract(coordinates);vec3 color=vec3(0);float total=0.0;ivec2 grid=rcGrid(0);
    for(int y=0;y<2;++y)for(int x=0;x<2;++x){
        ivec2 c=cell+ivec2(x,y);if(any(lessThan(c,ivec2(0)))||any(greaterThanEqual(c,grid)))continue;
        ivec2 donor=rcAnchor(c,0);if(!rcCompatible(pixel,donor,2.0))continue;
        int probe=c.y*grid.x+c.x;vec4 value=imageLoad(surfaces,ivec3(probe%dimensions.x,probe/dimensions.x,rcOffset(3)));if(value.a<=0.0)continue;
        float weight=(x==0?1.0-blend.x:blend.x)*(y==0?1.0-blend.y:blend.y);color+=value.rgb*weight;total+=weight;
    }
    if(total<.05){color=rcExact(pixel);
#if defined(PASS_PROBECASCADEBOUNCERESOLVE)
        color+=imageLoad(surfaces,ivec3(pixel,rcOffset(3)+1)).rgb;
#endif
    }else color/=total;
    if(any(isnan(color))||any(isinf(color)))color=vec3(0);
    #if defined(PASS_PROBECASCADERESOLVE)
    imageStore(surfaces,ivec3(pixel,rcOffset(3)+1),vec4(max(color,vec3(0)),1));
#endif
    imageStore(surfaces,ivec3(pixel,4),vec4(max(color,vec3(0)),visibility));
    imageStore(surfaces,ivec3(pixel,layerIndex(6)),vec4(0));imageStore(surfaces,ivec3(pixel,layerIndex(7)),vec4(0,1,0,0));
#endif
}