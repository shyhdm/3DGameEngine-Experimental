#if defined(VERTEX_SHADER)
void main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);gl_Position=vec4(p*2.0-1.0,0,1);}
#endif
#if defined(FRAGMENT_SHADER)
uniform sampler2DArray surfaces,history,colorImage;
uniform int guideBank,stepWidth;
uniform bool historyValid,cameraMoving,lightingMoving;
uniform usamplerBuffer shadowMotionData;
uniform vec3 shadowSunDirection;
uniform mat4 previousVP;
uniform vec2 viewport;
layout(location=0) out vec4 first;
layout(location=1) out vec4 second;
vec4 guide(ivec2 p,int layer){return texelFetch(surfaces,ivec3(p,guideBank*6+layer),0);}
vec3 unpackShadow(float value){uint q=uint(value);return vec3(q&255u,(q>>8)&255u,(q>>16)&255u)/255.0;}
float packShadow(vec3 value){uvec3 q=uvec3(clamp(value,0.0,1.0)*255.0+.5);return float(q.x|(q.y<<8)|(q.z<<16));}
vec3 decoded(sampler2DArray image,ivec2 p,int group,int offset){return unpackShadow(texelFetch(image,ivec3(p,offset+group/3),0)[group%3]);}
float toleranceAt(vec3 position){return max(length(dFdx(position))+length(dFdy(position)),.0001);}

vec4 shadowData(int index){return uintBitsToFloat(texelFetch(shadowMotionData,index));}
// Slab intersection handles parallel rays explicitly, avoiding 0 * infinity.
bool shadowRayBox(vec3 origin,vec3 direction,float reach,vec3 low,vec3 high){
    float begin=0.0,end=reach;
    for(int axis=0;axis<3;++axis){
        if(direction[axis]==0.0){if(origin[axis]<low[axis]||origin[axis]>high[axis])return false;}
        else {float a=(low[axis]-origin[axis])/direction[axis],b=(high[axis]-origin[axis])/direction[axis];begin=max(begin,min(a,b));end=min(end,max(a,b));if(begin>end)return false;}
    }
    return true;
}
bool shadowMotionAffected(vec3 position){
    int regions=clamp(int(shadowData(70).x),0,12);if(regions==0)return false;
    int lights=clamp(int(texelFetch(shadowMotionData,0).x),0,16);
    float sunLength=length(shadowSunDirection);vec3 sunRay=shadowSunDirection/max(sunLength,.000001);
    for(int region=0;region<regions;++region){
        vec3 low=shadowData(71+region*2).xyz,high=shadowData(72+region*2).xyz;
        // Cover the whole solar disk, not just its center ray. For local disk
        // lights, expanding by the disk radius covers every sampled segment.
        float solarPadding=(distance(position,(low+high)*.5)+length(high-low)*.5)*max(shadowData(3).x,0.0);
        if(sunLength>0.0&&shadowRayBox(position,sunRay,10000.0,low-vec3(solarPadding),high+vec3(solarPadding)))return true;
        for(int light=0;light<lights;++light){
            vec4 source=shadowData(4+light*4);vec3 delta=source.xyz-position;float reach=length(delta);
            float radius=max(shadowData(7+light*4).z,0.0);
            if(source.w>0.0&&reach>=source.w)continue;
            if(shadowRayBox(position,delta/max(reach,.000001),reach,low-vec3(radius),high+vec3(radius)))return true;
        }
    }
    return false;
}

