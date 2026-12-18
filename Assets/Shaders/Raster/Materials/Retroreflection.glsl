void applyRetroreflection(inout Surface s)
{
    s.retro=clamp(retroreflection*(hasMap[20]?texture(retroreflectionTexture,MapUV(20)).r:1.0),0.0,1.0);
}
