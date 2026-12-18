    float metal=clamp(surfaceMetallic()*(hasMetallicTexture?texture(metallicTexture,MapUV(2))[clamp(metallicChannel,0,3)]:1.0),0.0,1.0);
    float r=clamp(mix(surfaceRoughness()*(hasRoughnessTexture?texture(roughnessTexture,MapUV(3))[clamp(roughnessChannel,0,3)]:1.0),terrainSurface.roughness,terrainSurface.coverage),0.04,1.0);
    vec3 f0=mix(vec3(0.04),albedo,metal);
    vec3 color=EnvironmentLight(N,V,albedo,f0,metal,r)*ao;
    Surface s;s.base=albedo;s.N=N;s.C=N;s.T=vec3(1,0,0);s.B=vec3(0,1,0);s.f0=f0;s.sheen=vec3(0);s.diffuseColor=vec3(1);
    s.metal=metal;s.r=r;s.coat=0.0;s.coatR=0.1;s.sheenR=0.5;s.aniso=0.0;s.film=0.0;s.filmThickness=0.0;s.trans=0.0;s.dt=0.0;s.retro=0.0;s.specWeight=1.0;s.scatterWeight=0.0;s.scatterOpticalDepth=0.0;
    CausticReceiver(s,V,L);color+=(1.0-shadow)*EvaluatePunctual(s,V,L)*max(lightColor,vec3(0));
#if defined(PASS_LITBASICPUNCTUAL)
    color+=PunctualLighting(s,V);
#endif
    outputColor=vec4(DisplayColor(color+emission),alphaMode==2?alpha:1.0);
