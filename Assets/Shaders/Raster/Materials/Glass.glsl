// Rigid unit cubes have exact interfaces even at silhouettes, unlike back-depth estimates.
// Non-box draws use a zero matrix. Ray parameters remain in world metres.
uniform mat4 glassFromWorld=mat4(0.0);
uniform bool particleBackground=false;

float GlassCoverage(vec2 uv)
{
    vec2 edge=min(uv,1.0-uv)*transmissionViewport;
    return smoothstep(0.5,24.0,min(edge.x,edge.y));
}
float GlassLod(float rough)
{
    return rough*rough*max(log2(max(transmissionViewport.x,transmissionViewport.y))-2.0,0.0);
}
vec3 GlassBackground(vec2 uv,float rough,vec3 fallback)
{
    vec2 safeUV=clamp(uv,vec2(0),vec2(1));
    float depth=textureLod(sceneDepth,safeUV,0.0).r;
    float coverage=GlassCoverage(uv)*smoothstep(-0.00015,0.0,depth-gl_FragCoord.z);
    return mix(fallback,InverseDisplay(textureLod(sceneColor,safeUV,GlassLod(rough)).rgb),coverage);
}
vec3 GlassEnvironment(vec3 ray,float rough)
{
    return hasEnvironmentMap?textureLod(environmentSpecular,ray,rough*environmentMaxLod).rgb*
        max(environmentStrength,0.0):EnvironmentColor(ray.y);
}

// Depth is affine in screen coordinates on a planar receiver. Interpolate
// within a surface only, never across the silhouette of a second object.
float GlassReceiver(vec2 uv)
{
    vec2 p=uv*transmissionViewport-.5;
    vec2 a=(floor(p)+.5)/transmissionViewport;
    vec2 d=1.0/transmissionViewport;
    vec4 z=vec4(textureLod(sceneDepth,a,0.0).r,
                textureLod(sceneDepth,a+vec2(d.x,0),0.0).r,
                textureLod(sceneDepth,a+vec2(0,d.y),0.0).r,
                textureLod(sceneDepth,a+d,0.0).r);
    vec2 f=fract(p);
    float nearZ=min(min(z.x,z.y),min(z.z,z.w));
    float farZ=max(max(z.x,z.y),max(z.z,z.w));
    if(farZ-nearZ>max(2e-6,.12*(1.0-nearZ)))return textureLod(sceneDepth,uv,0.0).r;
    return mix(mix(z.x,z.y,f.x),mix(z.z,z.w,f.x),f.y);
}

// The opaque SSR input is idle in the transparent pass. The renderer binds
// the selected Ground's real albedo and UV transform there instead.
uniform mat4 glassGroundFromWorld=mat4(0.0);
uniform vec4 glassGroundUv,glassGroundTint;
uniform vec2 glassGroundOffset;

vec3 GlassGround(vec3 origin,vec3 direction,float rough,float travel,vec3 fallback)
{
    if(glassGroundFromWorld[3][3]<.5||glassFromWorld[3][3]<.5)return fallback;
    mat3 basis=mat3(glassGroundFromWorld);
    vec3 p=(glassGroundFromWorld*vec4(origin,1)).xyz;
    vec3 v=basis*direction;
    if(v.y>=-1e-6||p.y<-.001)return fallback;
    float t=max(0.0,-p.y/v.y);
    vec2 hit=p.xz+v.xz*t;
    if(any(greaterThan(abs(hit),vec2(100))))return fallback;
    mat2 uvBasis=mat2(glassGroundUv.xy,glassGroundUv.zw);
    vec2 uv=uvBasis*hit+glassGroundOffset;
    vec3 N=normalize(transpose(basis)*vec3(0,1,0));
    float cosine=clamp(-dot(N,direction),.0001,1.0);
    // Project the angular footprint onto the receiving plane. Grazing rays
    // span a longer interval along the projected direction than across it.
    vec3 side=cross(N,direction);
    side=dot(side,side)>.000001?normalize(side):normalize(transpose(basis)*vec3(1,0,0));
    vec3 along=cross(side,N);
    // A return traverses two interfaces plus at least one specular
    // bounce. Include the angular magnification at a grazing exit.
    float cone=travel>0.0?4.0+2.0*(1.0-cosine):2.0;
    float spread=1.0/transmissionViewport.y+cone*rough*rough;
    float footprint=max(.0001,(t+travel)*spread);
    vec2 dx=uvBasis*(basis*along).xz*(footprint/cosine);
    vec2 dy=uvBasis*(basis*side).xz*footprint;
    vec3 texel=textureGrad(sceneReflectionImage,uv,dx,dy).rgb;
    vec3 base=SrgbToLinear(texel)*SrgbToLinear(clamp(glassGroundTint.rgb,0.0,1.0));
    if(glassGroundTint.a<0.0)return base;
    vec3 irradiance=hasEnvironmentMap?textureLod(environmentIrradiance,N,0.0).rgb:EnvironmentColor(N.y);
    vec3 diffuse=irradiance*glassGroundTint.a*max(environmentStrength,0.0)
                +max(lightColor,vec3(0))*max(dot(N,SafeNormalize(-lightDirection)),0.0)/3.14159265;
    return base*diffuse*.96;
}

