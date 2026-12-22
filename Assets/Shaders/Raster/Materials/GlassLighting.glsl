    if(s.trans>0.0){
        float volumeThickness=thickness*(hasMap[17]?texture(thicknessTexture,MapUV(17)).g:1.0)*thicknessScale;
        vec3 refracted=refract(-V,N,1.0/max(ior,1.0));
        float path=chord>0.0?chord:volumeThickness/max(abs(dot(refracted,N)),0.1);
        vec3 transmitted;
        if(chord<=0.0&&hasScatterDepth&&glassFromWorld[3][3]<.5){
            vec3 rear;
            if(ShellPoint(gl_FragCoord.xy/scatterViewport,rear)&&dot(rear-i.worldPosition,-V)>0.0){
                chord=length(rear-i.worldPosition);
                path=chord;
            }
        }
        bool traced=!particleBackground&&RaySurfaceValid()&&texture(rayReflectionImage,vec3(gl_FragCoord.xy/rayViewport,5)).a>.5;
        bool boxPath=glassFromWorld[3][3]>0.5&&hasSceneColor&&!traced&&volumeThickness>0.0;
        if(boxPath){
            transmitted=PolishedGlassPane(N,V,max(ior,1.0),s.r);
            if(dispersion>0.0){
                transmitted.r=PolishedGlassPane(N,V,max(SpectralIor(ior,dispersion,0),1.0),s.r).r;
                transmitted.b=PolishedGlassPane(N,V,max(SpectralIor(ior,dispersion,2),1.0),s.r).b;
            }
        }else if(dispersion>0.0){
            vec3 red=TransmissionSample(N,V,s.r,SpectralIor(ior,dispersion,0),path);
            vec3 green=TransmissionSample(N,V,s.r,SpectralIor(ior,dispersion,1),path);
            vec3 blue=TransmissionSample(N,V,s.r,SpectralIor(ior,dispersion,2),path);
            transmitted=vec3(red.r,green.g,blue.b);
        }else if(traced||chord<=0.0||!hasSceneColor||
                 !ShellTransmission(V,refracted,max(ior,1.0),s.r,chord,transmitted,path)){
            transmitted=TransmissionSample(N,V,s.r,ior,path);
        }
        vec3 weight=(1.0-Fresnel(s,max(dot(N,V),0.0)))*(1.0-s.metal)*s.trans*(1.0-s.scatterWeight);
        float coatF=F_Schlick(0.04,max(dot(s.C,V),0.0));
        color+=((traced||boxPath)?transmitted:Absorption(transmitted,path))*albedo*weight*(1.0-s.coat*coatF);
    }
