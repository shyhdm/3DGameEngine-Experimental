void applyIridescence(inout Surface s)
{
    s.film=clamp(iridescence*(hasMap[14]?texture(iridescenceTexture,MapUV(14)).r:1.0),0.0,1.0);
    s.filmThickness=hasMap[15]?mix(iridescenceThicknessMin,iridescenceThicknessMax,texture(iridescenceThicknessTexture,MapUV(15)).g):iridescenceThicknessMax;
}
