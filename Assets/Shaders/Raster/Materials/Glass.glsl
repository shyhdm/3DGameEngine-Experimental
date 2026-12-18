bool ShellPoint(vec2 uv,out vec3 point)
{
    if(any(lessThan(uv,vec2(0)))||any(greaterThanEqual(uv,vec2(1))))return false;
    uv=(floor(uv*scatterViewport)+0.5)/scatterViewport;
    float z=textureLod(scatterBackDepth,uv,0.0).r;
    if(z>=1.0)return false;
    vec4 p=scatterInverseVP*vec4(uv*2.0-1.0,z*2.0-1.0,1);
    if(p.w<=0.000001)return false;
    point=p.xyz/p.w;
    return true;
}
bool ShellUV(vec3 point,out vec2 uv)
{
    vec4 clip=transmissionViewProjection*vec4(point,1);
    if(clip.w<=0.000001)return false;
    uv=clip.xy/clip.w*0.5+0.5;
    return all(greaterThanEqual(uv,vec2(0)))&&all(lessThan(uv,vec2(1)));
}
bool ShellTransmission(vec3 V,vec3 inside,float eta,float rough,float chord,
                       out vec3 radiance,inout float path)
{
    // Project onto the rear plane, then refine against the depth at the displaced pixel.
    float advance=max(dot(inside,-V),0.25);
    float t=chord/advance;
    vec2 uv;
    vec3 rear;
    if(!ShellUV(i.worldPosition+inside*t,uv)||!ShellPoint(uv,rear))return false;
    vec2 stepUV=2.0/scatterViewport;
    vec3 a,b,c,d;
    if(!ShellPoint(uv-vec2(stepUV.x,0),a)||!ShellPoint(uv+vec2(stepUV.x,0),b)||
       !ShellPoint(uv-vec2(0,stepUV.y),c)||!ShellPoint(uv+vec2(0,stepUV.y),d))return false;
    vec3 inward=SafeNormalize(cross(b-a,d-c));
    if(dot(inward,V)<0.0)inward=-inward;
    float cosine=-dot(inside,inward);
    if(cosine<0.05)return false;
    float refined=dot(i.worldPosition-rear,inward)/cosine;
    if(refined<=0.0||refined>t*2.0)return false;
    vec3 exitPoint=i.worldPosition+inside*refined;
    vec3 outgoing=refract(inside,inward,eta);
    // No further interface is available for internal bounces.
    if(dot(outgoing,outgoing)<0.001)return false;
    if(!ShellUV(exitPoint,uv))return false;
    float z=textureLod(sceneDepth,uv,0.0).r;
    if(z<=gl_FragCoord.z)return false;
    vec4 bg=scatterInverseVP*vec4(uv*2.0-1.0,z*2.0-1.0,1);
    if(z<1.0&&bg.w>0.000001){
        float gap=dot(bg.xyz/bg.w-exitPoint,-V);
        vec2 shifted;
        float confidence=smoothstep(0.1,0.65,-dot(outgoing,inward))*smoothstep(0.1,0.6,dot(outgoing,-V));
        if(gap>0.0&&ShellUV(exitPoint+outgoing*min(gap/max(dot(outgoing,-V),0.2),0.65*chord),shifted)
           &&textureLod(sceneDepth,shifted,0.0).r>gl_FragCoord.z)uv=mix(uv,shifted,confidence);
    }
    float lod=rough*rough*max(log2(max(transmissionViewport.x,transmissionViewport.y))-2.0,0.0);
    radiance=InverseDisplay(textureLod(sceneColor,uv,lod).rgb);
    // Fade the correction when the inferred exit hits an adjacent face or
    // approaches total internal reflection. The measured chord stays continuous.
    float agreement=smoothstep(0.0,0.5,-dot(outgoing,inward))*
                    (1.0-smoothstep(0.08,0.42,abs(refined-t)/max(t,0.0001)));
    path=mix(chord,refined,agreement);
    return true;
}
vec3 TransmissionSample(vec3 N,vec3 V,float r,float eta,float distance)
{
    if(RaySurfaceValid()){vec4 traced=texture(rayReflectionImage,vec3(gl_FragCoord.xy/rayViewport,5));if(traced.a>.5)return traced.rgb;}
    vec3 ray=refract(-V,N,1.0/max(eta,1.0));if(dot(ray,ray)<0.000001)ray=reflect(-V,N);
    vec3 environment=hasEnvironmentMap?textureLod(environmentSpecular,ray,r*environmentMaxLod).rgb*max(environmentStrength,0.0):EnvironmentColor(ray.y);
    if(!hasSceneColor)return environment;
    vec4 end=transmissionViewProjection*vec4(i.worldPosition+ray*distance,1.0);
    vec2 uv=end.xy/max(end.w,0.000001)*0.5+0.5;
    if(end.w<=0.0||any(lessThan(uv,vec2(0)))||any(greaterThan(uv,vec2(1))))return environment;
    if(texture(sceneDepth,uv).r<gl_FragCoord.z-0.0001)uv=gl_FragCoord.xy/transmissionViewport;
    float lod=r*r*max(log2(max(transmissionViewport.x,transmissionViewport.y))-2.0,0.0);
    return InverseDisplay(textureLod(sceneColor,uv,lod).rgb);
}
