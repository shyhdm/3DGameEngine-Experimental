// Air / water film / air. Evaluate both polarizations at representative
// wavelengths. The two sides of the bubble are rasterized separately.
uniform float bubbleTime;
float bubbleFlow(vec3 p,float t){
    p+=.28*sin(3.4*p.yzx+vec3(t,-t,.7*t));
    p+=.13*sin(6.7*p.zxy+vec3(-.6*t,t,t));
    p+=.055*sin(15.0*p.yzx+vec3(.4*t,t,-t));
    return sin(8.0*p.y+3.0*p.x+1.7*sin(6.0*p.z+t)+t);
}
vec3 bubbleAiry(float r,vec3 phase){
    float a=4.0*r;
    vec3 f=a*phase;
    return f/max(vec3(.00001),vec3((1.0-r)*(1.0-r))+f);
}
vec4 bubbleSurface(vec3 n,vec3 V,vec3 L,vec3 tint,float coverage,float occlusion){
    float nv=clamp(dot(n,V),.001,1.0),t=bubbleTime*.36;
    vec3 outside=gl_FrontFacing?n:-n;
    float h=clamp(.5-.5*outside.y,0.0,1.0);
    float flow=bubbleFlow(outside,t);
    float u=clamp(.07+.69*h+.17*flow+.07*sin(25.0*h+flow*3.0-t),0.0,1.0);
    float nm=mix(iridescenceThicknessMin,iridescenceThicknessMax,u);
    float eta=max(1.0,iridescenceIor),ct=sqrt(max(.00001,1.0-(1.0-nv*nv)/(eta*eta)));
    float rs=(nv-eta*ct)/(nv+eta*ct),rp=(eta*nv-ct)/(eta*nv+ct);
    vec3 phase=6.2831853*eta*ct*nm/vec3(630.,535.,455.);
    vec3 fringe=sin(phase);
    fringe=mix(fringe*fringe,vec3(.5),smoothstep(vec3(.45),vec3(2.),fwidth(phase)));
    vec3 film=.5*(bubbleAiry(rs*rs,fringe)+bubbleAiry(rp*rp,fringe));
    film=mix(vec3(dot(film,vec3(.213,.715,.072))),film,iridescence);
    vec3 R=reflect(-V,n);
    vec3 sky=hasEnvironmentMap?textureLod(environmentSpecular,R,roughness*environmentMaxLod).rgb:EnvironmentColor(R.y);
    vec3 env=max(sky,vec3(.035))*max(environmentStrength,0.0);
    float sun=pow(max(0.,dot(R,L)),mix(1500.,12.,sqrt(clamp(roughness,0.,1.))))*(1.-occlusion);
    float peak=max(film.r,max(film.g,film.b));
    // Keep the original phase and flow. Lift reflections and spectral contrast
    // selectively, leaving neutral areas of the film mostly transparent.
    float chroma=peak-min(film.r,min(film.g,film.b));
    float glint=smoothstep(.32,1.65,dot(env,vec3(.213,.715,.072)));
    float mirror=(.035+.095*(1.-nv)+.19*glint)*smoothstep(0.,.16,environmentStrength)
                 *smoothstep(1.,1.15,eta);
    float colorWeight=1.75*chroma*(1.-peak);
    vec3 hue=film/max(peak,.001);
    vec3 ambient=hasEnvironmentMap?texture(environmentIrradiance,n).rgb:EnvironmentColor(n.y);
    ambient*=max(environmentStrength,0.)*max(ambientStrength,0.);
    float weight=peak+colorWeight+mirror+.32*sun;
    vec3 light=env*(film*1.65+mirror)+colorWeight*hue*hue*(.85*env+1.6*ambient)
              +max(lightColor,vec3(0))*sun*(film*3.0+vec3(.08));
    return vec4(DisplayColor(light*tint/max(.01,weight)),clamp(coverage*weight,0.,1.));
}
