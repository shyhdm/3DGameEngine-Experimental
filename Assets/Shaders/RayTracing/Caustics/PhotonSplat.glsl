uniform sampler2D photonPosition,photonNormal,photonFlux;
uniform sampler2DArray guides;
uniform mat4 viewProjection;
uniform int photonResolution,guideBank;
uniform vec2 guideSize,viewport;
uniform float radius,fluxSign,strength;
#if defined(VERTEX_SHADER)
flat out vec3 position,normal,power;
void main(){
    ivec2 p=ivec2(gl_InstanceID%photonResolution,gl_InstanceID/photonResolution);vec4 center=texelFetch(photonPosition,p,0),energy=texelFetch(photonFlux,p,0);
    position=center.xyz;normal=texelFetch(photonNormal,p,0).xyz;power=energy.rgb;
    if(center.w<.5||energy.w<.5){gl_Position=vec4(2,2,2,1);return;}
    vec3 tangent=normalize(cross(abs(normal.y)<.99?vec3(0,1,0):vec3(1,0,0),normal)),bitangent=cross(normal,tangent);
    const vec2 corners[6]=vec2[6](vec2(-1,-1),vec2(1,-1),vec2(1,1),vec2(-1,-1),vec2(1,1),vec2(-1,1));
    vec2 q=corners[gl_VertexID];gl_Position=viewProjection*vec4(position+radius*(tangent*q.x+bitangent*q.y),1);
}
#endif
#if defined(FRAGMENT_SHADER)
flat in vec3 position,normal,power;
layout(location=0) out vec4 outputColor;
void main(){
    ivec2 p=clamp(ivec2(gl_FragCoord.xy*guideSize/viewport),ivec2(0),ivec2(guideSize)-1);
    vec4 receiver=texelFetch(guides,ivec3(p,guideBank*6),0);
    if(receiver.w<=0.0)discard;
    vec3 n=texelFetch(guides,ivec3(p,guideBank*6+2),0).xyz;
    vec3 delta=receiver.xyz-position;float plane=dot(delta,normal);float r2=dot(delta,delta)-plane*plane;
    if(abs(plane)>min(radius*.08,.01)||dot(normal,normalize(n))<.8||r2>=radius*radius)discard;
    float density=2.0*(1.0-r2/(radius*radius))/(3.141592654*radius*radius);
    outputColor=vec4(power*density*fluxSign*strength,0);
}
#endif
