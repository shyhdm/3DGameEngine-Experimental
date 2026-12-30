// Planes are local. Directions and interface angles stay in world space:
// the local ray parameter is world distance even under non-uniform scale.
uniform int diamondCount=0;
uniform vec4 diamondPlanes[80];
uniform mat4 diamondInverse;
uniform bool instanced;
flat in mat4 gemWorldToLocal;
vec3 diamondAbsorption(vec3 value,float distance)
{
    if(instanceFactors.x<=0.0)return Absorption(value,distance);
    return instanceExtra.w>0.0?value*pow(clamp(instanceExtra.rgb,vec3(0.000001),vec3(1)),vec3(distance/instanceExtra.w)):value;
}
vec3 diamondSky(vec3 ray,vec3 L)
{
    float polish=instanceFactors.x>0.0?instanceBase.w:roughness;
    vec3 sky=hasEnvironmentMap?textureLod(environmentSpecular,ray,polish*environmentMaxLod).rgb*
        max(environmentStrength,0.0):EnvironmentColor(ray.y);
    float sun=pow(clamp(dot(ray,L),0.0,1.0),mix(1200.0,120.0,clamp(polish*6.0,0.0,1.0)));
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
    // The hull intersection supplies physical travel, independent of nominal glass thickness.
    float scale=instanceFactors.x>0.0?instanceFactors.w:thicknessScale;
    if(!ShellUV(exitPoint+ray*max(.12,scale*.58),uv))return env;
    float depth=textureLod(sceneDepth,uv,0.0).r;
    if(depth>=1.0||depth<=gl_FragCoord.z)return env;
    float border=min(min(uv.x,uv.y),min(1.0-uv.x,1.0-uv.y));
    vec3 receiver=InverseDisplay(textureLod(sceneColor,uv,0.0).rgb);
    return mix(env,receiver,.64*smoothstep(0.0,.055,border));
}
// Negative diamondCount stores the texel count of a fractured shell.
uniform sampler2D diamondTree;
vec4 gemFetch(int i){return texelFetch(diamondTree,ivec2(i&511,i>>9),0);}
float gemExitTriangle(vec3 origin,vec3 d,out vec3 normal){
    vec3 inv=mix(vec3(-1),vec3(1),greaterThanEqual(d,vec3(0)))/max(abs(d),vec3(1e-15));
    float best=1e30;
    normal=vec3(0);
    for(int i=0;i< -diamondCount;){
        vec4 lo=gemFetch(i),hi=gemFetch(i+1);
        vec3 a=(lo.xyz-origin)*inv,b=(hi.xyz-origin)*inv;
        vec3 nearT=min(a,b),farT=max(a,b);
        float front=max(0.0,max(nearT.x,max(nearT.y,nearT.z)));
        float back=min(best,min(farT.x,min(farT.y,farT.z)));
        if(front>back+1e-6){i=int(lo.w);continue;}
        i+=2;
        for(int j=0;j<int(hi.w);++j,i+=3){
            vec3 q=origin-gemFetch(i).xyz,e=gemFetch(i+1).xyz,f=gemFetch(i+2).xyz;
            vec3 n=cross(e,f);
            float denom=dot(n,d);
            if(denom<=1e-14)continue;
            float t=-dot(n,q)/denom;
            if(t<=1e-6||t>=best)continue;
            vec3 k=cross(q,d);
            vec2 uv=vec2(-dot(k,f),dot(k,e))/denom;
            if(min(uv.x,uv.y)>=-1e-5&&uv.x+uv.y<=1.00001){best=t;normal=n;}
        }
    }
    return best;
}
float diamondPath(vec3 N,vec3 V,vec3 L,int channel,float eta)
{
    vec3 ray=refract(-V,N,1.0/eta);
    mat4 worldToGem=instanced?gemWorldToLocal:diamondInverse;
    vec3 origin=(worldToGem*vec4(i.worldPosition,1)).xyz;
    vec3 world=i.worldPosition;
    float travel=0.0;
    for(int bounce=0;bounce<8;++bounce){
        vec3 d=mat3(worldToGem)*ray;
        float best;
        vec3 exitNormal;
        if(diamondCount<0){
            best=gemExitTriangle(origin,d,exitNormal);
            if(best>=1e29)break;
        }else{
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
        best=1.0/invBest;
        exitNormal=diamondPlanes[hit].xyz;
        }
        travel+=best;
        world+=ray*best;
        origin+=d*best;
        vec3 inward=-normalize(transpose(mat3(worldToGem))*exitNormal);
        vec3 outgoing=refract(ray,inward,eta);
        if(dot(outgoing,outgoing)>.00001){
            float f0=(eta-1.0)/(eta+1.0);
            float F=F_Schlick(f0*f0,max(dot(outgoing,-inward),0.0));
            vec3 value=mix(diamondExit(world,outgoing,L),diamondSky(reflect(ray,inward),L),F);
            return diamondAbsorption(value,travel)[channel];
        }
        ray=reflect(ray,inward);
    }
    return diamondAbsorption(diamondSky(ray,L),travel)[channel];
}
vec3 diamondRadiance(vec3 N,vec3 V,vec3 L,vec3 tint)
{
    float indexD=instanceFactors.x>0.0?instanceFactors.x:ior;
    float spread=instanceFactors.x>0.0?instanceFactors.y:dispersion;
    vec3 inner;
    for(int c=0;c<3;++c)inner[c]=diamondPath(N,V,L,c,SpectralIor(indexD,spread,c));
    vec3 reflection=diamondSky(reflect(-V,N),L);
    float f0=(indexD-1.0)/(indexD+1.0);
    float F=F_Schlick(f0*f0,max(dot(N,V),0.0));
    return mix(inner*tint,reflection,F);
}
