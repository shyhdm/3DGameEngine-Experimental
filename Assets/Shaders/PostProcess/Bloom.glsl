#if defined(VERTEX_SHADER)
out vec2 uv;
void main(){uv=vec2((gl_VertexID<<1)&2,gl_VertexID&2);gl_Position=vec4(uv*2-1,0,1);}
#endif
#if defined(FRAGMENT_SHADER)
in vec2 uv;layout(location=0) out vec4 outputColor;
#if defined(PASS_PARTICLEBACKGROUND)
layout(location=1) out vec4 originalColor;
#endif
uniform sampler2D sourceImage,baseImage,flareImage;
uniform float flareStrength;
uniform float threshold,strength,radius;
uniform bool extract;
vec3 sampleSource(vec2 p){vec3 c=max(texture(sourceImage,p).rgb,vec3(0));if(any(isnan(c))||any(isinf(c)))return vec3(0);if(extract){float b=max(c.r,max(c.g,c.b)),k=max(threshold*.5,.0001),soft=clamp(b-threshold+k,0,2*k);soft=soft*soft/(4*k);c*=max(b-threshold,soft)/max(b,.0001);}return c;}
vec3 displayRGB(vec3 c){
    c=c/(vec3(1)+c);
    return mix(c*12.92,1.055*pow(c,vec3(1.0/2.4))-.055,step(vec3(.0031308),c));
}
void main(){
#if defined(PASS_PARTICLEBACKGROUND)
    vec3 hdr=max(texelFetch(sourceImage,ivec2(gl_FragCoord.xy),0).rgb,vec3(0));
    outputColor=vec4(displayRGB(hdr),1);
    originalColor=outputColor;
#elif defined(PASS_PARTICLERESOLVE)
    vec4 pixel=texelFetch(sourceImage,ivec2(gl_FragCoord.xy),0);
    if(all(equal(pixel.rgb,texelFetch(baseImage,ivec2(gl_FragCoord.xy),0).rgb)))discard;
    // Undo display encoding and Reinhard. Scene values are already exposed.
    // Bound clipped white to avoid infinite radiance in glass and bloom.
    vec3 c=pixel.rgb;
    vec3 linear=mix(c/12.92,pow((c+.055)/1.055,vec3(2.4)),step(vec3(.04045),c));
    outputColor=vec4(linear/max(vec3(1.)-linear,vec3(1./24.)),1);
#elif defined(PASS_DOWN)
 vec2 d=1.0/vec2(textureSize(sourceImage,0));vec3 c=sampleSource(uv)*.125;
 for(int x=-1;x<=1;++x)for(int y=-1;y<=1;++y)if(x!=0||y!=0)c+=sampleSource(uv+vec2(x,y)*2*d)*((x!=0&&y!=0)?.03125:.0625);
 for(int x=-1;x<=1;x+=2)for(int y=-1;y<=1;y+=2)c+=sampleSource(uv+vec2(x,y)*d)*.125;
 outputColor=vec4(c,1);
#elif defined(PASS_UP)
 vec2 d=radius/vec2(textureSize(sourceImage,0));vec3 c=vec3(0);for(int x=-1;x<=1;++x)for(int y=-1;y<=1;++y)c+=texture(sourceImage,uv+vec2(x,y)*d).rgb*float((x==0?2:1)*(y==0?2:1))/16.0;
 outputColor=vec4(mix(texture(baseImage,uv).rgb,c,.65),1);
#else
 vec3 c=max(texture(sourceImage,uv).rgb+texture(baseImage,uv).rgb*strength+texture(flareImage,uv).rgb*flareStrength,vec3(0));outputColor=vec4(displayRGB(c),1);
#endif
}
#endif
