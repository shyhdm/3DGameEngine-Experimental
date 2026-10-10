#if defined(VERTEX_SHADER)
out vec2 uv;
void main(){uv=vec2((gl_VertexID<<1)&2,gl_VertexID&2);gl_Position=vec4(uv*2-1,0,1);}
#endif
#if defined(FRAGMENT_SHADER)
in vec2 uv;out vec4 outputColor;
uniform sampler2D sourceImage,depthImage,visibilityImage;
uniform float starStrength,starLength,rotation,apertureSoftness;
uniform int apertureShape;
uniform float threshold,aspect,ghostSpacing,haloRadius,chromaticAberration;
uniform vec4 sun;
uniform vec3 sunRadiance;
vec3 source(vec2 p){
    if(any(lessThan(p,vec2(0)))||any(greaterThan(p,vec2(1))))return vec3(0);
    vec3 c=max(texture(sourceImage,p).rgb,vec3(0));
    if(any(isnan(c))||any(isinf(c)))return vec3(0);
#if defined(PASS_EXTRACT)
    if(texture(depthImage,p).r>=.999999){
        c=vec3(0);
    }
    float b=max(c.r,max(c.g,c.b)),k=max(threshold*.25,.0001),soft=clamp(b-threshold+k,0,2*k);
    c*=max(b-threshold,soft*soft/(4*k))/max(b,.0001);
#endif
    return min(c,vec3(4096));
}
vec3 dispersed(vec2 p,vec2 direction){
    vec2 shift=direction*chromaticAberration/vec2(aspect,1);
    return vec3(source(p+shift).r,source(p).g,source(p-shift).b);
}
float skyCoverage(vec2 p){
    vec2 size=vec2(textureSize(depthImage,0)),pixel=p*size-.5,base=floor(pixel),f=fract(pixel);float v=0;
    for(int x=0;x<2;++x)for(int y=0;y<2;++y){
        vec2 q=(base+vec2(x,y)+.5)/size;
        float weight=(x==0?1-f.x:f.x)*(y==0?1-f.y:f.y);
        if(all(greaterThanEqual(q,vec2(0)))&&all(lessThanEqual(q,vec2(1))))v+=float(texture(depthImage,q).r>=.999999)*weight;
    }
    return v;
}
float aperture(vec2 p){
    float radius=length(p);
    if(apertureShape==1){float angle=atan(p.y,p.x)-rotation;radius*=cos(mod(angle+0.523598776,1.047197551)-0.523598776)/.866025404;}
    return (1.0-smoothstep(1.0-apertureSoftness,1.0+apertureSoftness,radius))*(.45+.55*clamp(radius*radius,0,1));
}
vec3 ghostSample(vec2 p,vec2 direction){
    vec3 c=dispersed(p,direction)*.5;int count=apertureShape==1?6:8;
    for(int i=0;i<count;++i){float a=rotation+6.283185307*float(i)/float(count);c+=source(p+vec2(cos(a),sin(a))*.004/vec2(aspect,1))*(.5/float(count));}
    return c;
}
void main(){
#if defined(PASS_EXTRACT)
    vec2 d=1.0/vec2(textureSize(sourceImage,0));vec3 c=vec3(0);
    for(int x=0;x<4;++x)for(int y=0;y<4;++y)c+=source(uv+(vec2(x,y)-1.5)*d)/16.0;
    outputColor=vec4(c,1);
#elif defined(PASS_VISIBILITY)
    float visible=0;
    if(sun.w>0.0){
        float radius=max(sun.z,1.0/float(textureSize(depthImage,0).y));
        for(int i=0;i<48;++i){float a=float(i)*2.39996323,r=sqrt((float(i)+.5)/48.0)*radius;visible+=skyCoverage(sun.xy+vec2(cos(a),sin(a))*r/vec2(aspect,1))/48.0;}
    }
    outputColor=vec4(visible,visible,visible,1);
#else
    vec2 metric=vec2(aspect,1),center=(vec2(.5)-uv)*metric;
    vec2 direction=center/max(length(center),1e-6);vec3 c=vec3(0);
    for(int i=0;i<6;++i){
        vec2 p=vec2(.5)+center*(1.0-float(i)*ghostSpacing)/metric;
        float edge=pow(clamp(1.0-length((p-.5)*metric)/(.5*length(metric)),0.0,1.0),3.0);
        vec3 tint=mix(vec3(.6,.85,1),vec3(1,.65,.4),float(i)/5.0);
        c+=ghostSample(p,direction)*edge*tint/6.0;
    }
    vec2 p=uv+direction*haloRadius/metric;
    float ring=pow(clamp(1.0-abs(length(center)-haloRadius)/max(haloRadius*.2,.015),0.0,1.0),3.0);
    c+=dispersed(p,direction)*ring*.25;
    if(starStrength>0.0){
        vec3 star=vec3(0);
        for(int axis=0;axis<3;++axis){float a=rotation+float(axis)*1.047197551;vec2 direction=vec2(cos(a),sin(a))/metric;
            for(int sign=-1;sign<=1;sign+=2)for(int i=1;i<=8;++i){float t=float(i)/8.0;star+=source(uv+direction*float(sign)*starLength*t)*pow(1.0-t,2.0)/24.0;}}
        c+=star*starStrength;
    }
    if(sun.w>0.0&&all(greaterThanEqual(sun.xy,vec2(0)))&&all(lessThanEqual(sun.xy,vec2(1)))){
        float visible=texture(visibilityImage,vec2(.5)).r;
        vec2 axis=(sun.xy-.5)*metric;float luminance=max(sunRadiance.r,max(sunRadiance.g,sunRadiance.b));
        vec3 energy=sunRadiance*max(luminance-threshold,0.0)/max(luminance,.0001)*visible*sun.w;
        float border=min(min(sun.x,1.0-sun.x)*aspect,min(sun.y,1.0-sun.y));energy*=smoothstep(0.0,.03,border);
        for(int i=0;i<6;++i){
            vec2 center=.5+axis*(1.0-float(i)*ghostSpacing)/metric;
            vec2 delta=(uv-center)*metric;float size=.012+.005*float(i);
            vec3 tint=mix(vec3(.45,.7,1),vec3(1,.65,.35),float(i)/5.0);
            c+=energy*tint*aperture(delta/size)*.025/6.0;
        }
        vec2 starDelta=(uv-sun.xy)*metric;
        for(int i=0;i<3;++i){float a=rotation+float(i)*1.047197551;vec2 axis=vec2(cos(a),sin(a));float along=dot(starDelta,axis),across=dot(starDelta,vec2(-axis.y,axis.x));float width=max(.0015+.015*abs(along),.5/float(textureSize(sourceImage,0).y));
            c+=energy*starStrength*.03*exp(-abs(along)/starLength)*exp(-across*across/(width*width));}
        float distance=length((uv-.5)*metric),width=max(.012,haloRadius*.06);
        vec3 tint=mix(vec3(.65,.8,1),vec3(1,.55,.3),smoothstep(haloRadius-width,haloRadius+width,distance));
        c+=energy*tint*exp(-pow((distance-haloRadius)/width,2.0))*exp(-dot(axis,axis)/.025)*.025;
    }
    outputColor=vec4(min(c,vec3(4096)),1);
#endif
}
#endif
