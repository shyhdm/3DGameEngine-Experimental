#if defined(VERTEX_SHADER)
out vec2 uv;
void main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);uv=p;gl_Position=vec4(p*2.0-1.0,0,1);}
#endif
#if defined(FRAGMENT_SHADER)
in vec2 uv;layout(location=0)out vec4 result;
uniform sampler2D sourceImage,motionImage,depthImage,historyImage,historyDepth;
uniform vec2 viewport,presentOffset;
uniform mat4 inverseViewProjection,previousViewProjection,inversePreviousProjection;
uniform vec3 cameraPosition;
uniform bool historyValid;
uniform float historyWeight;
float luma(vec3 c){return dot(c,vec3(.299,.587,.114));}
vec3 fxaa(vec2 q){
 vec2 pixel=1.0/viewport;
 vec3 c=texture(sourceImage,q).rgb;
 float nw=luma(texture(sourceImage,q+vec2(-1,-1)*pixel).rgb),ne=luma(texture(sourceImage,q+vec2(1,-1)*pixel).rgb);
 float sw=luma(texture(sourceImage,q+vec2(-1,1)*pixel).rgb),se=luma(texture(sourceImage,q+vec2(1,1)*pixel).rgb),m=luma(c);
 float low=min(m,min(min(nw,ne),min(sw,se))),high=max(m,max(max(nw,ne),max(sw,se)));
 if(high-low<max(.0312,high*.125))return c;
 vec2 d=vec2(-((nw+ne)-(sw+se)),(nw+sw)-(ne+se));
 float reduce=max((nw+ne+sw+se)*.03125,1.0/128.0);
 d=clamp(d/(min(abs(d.x),abs(d.y))+reduce),vec2(-8),vec2(8))*pixel;
 vec3 a=.5*(texture(sourceImage,q-d/6.0).rgb+texture(sourceImage,q+d/6.0).rgb);
 vec3 b=.5*a+.25*(texture(sourceImage,q-d*.5).rgb+texture(sourceImage,q+d*.5).rgb);
 float lb=luma(b);return lb<low||lb>high?a:b;
}
vec3 linearColor(vec3 c){return mix(c/12.92,pow((max(c,vec3(0))+.055)/1.055,vec3(2.4)),greaterThan(c,vec3(.04045)));}
vec3 displayColor(vec3 c){return mix(c*12.92,1.055*pow(max(c,vec3(0)),vec3(1.0/2.4))-.055,greaterThan(c,vec3(.0031308)));}
vec3 ycocg(vec3 c){return vec3(dot(c,vec3(.25,.5,.25)),c.r*.5-c.b*.5,-c.r*.25+c.g*.5-c.b*.25);}
vec3 rgb(vec3 c){return vec3(c.x+c.y-c.z,c.x+c.z,c.x-c.y-c.z);}
bool inside(vec2 q){return all(greaterThanEqual(q,vec2(0)))&&all(lessThan(q,vec2(1)));}
float previousLinearDepth(vec2 q,float depth){vec4 v=inversePreviousProjection*vec4(q*2.0-1.0,depth*2.0-1.0,1);return -v.z/v.w;}
void main(){
#if defined(PASS_FXAA)
 result=vec4(fxaa(uv),1);
#elif defined(PASS_TEMPORAL)
 vec3 current=texture(sourceImage,uv).rgb;result=vec4(current,1);
 if(!historyValid){result.rgb=fxaa(uv);return;}
 vec4 motion=texture(motionImage,uv);float depth=texture(depthImage,uv).r;
 vec2 oldUV;bool sky=depth>=.999999;
 if(sky){
  vec4 farPoint=inverseViewProjection*vec4(uv*2.0-1.0,1,1);vec3 direction=normalize(farPoint.xyz/farPoint.w-cameraPosition);
  vec4 oldClip=previousViewProjection*vec4(direction,0);if(oldClip.w<=0.0)return;oldUV=oldClip.xy/oldClip.w*.5+.5;
 }else{if(motion.w<.5){result.rgb=fxaa(uv);return;}oldUV=motion.xy;}
 if(!inside(oldUV))return;
 // Validate the subpixel footprint, not one quantized depth texel at silhouettes.
 ivec2 base=ivec2(floor(oldUV*viewport-.5));float error=1e20;bool visibleSky=false;
 for(int y=0;y<=1;++y)for(int x=0;x<=1;++x){ivec2 p=clamp(base+ivec2(x,y),ivec2(0),ivec2(viewport)-1);float d=texelFetch(historyDepth,p,0).r;
  visibleSky=visibleSky||d>=.999999;if(d<.999999)error=min(error,abs(previousLinearDepth((vec2(p)+.5)/viewport,d)-motion.z));}
 if(sky?!visibleSky:error>max(.02,motion.z*.002))return;
 vec3 minimum=vec3(1e20),maximum=vec3(-1e20),mean=vec3(0),square=vec3(0);
 for(int y=-1;y<=1;++y)for(int x=-1;x<=1;++x){vec3 c=ycocg(linearColor(texture(sourceImage,uv+vec2(x,y)/viewport).rgb));minimum=min(minimum,c);maximum=max(maximum,c);mean+=c;square+=c*c;}
 mean/=9.0;vec3 deviation=sqrt(max(square/9.0-mean*mean,vec3(0)));
 vec3 low=max(minimum,mean-deviation*1.5),high=min(maximum,mean+deviation*1.5);
 vec3 old=ycocg(linearColor(texture(historyImage,oldUV).rgb));old=clamp(old,low,high);
 float movement=length((uv-oldUV)*viewport);float weight=clamp(historyWeight,.0,.97)*exp(-movement*.015);
 result=vec4(clamp(displayColor(mix(linearColor(current),max(rgb(old),vec3(0)),weight)),vec3(0),vec3(1)),1);
#else
 result=texture(sourceImage,uv+presentOffset);
#endif
}
#endif
