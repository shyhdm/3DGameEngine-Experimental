void applySheen(inout Surface s)
{
    s.sheen=sheenColor*(hasMap[9]?SrgbToLinear(texture(sheenColorTexture,MapUV(9)).rgb):vec3(1));
    s.sheenR=clamp(sheenRoughness*(hasMap[10]?texture(sheenRoughnessTexture,MapUV(10)).a:1.0),0.04,1.0);
}
