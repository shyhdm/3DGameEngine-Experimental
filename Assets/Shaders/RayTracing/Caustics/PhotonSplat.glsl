// Frisvad et al. 2014, Photon Differential Splatting, Eq. 4, 10-12.
uniform sampler2D photonPosition,photonNormal,photonFlux,photonDu,photonDv;
uniform sampler2DArray guides;
uniform mat4 viewProjection;
uniform int photonResolution,guideBank,photonGrid;
uniform bool packedSpectrum=false;
uniform vec2 guideSize,viewport;
uniform float strength,maxDistance;
#if defined(VERTEX_SHADER)
flat out vec3 position,normal,power,mapU,mapV;
flat out float inverseArea;
// Sikachev, Tisevich & Ignatenko 2008 section 5: interpolate neighboring
// wavelength paths and integrate their power by additive blending. Use Cauchy's
// 1/lambda^2 coordinate; only locally planar, matching receivers may interpolate.
float photonWavelength(int band){return .420+float(band)*(.280/6.0);}
vec3 photonSpectralWeight(int band){
    const vec3 weights[7]=vec3[7](vec3(0.044924242,-0.045622470,0.345080309),
        vec3(-0.043423930,-0.005160838,0.755525718),
        vec3(-0.308088940,0.478781167,0.010539895),
        vec3(0.156987347,0.585303221,-0.081473483),
        vec3(0.916528502,0.010785708,-0.026541927),
        vec3(0.228833932,-0.025297266,-0.002851059),
        vec3(0.004238847,0.001210478,-0.000279454));
    return weights[clamp(band,0,6)];
}

float photonCoordinate(int band){float l=photonWavelength(band);return 1.0/(l*l);}
void readPhoton(int index,out vec4 p,out vec4 n,out vec4 f,out vec3 u,out vec3 v){
    ivec2 cell=ivec2(index%photonResolution,index/photonResolution);
    p=texelFetch(photonPosition,cell,0);n=texelFetch(photonNormal,cell,0);f=texelFetch(photonFlux,cell,0);
    u=texelFetch(photonDu,cell,0).xyz*.5;v=texelFetch(photonDv,cell,0).xyz*.5;
}
void widenSpectralFootprint(vec3 delta,vec3 n,inout vec3 u,inout vec3 v){
    float determinant=dot(u,cross(v,n));if(abs(determinant)<1e-12)return;
    vec2 k=vec2(dot(cross(v,n),delta),dot(cross(n,u),delta))/determinant;
    if(dot(k,k)>256.0)return;
    // Silverman covariance (u*u^T+v*v^T)/8 plus wavelength-bin d*d^T/12.
    k*=sqrt(2.0/3.0);
    float a=sqrt(1.0+k.x*k.x),b=k.x*k.y/a,c=sqrt(max(1.0+k.y*k.y-b*b,1.0));
    u=u*a+v*b;v*=c;
}
void spectralPhoton(int instance,out vec4 center,out vec4 receiver,out vec4 energy,out vec3 u,out vec3 v){
    int emitter=instance/7,band=instance%7,lo=band<3?0:1,hi=lo+1;
    vec4 p0,n0,f0,p1,n1,f1;vec3 u0,v0,u1,v1;
    readPhoton(emitter*3+lo,p0,n0,f0,u0,v0);readPhoton(emitter*3+hi,p1,n1,f1,u1,v1);
    float c0=photonCoordinate(lo*3),c1=photonCoordinate(hi*3),t=clamp((photonCoordinate(band)-c0)/(c1-c0),0.0,1.0);
    bool matching=p0.w>.5&&p1.w==p0.w&&dot(n0.xyz,n1.xyz)>.98&&abs(dot(p1.xyz-p0.xyz,n0.xyz))<.002&&abs(dot(p1.xyz-p0.xyz,n1.xyz))<.002;
    center=vec4(0);receiver=vec4(0);energy=vec4(0);u=vec3(0);v=vec3(0);
    if(t<1e-5){center=p0;receiver=n0;energy=f0;u=u0;v=v0;}
    else if(t>1.0-1e-5){center=p1;receiver=n1;energy=f1;u=u1;v=v1;}
    else{if(!matching)return;center=vec4(mix(p0.xyz,p1.xyz,t),p0.w);receiver=vec4(normalize(mix(n0.xyz,n1.xyz,t)),mix(n0.w,n1.w,t));energy=mix(f0,f1,t);u=mix(u0,u1,t);v=mix(v0,v1,t);}
    energy.rgb*=photonSpectralWeight(band);
    if(matching){float bin=band==0?photonCoordinate(1)-photonCoordinate(0):band==6?photonCoordinate(6)-photonCoordinate(5):(photonCoordinate(band+1)-photonCoordinate(band-1))*.5;
        widenSpectralFootprint((p1.xyz-p0.xyz)*(bin/(c1-c0)),receiver.xyz,u,v);}
}
void main(){
    vec4 center,energy,receiver;vec3 u,v;
    if(packedSpectrum)spectralPhoton(gl_InstanceID,center,receiver,energy,u,v);
    else readPhoton(gl_InstanceID,center,receiver,energy,u,v);
    position=center.xyz;normal=receiver.xyz;power=energy.rgb;
    float determinant=dot(u,cross(v,normal)),area=3.141592654*length(cross(u,v));
    inverseArea=0.0;mapU=vec3(0);mapV=vec3(0);
    if(center.w<.5||energy.w<.5||abs(determinant)<1e-12||area<1e-12||any(isnan(u))||any(isinf(u))||any(isnan(v))||any(isinf(v))){gl_Position=vec4(2,2,2,1);return;}
    // Eq. 12: top two rows of the inverse footprint basis. Degenerate
    // footprints are discarded as prescribed in section 3.3, never clamped.
    mapU=cross(v,normal)/determinant;mapV=cross(normal,u)/determinant;inverseArea=1.0/area;
    power*=1.0-smoothstep(maxDistance*.65,maxDistance,receiver.w);
    const vec2 corners[6]=vec2[6](vec2(-1,-1),vec2(1,-1),vec2(1,1),vec2(-1,-1),vec2(1,1),vec2(-1,1));
    vec2 q=corners[gl_VertexID];gl_Position=viewProjection*vec4(position+u*q.x+v*q.y,1);
}
#endif
#if defined(FRAGMENT_SHADER)
flat in vec3 position,normal,power,mapU,mapV;
flat in float inverseArea;
layout(location=0) out vec4 outputColor;
void main(){
    if(inverseArea<=0.0)discard;
    ivec2 p=clamp(ivec2(gl_FragCoord.xy*guideSize/viewport),ivec2(0),ivec2(guideSize)-1);
    vec4 receiver=texelFetch(guides,ivec3(p,guideBank*6),0);if(receiver.w<=0.0)discard;
    vec3 n=texelFetch(guides,ivec3(p,guideBank*6+2),0).xyz,delta=receiver.xyz-position;
    // Section 3.3 normal-distance rejection prevents cross-surface leakage.
    if(abs(dot(delta,normal))>.002||dot(normal,normalize(n))<.8)discard;
    vec2 q=vec2(dot(mapU,delta),dot(mapV,delta));float r2=dot(q,q);if(r2>=1.0)discard;
    // Eq. 10-11: pi*K*Ep, Ep=Phi/Ap, K=3/pi*(1-r^2)^2.
    // This output is irradiance; the receiving material applies its BRDF.
    float weight=1.0-r2;outputColor=vec4(power*(3.0*weight*weight*inverseArea)*strength,0);
}
#endif
