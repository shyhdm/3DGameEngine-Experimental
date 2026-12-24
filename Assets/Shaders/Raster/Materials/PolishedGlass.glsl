// Fresnel reflectance for unpolarized light going from glass into air.
// The entry interface is already accounted for by the PBR lighting pass.
float GlassExitReflectance(float eta,float inside,float outside)
{
    float s=(eta*inside-outside)/max(eta*inside+outside,1e-6);
    float p=(inside-eta*outside)/max(inside+eta*outside,1e-6);
    return clamp(.5*(s*s+p*p),0.0,1.0);
}

vec3 GlassSegmentTransmission(float distanceInGlass,float eta)
{
    if(attenuationDistance>0.0)return Absorption(vec3(1),distanceInGlass);
    float contrast=smoothstep(1.0,1.22,eta);
    return exp(-vec3(.18,.036,.045)*min(distanceInGlass,8.0)*contrast);
}

vec3 GlassExitRadiance(vec3 origin,vec3 outgoing,vec3 V,float rough,float travel,float invGauge)
{
    vec2 pixel=gl_FragCoord.xy/transmissionViewport;
    float turn=1.0-smoothstep(.93,.99995,dot(outgoing,-V));
    float blur=log2(1.0+max(travel*invGauge-2.0,0.0)*min(rough*12.0,1.0));
    vec3 straight=InverseDisplay(textureLod(sceneColor,pixel,max(GlassLod(rough),blur)).rgb);
    vec3 fallback=mix(straight,GlassEnvironment(outgoing,rough),turn);
    return GlassReceiverColor(origin,outgoing,rough,fallback,0.0,blur,travel,particleBackground?1.0-turn:0.0);
}

// Split energy at successive exits. Total internal reflections are handled
// inside GlassNextExit and never spend a partial-reflection budget.
vec3 PolishedGlassPane(vec3 N,vec3 V,float eta,float rough)
{
    vec3 origin=i.worldPosition;
    vec3 ray=refract(-V,N,1.0/eta);
    mat3 axes=transpose(mat3(glassFromWorld));
    float invGauge=max(length(axes[0]),max(length(axes[1]),length(axes[2])));
    float travel=0.0;
    vec3 sum=vec3(0),previous=glassReflected;
    float energy=1.0;
    for(int passIndex=0;passIndex<4;passIndex++){
        float segment;
        vec3 inward,outgoing;
        if(!GlassNextExit(origin,ray,eta,segment,inward,outgoing)){
            return sum+energy*GlassSegmentTransmission(travel+segment,eta)*GlassEnvironment(ray,rough);
        }
        travel+=segment;
        vec3 transmission=GlassSegmentTransmission(travel,eta);
        float f=GlassExitReflectance(eta,clamp(-dot(ray,inward),0.0,1.0),
                                        clamp(-dot(outgoing,inward),0.0,1.0));
        vec3 sampleColor=GlassExitRadiance(origin,outgoing,V,rough,travel,invGauge);
        sum+=energy*(1.0-f)*sampleColor*transmission;
        energy*=f;
        ray=reflect(ray,inward);
        // Close the remaining alternating series with the last two exits.
        // Remainder f^n is split 1:f, never added as a second entry reflection.
        if(energy<.0025 || passIndex==3){
            vec3 next=GlassSegmentTransmission(travel+segment,eta);
            vec3 after=GlassSegmentTransmission(travel+2.0*segment,eta);
            return sum+energy*(previous*next+f*sampleColor*after)/(1.0+f);
        }
        previous=sampleColor;
    }
    return sum;
}