void main(){
    ivec2 p=ivec2(gl_FragCoord.xy),size=ivec2(viewport);vec4 position=guide(p,0),normal=guide(p,1);first=vec4(0);second=vec4(0);if(position.a<=0.0)return;
    float tolerance=toleranceAt(position.xyz),age=1.0;vec3 result[6];
#if defined(PASS_TEMPORAL)
    vec4 projected=previousVP*vec4(position.xyz,1);vec2 uv=projected.xy/max(projected.w,1e-20)*.5+.5;
    ivec2 oldPixel=ivec2(uv*viewport);bool reuse=historyValid&&projected.w>0.0&&all(greaterThanEqual(oldPixel,ivec2(0)))&&all(lessThan(oldPixel,size));
    if(reuse){vec4 oldPosition=texelFetch(surfaces,ivec3(oldPixel,(1-guideBank)*6),0),oldNormal=texelFetch(surfaces,ivec3(oldPixel,(1-guideBank)*6+1),0);reuse=oldPosition.a==position.a&&dot(texelFetch(surfaces,ivec3(oldPixel,(1-guideBank)*6+2),0).xyz,guide(p,2).xyz)>.95&&distance(oldPosition.xyz,position.xyz)<tolerance*2.0&&dot(oldNormal.xyz,normal.xyz)>.95&&texelFetch(history,ivec3(oldPixel,1),0).w>0;}
    // Receiver reprojection alone cannot detect a moving off-screen caster.
    // Reject only receivers in its swept shadow footprint; others keep history.
    if(reuse&&shadowMotionAffected(position.xyz))reuse=false;
    if(reuse)age=min(texelFetch(history,ivec3(oldPixel,0),0).w+1.0,lightingMoving?4.0:cameraMoving?8.0:24.0);
    // Clip each light's visibility independently. A light can move a shadow
    // across a stationary wall even when reprojection still matches perfectly.
    vec3 mean[6],square[6];float count=0.0;
    if(reuse&&(lightingMoving||cameraMoving)){
        for(int group=0;group<6;++group){mean[group]=vec3(0);square[group]=vec3(0);}
        for(int y=-1;y<=1;++y)for(int x=-1;x<=1;++x){
            ivec2 q=p+ivec2(x,y);if(any(lessThan(q,ivec2(0)))||any(greaterThanEqual(q,size)))continue;
            vec4 other=guide(q,0),n=guide(q,1);
            if(other.a!=position.a||dot(n.xyz,normal.xyz)<.95||dot(guide(q,2).xyz,guide(p,2).xyz)<.95
                ||abs(dot(guide(p,2).xyz,other.xyz-position.xyz))>max(tolerance*.5,.0001))continue;
            ++count;
            for(int group=0;group<6;++group){vec3 value=decoded(surfaces,q,group,13);mean[group]+=value;square[group]+=value*value;}
        }
    }
    for(int group=0;group<6;++group){
        vec3 current=decoded(surfaces,p,group,13);result[group]=current;
        if(reuse){
            vec3 old=decoded(history,oldPixel,group,0);
            if(lightingMoving||cameraMoving){
                vec3 center=mean[group]/max(count,1.0);
                vec3 deviation=sqrt(max(square[group]/max(count,1.0)-center*center,vec3(0)));
                // A narrow allowance avoids rejecting small sample fluctuations;
                // coherent shadow edges immediately exclude obsolete visibility.
                vec3 extent=max(deviation*1.5,vec3(2.0/255.0));
                old=clamp(old,max(center-extent,vec3(0)),min(center+extent,vec3(1)));
            }
            result[group]=mix(old,current,1.0/age);
        }
    }
#else
    vec3 sum[6];for(int group=0;group<6;++group)sum[group]=vec3(0);float total=0.0;
    for(int y=-1;y<=1;++y)for(int x=-1;x<=1;++x){ivec2 q=p+ivec2(x,y)*stepWidth;if(any(lessThan(q,ivec2(0)))||any(greaterThanEqual(q,size)))continue;
        vec4 other=guide(q,0),n=guide(q,1);if(other.a<=0.0||dot(n.xyz,normal.xyz)<.95||dot(guide(q,2).xyz,guide(p,2).xyz)<.95)continue;
        float weight=exp(-float(x*x+y*y)*.7)*exp(-abs(dot(guide(p,2).xyz,other.xyz-position.xyz))/max(tolerance*.25,.0001));total+=weight;for(int group=0;group<6;++group)sum[group]+=decoded(colorImage,q,group,0)*weight;
    }
    for(int group=0;group<6;++group)result[group]=total>0.0?sum[group]/total:decoded(colorImage,p,group,0);
#endif
    first=vec4(packShadow(result[0]),packShadow(result[1]),packShadow(result[2]),age);second=vec4(packShadow(result[3]),packShadow(result[4]),packShadow(result[5]),1);
}
#endif
