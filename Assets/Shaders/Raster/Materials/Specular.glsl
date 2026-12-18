void applySpecular(inout Surface s,vec3 albedo)
{
    float specFactor=specularFactor*(hasMap[11]?texture(specularTexture,MapUV(11)).a:1.0);
    vec3 specColor=specularColor*(hasMap[12]?SrgbToLinear(texture(specularColorTexture,MapUV(12)).rgb):vec3(1));
    float dielectricF0=sq((max(ior,1.0)-1.0)/(max(ior,1.0)+1.0));
    s.f0=mix(min(vec3(dielectricF0)*specColor,vec3(1))*specFactor,albedo,s.metal);
    s.specWeight=mix(specFactor,1.0,s.metal);
}
