void applyAnisotropy(inout Surface s,vec3 N)
{
    vec3 anisoMap=hasMap[13]?texture(anisotropyTexture,MapUV(13)).rgb:vec3(1,0.5,1);
    s.aniso=clamp(anisotropy*anisoMap.b,0.0,1.0);
    vec2 anisoDirection=anisoMap.rg*2.0-1.0;
    anisoDirection=dot(anisoDirection,anisoDirection)>0.000001?normalize(anisoDirection):vec2(1,0);
    float c=cos(anisotropyRotation),sn=sin(anisotropyRotation);
    anisoDirection=mat2(c,sn,-sn,c)*anisoDirection;
    mat3 frame=TangentFrame(N,hasMap[13]?MapUV(13):i.uv);
    s.T=SafeNormalize(frame[0]*anisoDirection.x+frame[1]*anisoDirection.y);
    s.B=SafeNormalize(cross(N,s.T));
}
