    s.scatterWeight=0.0;s.scatterOpticalDepth=0.0;
    float chord=0.0;
    float backVisibility=1.0-shadow;
    if(volumeScatter>0.0) {
        float distance=thickness*(hasMap[17]?texture(thicknessTexture,MapUV(17)).g:1.0)*max(thicknessScale,0.0);
        if(hasScatterDepth) {
            vec2 pixel=gl_FragCoord.xy/scatterViewport;float backDepth=texture(scatterBackDepth,pixel).r;
            if(backDepth>gl_FragCoord.z+0.000001&&backDepth<0.999999) {
                vec4 backWorld=scatterInverseVP*vec4(pixel*2.0-1.0,backDepth*2.0-1.0,1.0);
                if(abs(backWorld.w)>0.000001) {
                    vec3 backPosition=backWorld.xyz/backWorld.w;
                    float geometricThickness=length(backPosition-i.worldPosition);
                    if(s.trans>0.0){
                        chord=geometricThickness;
                        distance=chord*(hasMap[17]?textureLod(thicknessTexture,MapUV(17),0.0).g:1.0);
                    }else distance*=clamp(geometricThickness/max(scatterExtent,0.001),0.001,1.0);
                    backVisibility=1.0-BackShadow(backPosition);
                }
            }
        }
        float opticalDepth=distance/(attenuationDistance>0.0?attenuationDistance:1.0);
        s.scatterOpticalDepth=clamp(opticalDepth,0.0,80.0);
        s.scatterWeight=distance>0.0?clamp(volumeScatter,0.0,1.0):0.0;
        // Only the scattered fraction leaves the direct transmission lobe.
        if(s.trans>0.0)s.scatterWeight*=1.0-exp(-0.18*s.scatterOpticalDepth);
    }
#if defined(PASS_SCATTER)
    if(s.scatterWeight<=0.0||s.metal>=1.0)discard;
    float nv=max(dot(N,V),0.0);vec3 F=s.f0+(max(vec3(1.0-s.r),s.f0)-s.f0)*pow(1.0-nv,5.0);
    vec3 frontRadiance=hasEnvironmentMap?texture(environmentIrradiance,N).rgb:EnvironmentColor(N.y);
    vec3 backRadiance=hasEnvironmentMap?texture(environmentIrradiance,-N).rgb:EnvironmentColor(-N.y);
    vec3 scattered=(1.0-F)*(1.0-s.metal)*multiscatterColor*(frontRadiance*0.65+backRadiance*0.35)*max(ambientStrength,0.0)*max(environmentStrength,0.0)*ao;
    scattered+=((1.0-shadow)*ScatterLight(s,V,L)+(backVisibility-(1.0-shadow))*ScatterBackLight(s,V,L))*max(lightColor,vec3(0));
    for(int index=0;index<min(punctualCount,16);++index){vec3 l,radiance;GetPunctualLight(index,l,radiance);scattered+=ScatterLight(s,V,l)*radiance;}
    scattered*=FogAtSurface().a*s.scatterWeight*(1.0-s.coat*F_Schlick(0.04,nv));
    outputColor=vec4(max(scattered,vec3(0)),max(attenuationDistance>0?attenuationDistance:0.1,0.001)*max(thicknessScale,0.001));return;
#endif
