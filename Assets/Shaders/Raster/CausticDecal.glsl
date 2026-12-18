// One conservative screen rectangle per refractor. Exact coverage is evaluated
// at the opaque receiver, so a decal cannot leak across a depth discontinuity.
uniform mat4 viewProjection;
uniform vec2 resolution;
uniform vec3 lightDirection;
#ifdef VERTEX_SHADER
layout(location=0) in vec4 origin;
layout(location=1) in vec4 basis;
layout(location=2) in vec4 parameters;
layout(location=3) in vec2 shape; // footprint radius, jelly flag
flat out vec4 o,axes,w;
flat out int gel;
void main(){
    o=origin;axes=basis;w=parameters;gel=int(shape.y);
    vec2 tilt=lightDirection.xz/max(.4,-lightDirection.y);
    vec2 low=vec2(1.),high=vec2(-1.);
    // Project the two end caps of a swept box, padded by one receiver pixel.
    for(int i=0;i<8;++i){
        float gap=gel==1 ? ((i&4)==0 ? -.28 : 2.) : ((i&4)==0 ? -.05 : 1.65);
        vec2 corner=vec2((i&1)==0 ? -1.:1.,(i&2)==0 ? -1.:1.);
        float shift=gel==1 ? gap+.105 : gap-.08;
        vec2 pad=gel==1 ? abs(tilt)*.28/origin.w : vec2(0.);
        vec2 xz=origin.xy+tilt*shift/origin.w+corner*(shape.x+pad);
        vec4 clip=viewProjection*vec4(xz.x,origin.z-gap/origin.w,xz.y,1.);
        if(clip.w<=.00001){low=vec2(-1.);high=vec2(1.);break;}
        low=min(low,clip.xy/clip.w);high=max(high,clip.xy/clip.w);
    }
    vec2 uv=vec2(gl_VertexID&1,(gl_VertexID>>1)&1);
    gl_Position=vec4(clamp(mix(low-2./resolution,high+2./resolution,uv),-1.,1.),0.,1.);
}
#endif
#ifdef FRAGMENT_SHADER
uniform mat4 inverseVP;
uniform sampler2D receiverDepth,causticImage;
uniform bool previewFloor;
uniform float floorY;
flat in vec4 o,axes,w;
flat in int gel;
out vec4 result;
vec3 focusTile(float index,vec2 q,float lod){
    vec2 tile=vec2(mod(index,4.),floor(index*.25));
    return textureLod(causticImage,(tile+.5+q/3.6)*.25,lod).rgb;
}

vec3 world(vec2 ndc,float z){
    vec4 point=inverseVP*vec4(ndc,z,1.);
    return point.xyz/point.w;
}
void main(){
    vec2 ndc=gl_FragCoord.xy*2./resolution-1.;
    vec3 p;
    if(previewFloor){
        vec3 a=world(ndc,-1.),b=world(ndc,0.);
        p=a+(b-a)*((floorY-a.y)/(b.y-a.y));
    }else{
        float depth=texelFetch(receiverDepth,ivec2(gl_FragCoord.xy),0).r;
        p=world(ndc,depth*2.-1.);
    }
    float footprint=89.*max(length(dFdx(p.xz)),length(dFdy(p.xz)));
    vec2 tilt=lightDirection.xz/max(.4,-lightDirection.y);
    vec3 total=vec3(0);
    float jellyShade=1.;
    if(gel==0){
        float gap=(o.z-p.y)*o.w;
        if(gap<-.05||gap>=1.65)discard;
        vec2 rel=((p.xz-o.xy)*o.w-tilt*(gap-.08))*1.32;
        if(dot(rel,rel)>3.1)discard;
        vec2 q=vec2(dot(axes.xy,rel),dot(axes.zw,rel));
        float lod=clamp(log2(max(.01,footprint*o.w*1.32)),0.,4.);
        vec3 a=mix(focusTile(w.x,q,lod),focusTile(w.x+1.,q,lod),w.y);
        vec3 b=mix(focusTile(w.x+3.,q,lod),focusTile(w.x+4.,q,lod),w.y);
        vec3 c=mix(a,b,w.z);
        float gray=dot(c,vec3(.33333));
        c=max(vec3(0),mix(vec3(gray),c,2.05*w.w));
        total+=c*(4.15/(1.+2.*abs(gap)))*(1.-smoothstep(1.,1.65,gap));
    }
    else{
        vec4 tint=w;
        float gap=(o.z-p.y)*o.w;
        if(gap<-.28||gap>=2.)discard;
        vec2 rel=p.xz-o.xy-tilt*(max(0.,gap)+.105)/o.w;
        vec2 q=vec2(dot(rel,axes.xy),dot(rel,axes.zw));
        q*=.94;
        q+=.052*(tint.w-1.)*q.yx;
        if(dot(q,q)>3.1)discard;
        float lod=clamp(log2(max(.01,footprint*max(length(axes.xy),length(axes.zw)))),0.,4.);
        vec2 flux=focusTile(12.,q,lod).rg;
        float power=(1.-smoothstep(1.,2.,gap))/(1.+2.*max(gap,0.));
        jellyShade*=1.-flux.g*power*1.48;
        total+=tint.rgb*flux.r*power*4.8;
    }
    result=vec4(total,jellyShade);
}
#endif
