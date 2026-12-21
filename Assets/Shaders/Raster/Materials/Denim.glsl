// Indigo warp, exposed light weft and a UV-locked double seam.
void prepareFabric(inout Surface s,vec3 face,vec3 yarn)
{
    vec2 edge=min(i.uv,1.-i.uv);
    float d=min(edge.x,edge.y);
    float u=edge.x<edge.y?i.uv.y:i.uv.x;
    float px=max(fwidth(d),.00001);
    float phase=dot(MapUV(0),vec2(31.,-20.));
    float twill=cos(6.2831853*phase)*(1.-smoothstep(.15,.55,fwidth(phase)));
    // Dotted weft showing between diagonal warp ribs.
    float fleck=hasBaseTexture?texture(baseTexture,MapUV(0)*mat2(.47,.73,-.73,.47)).r-.79:0.;
    float wear=smoothstep(.78,1.,yarn.r+.11*twill+fleck*.62);
    s.base*=vec3(1.36,1.14,.89)*(1.+.27*twill);
    s.base+=vec3(.28,.29,.29)*wear;
    float hem=smoothstep(.0,.013,d);
    s.base*=.62+.38*hem;
    float seam=min(abs(d-.012),abs(d-.019));
    float thread=1.-smoothstep(.0007,.0012+px,seam);
    float stitches=smoothstep(-.77,-.31,cos(6.2831853*u*84.));
    thread*=mix(stitches,.72,smoothstep(.2,.5,fwidth(u)*84.))*.0016/(.0016+px);
    s.base=mix(s.base,vec3(.66,.31,.085),thread);
    s.N=SafeNormalize(mix(face,s.N,.73));
    s.r=clamp(s.r+.12*wear,.18,1.);
    s.f0=mix(vec3(.025),s.base,s.metal);
}
vec3 fabricDirect(Surface s,vec3 V,vec3 L)
{
    float nl=max(dot(s.N,L),0.),nv=clamp(dot(s.N,V),0.,1.);
    vec3 H=SafeNormalize(V+L);
    float pile=pow(1.-nv,3.)*(.65+.92*s.sheenR);
    return ((s.base+s.sheen*pile)/M_PI+GgxSpecular(s,V,L,H)*s.f0*.45)*nl;
}
vec3 fabricEnvironment(Surface s,vec3 V,vec3 diffuse,vec3 spec)
{
    return diffuse*.77+spec*.58;
}
