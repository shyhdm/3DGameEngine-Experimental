// World-space diffuse probes. Each probe stores 9 SH coefficients, 64
// directional distance moments and validity/age. Banks never alias; a lower
// bounce layer is complete before the next layer reads it.
layout(std430,set=0,binding=5) buffer DDGIProbes {vec4 ddgiData[];};
layout(push_constant) uniform DDGIDispatch {int ddgiBounceLayer;};
const int DDGI_RAYS=64,DDGI_STRIDE=74;
int ddgiCount(){return ddgiCounts.x*ddgiCounts.y*ddgiCounts.z;}
int ddgiLayers(){return clamp(int(material.y),1,4);}
int ddgiBank(){return timing.z;}
int ddgiAddress(int probe,int layer,int bank){return ((bank*ddgiLayers()+layer)*ddgiCount()+probe)*DDGI_STRIDE;}
ivec3 ddgiCell(int index){return ivec3(index%ddgiCounts.x,(index/ddgiCounts.x)%ddgiCounts.y,index/(ddgiCounts.x*ddgiCounts.y));}
int ddgiIndex(ivec3 cell){return (cell.z*ddgiCounts.y+cell.y)*ddgiCounts.x+cell.x;}
vec3 ddgiPosition(int index){return ddgiOrigin.xyz+vec3(ddgiCell(index))*ddgiOptions.x;}
float ddgiBasis(int i,vec3 d){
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
vec2 ddgiDistanceMoments(int address,vec3 direction){
    float phi=atan(direction.y,direction.x)/(2.0*M_PI);if(phi<0.0)phi+=1.0;
    vec2 uv=vec2(phi,(1.0-direction.z)*.5)*8.0-.5;
    ivec2 base=ivec2(floor(uv));vec2 blend=fract(uv),value=vec2(0);
    for(int y=0;y<2;++y)for(int x=0;x<2;++x){
        ivec2 q=ivec2((base.x+x+8)%8,clamp(base.y+y,0,7));
        float w=(x==0?1.0-blend.x:blend.x)*(y==0?1.0-blend.y:blend.y);
        value+=ddgiData[address+9+q.y*8+q.x].xy*w;
    }
    return value;
}
vec3 ddgiIrradiance(vec3 position,vec3 normal,int layer,int bank,out float support){
    support=0.0;vec3 sum=vec3(0);
    vec3 receiver=position+normal*min(.1,ddgiOptions.x*.05);
    vec3 coordinate=(receiver-ddgiOrigin.xyz)/ddgiOptions.x;
    // Outside the finite volume, explicitly trace fallback instead of stretching
    // edge probes across the rest of the scene.
    if(any(lessThan(coordinate,vec3(0)))||any(greaterThan(coordinate,vec3(ddgiCounts.xyz-1))))return sum;
    ivec3 cell=min(ivec3(floor(coordinate)),ddgiCounts.xyz-2);vec3 blend=coordinate-vec3(cell);
    for(int z=0;z<2;++z)for(int y=0;y<2;++y)for(int x=0;x<2;++x){
        int index=ddgiIndex(cell+ivec3(x,y,z)),address=ddgiAddress(index,layer,bank);
        if(ddgiData[address+73].x<.5)continue;
        vec3 delta=receiver-ddgiPosition(index);float distance=length(delta);
        vec3 direction=distance>1e-5?delta/distance:normal;
        vec2 moments=ddgiDistanceMoments(address,direction);
        float variance=max(moments.y-moments.x*moments.x,.0001*ddgiOptions.x*ddgiOptions.x);
        float difference=max(distance-moments.x,0.0);
        float visibility=variance/(variance+difference*difference);visibility=visibility*visibility*visibility;
        float weight=(x==0?1.0-blend.x:blend.x)*(y==0?1.0-blend.y:blend.y)*(z==0?1.0-blend.z:blend.z);
        weight*=visibility*max(.05,pow(max(dot(normal,-direction)*.5+.5,0.0),2.0));
        vec3 radiance=vec3(0);
        for(int k=0;k<9;++k){float convolution=k==0?1.0:k<4?2.0/3.0:.25;radiance+=ddgiData[address+k].rgb*ddgiBasis(k,normal)*convolution;}
        sum+=max(radiance,vec3(0))*weight;support+=weight;
    }
    return support>.0001?sum/support:vec3(0);
}
#if defined(PASS_DDGIUPDATE)
shared vec3 ddgiDirections[64],ddgiRadiance[64];
shared uint ddgiBackfaces[64];
void main(){
    int count=ddgiCount(),budget=clamp(ddgiCounts.w,1,count);
    if(material.z>.5||ddgiOptions.z<.5)budget=count;
    int localProbe=int(gl_WorkGroupID.x);if(localProbe>=budget)return;
    int cycle=(count+budget-1)/budget;
    int probe=(timing.x%cycle)*budget+localProbe;if(probe>=count)return;
    int lane=int(gl_LocalInvocationIndex),address=ddgiAddress(probe,ddgiBounceLayer,ddgiBank());
    int previous=ddgiAddress(probe,ddgiBounceLayer,1-ddgiBank());
    randomState=uint(probe)*73856093u+uint(lane)*19349663u+uint(timing.x)*9781u+1u;
    float phi=2.0*M_PI*(float(lane%8)+randomFloat())/8.0;
    float z=1.0-2.0*(float(lane/8)+randomFloat())/8.0,r=sqrt(max(1.0-z*z,0.0));
    vec3 direction=vec3(r*cos(phi),r*sin(phi),z),origin=ddgiPosition(probe),value=vec3(0);
    float maximum=max(ddgiOptions.x*8.0,1.0),distance=maximum;uint backface=0u;Hit hit;
    if(trace(origin,direction,10000.0,hit)){
        distance=min(hit.t,maximum);RaySurface surface=loadSurface(hit,origin,direction,.001);
        if(!surface.front)backface=1u;
        else if(surface.unlit)value=surface.s.base+surface.emission;
        else{
            vec2 probability;value=surface.emission+neeLight(surface,-direction,false,false,probability);
            if(ddgiBounceLayer>0){
                float support;vec3 previousBounce=ddgiIrradiance(surface.position,surface.s.N,ddgiBounceLayer-1,ddgiBank(),support);
                value+=surface.s.base*(1.0-surface.s.metal)*(1.0-surface.s.trans)*previousBounce;
            }
        }
    }else value=environmentRadiance(direction,0.0);
    if(any(isnan(value))||any(isinf(value)))value=vec3(0);
    ddgiDirections[lane]=direction;ddgiRadiance[lane]=max(value,vec3(0));ddgiBackfaces[lane]=backface;
    float history=ddgiOptions.z>.5&&material.z<.5&&ddgiData[previous+73].y>0.0?ddgiOptions.y:0.0;
    vec2 moments=vec2(distance,distance*distance);
    ddgiData[address+9+lane]=vec4(mix(moments,ddgiData[previous+9+lane].xy,history),0,0);
    barrier();
    if(lane<9){vec3 coefficients=vec3(0);for(int i=0;i<64;++i)coefficients+=ddgiRadiance[i]*ddgiBasis(lane,ddgiDirections[i])*(4.0*M_PI/64.0);
        ddgiData[address+lane]=vec4(mix(coefficients,ddgiData[previous+lane].rgb,history),0);}
    if(lane==0){uint backfaces=0u;for(int i=0;i<64;++i)backfaces+=ddgiBackfaces[i];
        ddgiData[address+73]=vec4(backfaces<=16u?1.0:0.0,min(ddgiData[previous+73].y+1.0,1024.0),0,0);}
}
#else
void main(){
    ivec2 pixel=ivec2(gl_GlobalInvocationID.xy);if(any(greaterThanEqual(pixel,dimensions.xy)))return;
    vec4 position=inputAt(pixel,0);float support=0.0;vec3 value=vec3(0);float fallback=0.0;
    uint flags=uint(inputAt(pixel,2).a+.5)-1u;
    if(position.a>0.0&&(flags&2u)==0u){
        value=ddgiIrradiance(position.xyz,SafeNormalize(inputAt(pixel,1).xyz),ddgiLayers()-1,ddgiBank(),support);
        if(support<=.0001){
            fallback=1.0;vec4 r,l,t,reservoir,weights;
            evaluateRays(pixel,dimensions.xy,r,l,t,reservoir,weights);value=l.rgb;
        }
    }
    imageStore(surfaces,ivec3(pixel,4),vec4(value,inputAt(pixel,4).a));
    imageStore(surfaces,ivec3(pixel,layerIndex(6)),vec4(0));
    imageStore(surfaces,ivec3(pixel,layerIndex(7)),vec4(0,1,fallback,support));
}
#endif