// Follow the projected ray, including rays moving back towards the camera.
// Both entry reflections and internal returns must agree with visible depth.
vec4 GlassScreenHit(vec3 origin,vec3 ray,float rough,float bias,float blur,float retainScene,out float edgeLoss)
{
    edgeLoss=0.0;
    vec4 p=transmissionViewProjection*vec4(origin,1);
    vec4 v=transmissionViewProjection*vec4(ray,0);
    if(p.w<=.001)return vec4(0);
    vec3 start=p.xyz/p.w*.5+.5;
    vec2 margin=min(start.xy,1.0-start.xy)*transmissionViewport;
    float visibility=smoothstep(0.0,48.0,min(margin.x,margin.y));
    // The colour buffer includes particles that are absent from opaque
    // depth. Keep border confidence separate from geometric rejection.
    float border=visibility;
    edgeLoss=retainScene*(1.0-border);
    if(visibility<=0.0)return vec4(0);
    vec3 stepDir=.5*(v.xyz-v.w*(p.xyz/p.w));
    vec3 limit=(mix(vec3(0),vec3(1),step(vec3(0),stepDir))-start);
    vec3 bounds=abs(limit)/max(abs(stepDir),vec3(1e-10));
    // s=t/(p.w+t*v.w), with t the distance in world units.
    float endS=min(min(bounds.x,bounds.y),min(bounds.z,1.0/(max(v.w,0.0)+.005)));
    vec3 delta=stepDir*endS;
    float pixels=length(delta.xy*transmissionViewport);
    float first=GlassReceiver(start.xy);
    float occlusion=(start.z-first)/max(1e-5,1.0-start.z);
    visibility=1.0-smoothstep(.002,.03,occlusion);
    if(visibility<=0.0)return vec4(0);
    float lo=0.0;
    for(int k=1;k<=16;k++){
        float hi=float(k*k)/256.0;
        vec3 q=start+hi*delta;
        float depth=textureLod(sceneDepth,q.xy,0.0).r;
        if(depth>=1.0||q.z<depth){lo=hi;continue;}
        // Coarse steps use one depth fetch. Subpixel refinement must
        // interpolate the receiver to avoid quantizing the reflected floor.
        for(int j=0;j<9;j++){
            float mid=.5*(lo+hi);
            vec3 m=start+delta*mid;
            float surface=GlassReceiver(m.xy);
            if(m.z<surface)lo=mid;else hi=mid;
            if((hi-lo)*pixels<.12 && abs(delta.z)*(hi-lo)<.000001)break;
        }
        q=start+hi*delta;
        float center=GlassReceiver(q.xy);
        if(center>=1.0)return vec4(0);
        vec2 texel=1.0/transmissionViewport;
        float zx=textureLod(sceneDepth,q.xy+vec2(texel.x,0),0.0).r;
        float zy=textureLod(sceneDepth,q.xy+vec2(0,texel.y),0.0).r;
        float slope=max(abs(zx-center),abs(zy-center))/max(1.0-center,1e-6);
        float error=abs(q.z-center)/max(1.0-center,1e-6);
        border*=GlassCoverage(q.xy);
        edgeLoss=retainScene*(1.0-border);
        float weight=visibility*(1.0-smoothstep(.004,.025,error))*
                     (1.0-smoothstep(.018,.075,slope));
        float s=endS*hi;
        float t=p.w*s/max(1.0-s*v.w,.00001);
        if(bias>0.0)weight*=smoothstep(0.0,bias,t);
        // Projected receiver depth gradient along the ray determines the
        // footprint near a grazing intersection, independent of material gloss.
        vec3 prev=q-delta/max(pixels,1.0);
        float dz=center-GlassReceiver(prev.xy);
        float rate=q.z-prev.z;
        float footprint=clamp((abs(dz)+abs(rate))/max(abs(rate-dz),1e-7),1.0,16.0);
        float lod=max(GlassLod(rough),max(blur,log2(footprint)));
        // Only a low-confidence geometric hit needs extra blur when
        // forward transmission can fall back to the composited pixel.
        lod=max(lod,3.0*(1.0-weight*(border+edgeLoss)));
        vec3 scene=InverseDisplay(textureLod(sceneColor,q.xy,lod).rgb);
        return vec4(scene,weight*border);
    }
    return vec4(0);
}

