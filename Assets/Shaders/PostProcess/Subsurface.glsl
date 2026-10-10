#if defined(VERTEX_SHADER)
out vec2 uv;
void main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);uv=p;gl_Position=vec4(p*2.0-1.0,0,1);}
#endif
#if defined(FRAGMENT_SHADER)
in vec2 uv;out vec4 outputColor;
uniform sampler2D scatterImage,depthImage,sceneImage,originalScatter;
uniform vec2 viewport,depthParameters;
uniform float projectionScale,exposureEV;
uniform bool hdrOutput=false;
float depthAt(vec2 p){float z=texture(depthImage,p).r*2.0-1.0;return abs(depthParameters.y/max(abs(z+depthParameters.x),0.000001));}
vec3 linearColor(vec3 c){return mix(c/12.92,pow((c+0.055)/1.055,vec3(2.4)),step(vec3(0.04045),c));}
vec3 displayColor(vec3 c){c=max(c,vec3(0))*exp2(clamp(exposureEV,-6.0,6.0));if(hdrOutput)return c;c=c/(vec3(1)+c);return mix(c*12.92,1.055*pow(c,vec3(1.0/2.4))-0.055,step(vec3(0.0031308),c));}
void main(){
 vec4 original=texture(originalScatter,uv);
#if defined(PASS_COMPOSITE)
 if(original.a<=0.0)discard;
#endif
 float depth=depthAt(uv);
 float radius=clamp(original.a*projectionScale*viewport.y/(max(depth,0.001)*2.0),1.0,24.0);
#if defined(PASS_BLUR)
 vec2 direction=vec2(radius/viewport.x,0);
#else
 vec2 direction=vec2(0,radius/viewport.y);
#endif
 vec3 sum=vec3(0);float total=0;
 for(int i=-4;i<=4;++i){float t=float(i)/4.0;vec2 p=uv+direction*t;vec4 sampleColor=texture(scatterImage,p);float weight=exp(-t*t*3.0)*exp(-abs(depthAt(p)-depth)/max(original.a*0.5,0.001));if(sampleColor.a<=0.0||any(lessThan(p,vec2(0)))||any(greaterThan(p,vec2(1))))weight=0.0;sum+=sampleColor.rgb*weight;total+=weight;}
 vec3 blurred=total>0?sum/total:original.rgb;
#if defined(PASS_BLUR)
 outputColor=vec4(blurred,original.a);
#else
 vec4 scene=texture(sceneImage,uv);vec3 l=linearColor(clamp(scene.rgb,0.0,0.9999));vec3 radiance=hdrOutput?max(scene.rgb,vec3(0))/exp2(clamp(exposureEV,-6.0,6.0)):l/max(vec3(1)-l,vec3(0.0001))/exp2(clamp(exposureEV,-6.0,6.0));outputColor=vec4(displayColor(radiance+blurred-original.rgb),scene.a);
#endif
}
#endif
