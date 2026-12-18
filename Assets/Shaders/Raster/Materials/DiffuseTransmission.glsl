void applyDiffuseTransmission(inout Surface s)
{
    s.dt=clamp(diffuseTransmission*(hasMap[18]?texture(diffuseTransmissionTexture,MapUV(18)).a:1.0),0.0,1.0);
    s.diffuseColor=diffuseTransmissionColor*(hasMap[19]?SrgbToLinear(texture(diffuseTransmissionColorTexture,MapUV(19)).rgb):vec3(1));
}
