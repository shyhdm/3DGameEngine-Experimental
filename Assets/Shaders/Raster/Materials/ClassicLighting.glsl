        float exponent=(dynamicBatch||instanceMaterials)?i.surface.y:shininess;
        float strength=(dynamicBatch||instanceMaterials)?i.surface.x:specularStrength;
        vec3 illumination=max(lightColor,vec3(0));
        vec3 ambient=(max(ambientStrength,0.0)*albedo*illumination+EnvironmentLight(N,V,albedo,vec3(0.04),0.0,0.5))*ao;
        if(RaySurfaceValid())ambient=(max(ambientStrength,0.0)*albedo*RayLighting().rgb+max(strength,0.0)*texture(rayReflectionImage,vec3(gl_FragCoord.xy/rayViewport,3)).rgb)*ao;
        vec3 color=ambient+(1.0-shadow)*BlinnPhongLight(N,V,L,albedo,exponent,strength)*illumination+emission;
#if !defined(BASIC_PBR) || defined(PASS_LITBASICPUNCTUAL) || defined(PASS_LITCLASSICPUNCTUAL)
        color+=PunctualBlinnPhongLighting(N,V,albedo,exponent,strength);
#endif
        outputColor=vec4(DisplayColor(color),alphaMode==2?alpha:1.0);
        return;