vec3 GlassReceiverColor(vec3 origin,vec3 ray,float rough,vec3 fallback,float bias,float blur,float travel,float retainScene)
{
    float edgeLoss;
    vec4 hit=GlassScreenHit(origin,ray,rough,bias,blur,retainScene,edgeLoss);
    if(hit.a>.999)return hit.rgb;
    // Only the lost screen coverage uses the original pixel. Unresolved
    // geometry, reflections and turned rays keep the analytic receiver.
    float groundWeight=max(0.0,1.0-hit.a-edgeLoss);
    vec3 result=hit.rgb*hit.a+fallback*edgeLoss;
    if(groundWeight>0.0)result+=GlassGround(origin,ray,rough,travel,fallback)*groundWeight;
    return result;
}

vec3 GlassReflection(vec3 ray,float rough,vec3 probe)
{
    return GlassReceiverColor(i.worldPosition,ray,rough,probe,.045,0.0,0.0,0.0);
}

bool GlassNextExit(inout vec3 origin,inout vec3 ray,float eta,
                   out float path,out vec3 inward,out vec3 outgoing)
{
    mat3 basis=mat3(glassFromWorld);
    path=0.0;
    for(int bounce=0;bounce<6;bounce++){
        vec3 local=clamp((glassFromWorld*vec4(origin,1)).xyz,vec3(-.5),vec3(.5));
        vec3 dir=basis*ray;
        vec3 dist=(.5-sign(dir)*local)/max(abs(dir),vec3(1e-10));
        int axis=dist.x<dist.y?0:1;
        if(dist.z<dist[axis])axis=2;
        // In an orthogonal box, a specular bounce changes only the sign
        // of one component. Unfold all TIR axes up to the first transmissive
        // face, even when several axes can transmit (low-IOR glass).
        mat3 axes=transpose(basis);
        vec3 norm2=vec3(dot(axes[0],axes[0]),dot(axes[1],axes[1]),dot(axes[2],axes[2]));
        vec3 cos2=dir*dir/max(norm2,vec3(1e-20));
        bvec3 exits=greaterThan(cos2,vec3(1.0-1.0/(eta*eta)+1e-6));
        bool fold=bounce==0 && any(exits) &&
            abs(dot(axes[0],axes[1]))<.0001*sqrt(norm2.x*norm2.y) &&
            abs(dot(axes[0],axes[2]))<.0001*sqrt(norm2.x*norm2.z) &&
            abs(dot(axes[1],axes[2]))<.0001*sqrt(norm2.y*norm2.z);
        if(fold){
            vec3 reach=mix(vec3(1e30),dist,exits);
            axis=reach.x<reach.y?0:1;
            if(reach.z<reach[axis])axis=2;
        }
        vec3 normal=vec3(0);normal[axis]=-sign(dir[axis]);
        inward=normalize(transpose(basis)*normal);
        if(fold){
            vec3 tile=local+.5+dir*dist[axis];
            vec3 hit=.5-abs(mod(tile,2.0)-1.0);
            vec3 parity=1.0-2.0*mod(floor(tile),2.0);
            parity[axis]=1.0;
            hit[axis]=.5*sign(dir[axis]);
            origin+=axes*((hit-local)/norm2);
            ray=normalize(axes*((dir*parity)/norm2));
        }else origin+=dist[axis]*ray;
        path+=dist[axis];
        outgoing=refract(ray,inward,eta);
        if(dot(outgoing,outgoing)<.001){
            ray=reflect(ray,inward);
            continue;
        }
        return true;
    }
    return false;
}

vec3 glassReflected=vec3(0);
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
    radiance=GlassBackground(uv,rough,InverseDisplay(textureLod(sceneColor,gl_FragCoord.xy/transmissionViewport,lod).rgb));
    // Fade the correction when the inferred exit hits an adjacent face or
    // approaches total internal reflection. The measured chord stays continuous.
    float agreement=smoothstep(0.0,0.5,-dot(outgoing,inward))*
                    (1.0-smoothstep(0.08,0.42,abs(refined-t)/max(t,0.0001)));
    path=mix(chord,refined,agreement);
    return true;
}
vec3 TransmissionSample(vec3 N,vec3 V,float r,float eta,float distance)
{
    if(!particleBackground&&RaySurfaceValid()){vec4 traced=texture(rayReflectionImage,vec3(gl_FragCoord.xy/rayViewport,5));if(traced.a>.5)return traced.rgb;}
    vec3 ray=refract(-V,N,1.0/max(eta,1.0));if(dot(ray,ray)<0.000001)ray=reflect(-V,N);
    vec3 environment=hasEnvironmentMap?textureLod(environmentSpecular,ray,r*environmentMaxLod).rgb*max(environmentStrength,0.0):EnvironmentColor(ray.y);
    if(!hasSceneColor)return environment;
    vec4 end=transmissionViewProjection*vec4(i.worldPosition+ray*distance,1.0);
    vec2 uv=end.xy/max(end.w,0.000001)*0.5+0.5;
    vec2 pixel=gl_FragCoord.xy/transmissionViewport;
    vec3 straight=InverseDisplay(textureLod(sceneColor,pixel,GlassLod(r)).rgb);
    if(end.w<=0.0)return straight;
    return GlassBackground(uv,r,straight);
}
