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
    mat4 gelFrame=jellyFromWorld;
    if(gelGpuFrame)gelFrame=mat4(texelFetch(softPositions,3174),texelFetch(softPositions,3175),
                                 texelFetch(softPositions,3176),texelFetch(softPositions,3177));
    vec3 local=(gelFrame*vec4(p,1)).xyz;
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
    vec3 inner=mat3(gelFrame)*ray;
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
