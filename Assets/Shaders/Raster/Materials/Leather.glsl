// Dyed hide: recessed grain is darker and rougher than polished ridges.
void prepareFabric(inout Surface s,vec3 face,vec3 grain)
{
    // Reuse the base and normal samples at the material's UV scale.
    float ridge=smoothstep(.78,.99,grain.r);
    s.base*=vec3(3.08,4.05,3.22)*mix(.51,1.19,ridge);
    s.r=clamp(s.r+mix(.16,-.057,ridge),.13,.95);
    s.N=SafeNormalize(mix(face,s.N,.8));
    s.f0=mix(vec3(.046,.041,.037),s.base,s.metal);
}
vec3 fabricDirect(Surface s,vec3 V,vec3 L)
{
    float nl=max(dot(s.N,L),0.);
    vec3 H=SafeNormalize(V+L);
    vec3 F=Fresnel(s,max(0.,dot(H,V)));
    float broad=pow(max(0.,dot(s.N,H)),12.);
    return ((1.-F)*s.base*(.92-.4*s.metal)/M_PI+
        F*GgxSpecular(s,V,L,H)*.83+vec3(.043,.031,.023)*broad)*nl;
}
vec3 fabricEnvironment(Surface s,vec3 V,vec3 diffuse,vec3 spec)
{
    return diffuse*.63+spec*vec3(1.,.93,.84);
}
