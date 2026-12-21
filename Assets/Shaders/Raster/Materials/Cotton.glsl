// Irregular spun cotton. UV-locked yarns fade independently under minification.
float cottonNoise(vec2 p)
{
    vec2 cell=floor(p), f=fract(p);
    f=f*f*(3.-2.*f);
    vec4 h=fract(vec4(cell.x,cell.x+1.,cell.x,cell.x+1.)*.1031+
                 vec4(cell.yy,cell.yy+1.)*.11369);
    h=fract(h*(h+33.33)*(h+9.17));
    return mix(mix(h.x,h.y,f.x),mix(h.z,h.w,f.x),f.y)-.5;
}
void prepareFabric(inout Surface s,vec3 face,vec3 yarn)
{
    vec2 uv=MapUV(0);
    vec2 footprint=fwidth(uv);
    vec2 visible=1.-smoothstep(vec2(.36),vec2(1.25),footprint*124.);
    vec2 warp=vec2(cottonNoise(uv*vec2(7.,17.)),cottonNoise(uv*vec2(14.,6.)));
    vec2 p=uv+warp*.009;
    vec2 threads=vec2(cottonNoise(p*vec2(124.,21.)),cottonNoise(p*vec2(24.,124.)))*visible;
    float lint=cottonNoise(p*211.)*(1.-smoothstep(.6,1.8,max(footprint.x,footprint.y)*211.));
    float slub=dot(threads,vec2(.54,.39))+.45*lint;
    // Compress the deep, periodic pits of the original swatch without losing dye colour.
    if(hasBaseTexture)
        s.base*=.79/max(vec3(.4),mix(vec3(.77),SrgbToLinear(yarn),.91));
    vec2 edge=min(i.uv,1.-i.uv);
    float d=min(edge.x,edge.y);
    float px=max(.0001,fwidth(d));
    float seam=1.-smoothstep(.0004,.001+px,abs(d-.011));
    float fold=1.-smoothstep(.009,.014+px,d);
    s.base*=vec3(1.36,1.33,1.43)*(1.+slub+.11*(warp.x+warp.y)+.06*fold-.19*seam*.002/(px+.002));
    mat3 frame=TangentFrame(face,uv);
    vec3 fiberSlope=frame[0]*(threads.x+lint*.42)+frame[1]*(threads.y-lint*.3);
    s.N=SafeNormalize(mix(face,s.N,.12)+fiberSlope*normalScale*.59);
    s.r=clamp(s.r+.11*slub,.24,1.);
    s.sheen*=1.+.7*slub;
    s.f0=mix(vec3(.018),s.base,s.metal);
}
vec3 fabricDirect(Surface s,vec3 V,vec3 L)
{
    float nl=dot(s.N,L), nv=clamp(dot(s.N,V),0.,1.);
    float wrap=max(0.,(nl+.09)/1.09);
    float nap=pow(1.-nv,2.3)*(.7+1.6*s.sheenR);
    float retro=pow(max(dot(V,L),0.),5.)*s.r;
    return (s.base*(1.27+.24*retro)+s.sheen*nap)*wrap/M_PI;
}
vec3 fabricEnvironment(Surface s,vec3 V,vec3 diffuse,vec3 spec)
{
    float rim=pow(1.-clamp(dot(s.N,V),0.,1.),3.);
    return diffuse*(.41+.12*s.r+rim*.46)+spec*.29;
}
