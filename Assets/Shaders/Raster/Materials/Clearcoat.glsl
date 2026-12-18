void applyClearcoat(inout Surface s,vec3 geometric)
{
    s.C=hasMap[8]?MapNormal(geometric,clearcoatNormalTexture,8,clearcoatNormalScale):geometric;
    s.coat=clamp(clearcoat*(hasMap[6]?texture(clearcoatTexture,MapUV(6)).r:1.0),0.0,1.0);
    s.coatR=clamp(clearcoatRoughness*(hasMap[7]?texture(clearcoatRoughnessTexture,MapUV(7)).g:1.0),0.04,1.0);
}
