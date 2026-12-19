uniform mat4 inverseProjection,inverseView;
uniform samplerCube environmentMap;
uniform sampler2D panoramaMap;
uniform bool usePanorama=false,lightingBake=false,panoramaDirect=false;
uniform vec3 sunDirection;
uniform mat4 skyGrade;
uniform int face;
uniform bool hdrOutput=false,pureSky=false;
#ifdef VERTEX_SHADER
out vec2 uv;
#ifndef PASS_BAKE
out vec4 skyRay; // world direction and positive view depth, both unnormalized
uniform vec3 skyFogRange;
flat out vec2 fogSliceScale;
#endif
void main(){uv=vec2((gl_VertexID<<1)&2,gl_VertexID&2);gl_Position=vec4(uv*2-1,1,1);
#ifndef PASS_BAKE
    vec3 p=(inverseProjection*gl_Position).xyz;
    skyRay=vec4(mat3(inverseView)*p,abs(p.z));
    fogSliceScale=vec2(skyFogRange.y*skyFogRange.z,
        1./log2(max(2.,skyFogRange.y/max(skyFogRange.x,1e-6))));
#endif
}
#endif
#ifdef FRAGMENT_SHADER
in vec2 uv;out vec4 color;
#ifdef PASS_BAKE
float hash(vec3 p){p=fract(p*.1031);p+=dot(p,p.yzx+33.33);return fract((p.x+p.y)*p.z);}
float noise(vec3 p){
 vec3 i=floor(p),f=fract(p);f=f*f*(3-2*f);
 return mix(mix(mix(hash(i),hash(i+vec3(1,0,0)),f.x),mix(hash(i+vec3(0,1,0)),hash(i+vec3(1,1,0)),f.x),f.y),
            mix(mix(hash(i+vec3(0,0,1)),hash(i+vec3(1,0,1)),f.x),mix(hash(i+vec3(0,1,1)),hash(i+vec3(1,1,1)),f.x),f.y),f.z);
}
float clouds(vec3 p){float n=0,w=.55;for(int i=0;i<5;++i){n+=noise(p)*w;p=p*2.03+vec3(5.2,1.3,8.7);w*=.48;}return n;}
void main(){
 vec2 p=uv*2-1;vec3 d;
 if(face==0)d=vec3(1,-p.y,-p.x);else if(face==1)d=vec3(-1,-p.y,p.x);
 else if(face==2)d=vec3(p.x,1,p.y);else if(face==3)d=vec3(p.x,-1,-p.y);
 else if(face==4)d=vec3(p.x,-p.y,1);else d=vec3(-p.x,-p.y,-1);
 d=normalize(d);
 if(usePanorama){vec2 coord=vec2(atan(d.z,d.x)/6.28318530718+.5,acos(clamp(d.y,-1.,1.))/3.14159265359);
 if(pureSky){
    vec3 radiance=textureLod(panoramaMap,coord,0.).rgb;
    if(lightingBake){
        // The directional light supplies direct sun. Fill the disk from the
        // surrounding aureole (1.5 degrees), feathering from 0.8 to 1.4 degrees.
        float disk=smoothstep(cos(radians(1.4)),cos(radians(.8)),dot(d,sunDirection));
        if(disk>0.){
            vec2 center=vec2(atan(sunDirection.z,sunDirection.x)/6.28318530718+.5,acos(sunDirection.y)/3.14159265359);
            vec2 dx=vec2(1.5/(360.*length(sunDirection.xz)),0.);
            vec2 dy=vec2(0.,1.5/180.);
            vec3 surround=.25*(textureLod(panoramaMap,center+dx,0.).rgb+textureLod(panoramaMap,center-dx,0.).rgb+
                               textureLod(panoramaMap,center+dy,0.).rgb+textureLod(panoramaMap,center-dy,0.).rgb);
            radiance=mix(radiance,surround,disk);
        }
        // Calibrate Pure Sky to the existing 0.60 environment strength.
        color=vec4(radiance*(1./.60),1.);
    }else{
        // Match the reference only on the display path. Keep the solar
        // shoulder finite for half-float bloom and the IBL source ungraded.
        vec3 exposed=exp((skyGrade*vec4(log(max(radiance,vec3(1e-5))),1.)).rgb);
        float peak=max(exposed.r,max(exposed.g,exposed.b));
        if(peak>8.)exposed*=(8.+8.*log(peak/8.))/peak;
        color=vec4(exposed,1.);
    }
    return;
 }
 if(panoramaDirect){color=vec4(texture(panoramaMap,coord).rgb,1);return;}if(!lightingBake)coord.y=min(coord.y,.5);vec3 c=texture(panoramaMap,coord).rgb;if(!lightingBake){c=clamp(c*.5,0.,.9999);
 // Only the visible lower hemisphere changes; upper artwork and lighting HDR are untouched.
 if(d.y<0.){vec3 deep=vec3(.008,.045,.16);deep=mix(deep/12.92,pow((deep+.055)/1.055,vec3(2.4)),step(vec3(.04045),deep));c=mix(c,deep,smoothstep(0.,1.,-d.y));}
 c=min(c/max(vec3(1)-c,vec3(.0001)),vec3(64));}color=vec4(c,1);return;}
 vec3 sun=normalize(sunDirection);
 float elevation=pow(clamp(d.y,0,1),.45);
 vec3 sky=mix(vec3(.72,.82,.91),vec3(.16,.38,.69),elevation);
 float facing=max(dot(d,sun),0);
 sky+=vec3(.23,.18,.1)*pow(facing,12);
 float cloud=smoothstep(.44,.66,clouds(d*5.5+vec3(0,2,0)))*smoothstep(.015,.18,d.y);
 vec3 cloudColor=mix(vec3(.60,.66,.73),vec3(.98,.97,.94),smoothstep(.2,.85,clouds(d*5.5+vec3(0,2,0))));
 sky=mix(sky,cloudColor,cloud*.92);
 // A softly filtered solar disc; its direction follows the scene light.
 sky+=vec3(1,.91,.72)*(.7*pow(facing,128)+2.5*smoothstep(.99965,.99993,facing))*(1-cloud*.85);
 float groundHorizon=pow(1.0-clamp(-d.y,0.0,1.0),3.0);
 vec3 ground=mix(vec3(.34,.33,.30),vec3(.64,.69,.73),groundHorizon);
 sky=mix(ground,sky,smoothstep(-.18,.015,d.y));
 vec3 c=clamp(sky,0.0,.9999);c=mix(c/12.92,pow((c+.055)/1.055,vec3(2.4)),step(vec3(.04045),c));
 color=vec4(min(c/max(vec3(1)-c,vec3(.0001)),vec3(64)),1);
}
#else
uniform sampler3D fogVolume;
uniform bool applyFog;
uniform float skyFogInfluence;
uniform bool filterFog;
uniform vec2 skyExposure; // inverse reference exposure, current exposure
in vec4 skyRay;
flat in vec2 fogSliceScale;
void main(){
 vec3 sky=texture(environmentMap,skyRay.xyz).rgb;
 if(applyFog){
    // Photographic sky already includes distant haze. Keep the local
    // layer, smoothly limiting its reach on ascending rays. Horizontal
    // rays use the same full path as distant geometry at the horizon.
    float rise=max(skyRay.y,0.)/max(skyRay.w,1e-6);
    float slice=max(0.,1.-log2(1.+rise*fogSliceScale.x)*fogSliceScale.y);
    vec3 grid=vec3(textureSize(fogVolume,0));
    vec3 q=vec3(uv,(slice*(grid.z-1.)+.5)/grid.z);
    vec3 d=vec3(.65/grid.xy,0.),e=vec3(d.x,-d.y,0.);
    vec4 fog=filterFog?.25*(textureLod(fogVolume,q+d,0.)+textureLod(fogVolume,q-d,0.)+
                            textureLod(fogVolume,q+e,0.)+textureLod(fogVolume,q-e,0.)):textureLod(fogVolume,q,0.);
    fog=mix(vec4(0,0,0,1),fog,skyFogInfluence);
    sky=(sky*skyExposure.x*fog.a+fog.rgb)*skyExposure.y;
 }else{
    sky*=skyExposure.x*skyExposure.y;
 }
 sky=min(sky,vec3(60000.));
 if(!hdrOutput){sky=sky/(vec3(1)+sky);sky=mix(sky*12.92,1.055*pow(sky,vec3(1.0/2.4))-.055,step(vec3(.0031308),sky));}color=vec4(sky,1);}
#endif
#endif
