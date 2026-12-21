// Satin warp and weft. Keep the long reflection independent of the thread normal.
void prepareFabric(inout Surface s,vec3 face,vec3 yarn)
{
    // Break up the satin lobe at thread scale, fading below a pixel.
    vec2 uv=MapUV(0);
    float filament=texture(baseTexture,uv*mat2(.37,-.94,.94,.37)).r;
    float variation=hasBaseTexture?clamp((filament-.945)*9.,-.18,.18):0.;
    s.N=SafeNormalize(mix(face,s.N,.12));
    s.T=SafeNormalize(s.T-dot(s.T,s.N)*s.N);
    s.B=cross(s.N,s.T);
    s.base*=vec3(.46,.25,.34)*(1.+variation);
    s.f0=mix(vec3(.035),s.base,s.metal);
    s.r=clamp(s.r+.014+variation*.35,.16,.92);
    s.aniso*=.83;
}
float satinBand(vec2 h,vec2 width)
{
    vec2 slope=h/width;
    float d=1.0+dot(slope,slope);
    return 1.0/(d*d);
}
vec3 silkTint(Surface s)
{
    return mix(vec3(1),s.base/max(.01,max(s.base.r,max(s.base.g,s.base.b))),.935);
}
vec3 fabricDirect(Surface s,vec3 V,vec3 L)
{
    float nl=max(dot(s.N,L),0.0),nv=max(dot(s.N,V),0.0);
    vec3 H=SafeNormalize(V+L);
    vec2 h=vec2(dot(s.T,H),dot(s.B,H));
    float r=.048+.34*s.r;
    vec2 width=mix(vec2(r),vec2(.52,r*.55),s.aniso);
    float warp=satinBand(h,width);
    float weft=satinBand(h.yx,width*1.55);
    float facing=smoothstep(.04,.48,dot(s.N,H));
    vec3 shine=mix(silkTint(s),vec3(1),.095*warp*warp);
    vec3 glint=shine*(warp+.38*weft)*facing*(1.52-1.1*s.r);
    return (s.base*(.52+.48*nv)/M_PI+glint)*nl;
}
vec3 fabricEnvironment(Surface s,vec3 V,vec3 diffuse,vec3 spec)
{
    float nv=clamp(dot(s.N,V),0.,1.);
    float edge=pow(1.-nv,2.);
    float ribbon=pow(max(0.,1.-sq(dot(s.T,V))),5.);
    vec3 tint=silkTint(s);
    return diffuse*(.26+.15*nv)+spec*tint*(.28+.93*ribbon)+
        tint*dot(diffuse,vec3(.65,.26,.09))*(1.3*edge+.11*ribbon);
}
