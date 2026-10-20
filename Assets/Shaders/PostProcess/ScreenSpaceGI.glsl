#if defined(VERTEX_SHADER)
out vec2 uv;
void main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);uv=p;gl_Position=vec4(p*2.0-1.0,0,1);}
#endif
#if defined(FRAGMENT_SHADER)
in vec2 uv;
layout(location=0) out vec4 indirect;
uniform sampler2D geometryImage,radianceImage,indirectImage;
uniform mat4 projection,inverseProjection;
uniform vec2 fullSize,giSize;
uniform float radius,strength;
uniform int quality,sampleFrame;
uniform sampler2D historyImage,historyGeometry;
uniform bool historyValid;
uniform mat4 currentToPrevious,previousProjection,inversePreviousProjection;
uniform bool orthographic;
uniform vec2 filterDirection;
uniform float filterStep;
bool inside(vec2 q){return all(greaterThanEqual(q,vec2(0)))&&all(lessThan(q,vec2(1)));}
vec4 geometry(vec2 q){return texelFetch(geometryImage,clamp(ivec2(q*fullSize),ivec2(0),ivec2(fullSize)-1),0);}
vec3 positionAt(vec2 q){ivec2 pixel=clamp(ivec2(q*fullSize),ivec2(0),ivec2(fullSize)-1);float d=texelFetch(geometryImage,pixel,0).w;vec4 p=inverseProjection*vec4((vec2(pixel)+.5)/fullSize*2.0-1.0,0,1);p/=p.w;return orthographic?vec3(p.xy,-d):vec3(p.xy*d/max(-p.z,1e-8),-d);}
float edgeWeight(vec3 p,vec3 n,vec2 q){vec4 g=geometry(q);if(g.w<=0.0)return 0.0;return exp2(-abs(dot(n,positionAt(q)-p))/max(.025,radius*.015))*pow(max(dot(n,g.xyz),0.0),16.0);}
// Reconstruct depth on the sampled pixel's tangent plane at the actual ray UV.
// Nearest-texel depth otherwise forms stair steps on tilted surfaces.
float depthAt(vec2 q,vec4 g){
    if(g.w<=0.0)return 0.0;
    vec3 surface=positionAt(q),normal=normalize(g.xyz);
    vec4 v=inverseProjection*vec4(q*2.0-1.0,0,1);v/=v.w;
    vec3 ray=orthographic?vec3(0,0,-1):vec3(v.xy/max(-v.z,1e-8),-1);
    vec3 base=orthographic?vec3(v.xy,0):vec3(0);
    float denominator=dot(normal,ray);
    return abs(denominator)>1e-5?max(dot(normal,surface-base)/denominator,0.0):g.w;
}
// Perspective-correct traversal of the current view's depth, with finite surface
// thickness. A miss contributes zero local bounce; the existing IBL remains.
vec3 traceBounce(vec3 p,vec3 n,vec3 direction,int steps){
    vec3 origin=p+n*max(.025,-p.z*.0005),end=origin+direction*radius;
    vec4 nearPoint=inverseProjection*vec4(0,0,-1,1);float nearZ=nearPoint.z/nearPoint.w;
    if(end.z>nearZ)end=origin+direction*max(0.0,(nearZ-origin.z)/max(direction.z,1e-6));
    vec4 a=projection*vec4(origin,1),b=projection*vec4(end,1);
    if(a.w<=0.0||b.w<=0.0)return vec3(0);
    vec2 start=a.xy/a.w*.5+.5,finish=b.xy/b.w*.5+.5;
    float ka=1.0/a.w,kb=1.0/b.w;vec3 qa=origin*ka,qb=end*kb;
    // Clip the projected segment before distributing steps. Rays toward the
    // near plane otherwise spend their entire budget outside the viewport.
    vec2 deltaUV=finish-start;float limit=1.0;
    for(int axis=0;axis<2;++axis){if(deltaUV[axis]>1e-6)limit=min(limit,(.99999-start[axis])/deltaUV[axis]);else if(deltaUV[axis]<-1e-6)limit=min(limit,(.00001-start[axis])/deltaUV[axis]);}
    limit=clamp(limit,0.0,1.0);finish=mix(start,finish,limit);qb=mix(qa,qb,limit);kb=mix(ka,kb,limit);
    float pixels=length((finish-start)*fullSize);if(pixels<2.0)return vec3(0);
    float previousF=0.0;
    for(int j=1;j<=32;++j){if(j>steps)break;
        float f=float(j)/float(steps);vec2 q=mix(start,finish,f);if(!inside(q))break;
        vec3 point=mix(qa,qb,f)/mix(ka,kb,f);float depth=-point.z;vec4 g=geometry(q);
        float low=previousF;previousF=f;
        if(g.w<=0.0||depth<depthAt(q,g)||length((q-start)*fullSize)<2.0)continue;
        // Refine the first front-to-back crossing. Comparing both ray endpoints
        // to the *last pixel's* depth loses hits on sloping/projected walls.
        float high=f;
        for(int refine=0;refine<6;++refine){
            float mid=(low+high)*.5;vec2 testUV=mix(start,finish,mid);
            vec3 testPoint=mix(qa,qb,mid)/mix(ka,kb,mid);float surfaceDepth=depthAt(testUV,geometry(testUV));
            if(surfaceDepth>0.0&&-testPoint.z>=surfaceDepth)high=mid;else low=mid;
        }
        q=mix(start,finish,high);g=geometry(q);point=mix(qa,qb,high)/mix(ka,kb,high);
        if(g.w<=0.0)continue;
        vec3 delta=positionAt(q)-p;float distance=length(delta);
        if(distance<.08)continue;
        // Quantized depth must not make the receiver's own plane block rays.
        if(dot(g.xyz,n)>.95&&abs(dot(n,delta))<max(.03,distance*.002))continue;
        if(-point.z-depthAt(q,g)>max(.08,g.w*.003))return vec3(0);
        if(distance>radius||dot(n,delta)<.01*distance||dot(g.xyz,-direction)<.05)return vec3(0);
        float edge=min(min(q.x,q.y),min(1.0-q.x,1.0-q.y));
        float fade=smoothstep(0.0,.06,edge)*(1.0-smoothstep(radius*.7,radius,distance));
        return min(max(texture(radianceImage,q).rgb,vec3(0)),vec3(64))*fade;
    }
    return vec3(0);
}
// Integer avalanche scrambling avoids the diagonal lattice of float IGN noise.
uint scramble(uint value){value^=value>>16;value*=0x7feb352du;value^=value>>15;value*=0x846ca68bu;return value^(value>>16);}
float sample01(uint seed){return float(scramble(seed)>>8)*(1.0/16777216.0);}
void main(){
    indirect=vec4(0);vec4 g=geometry(uv);if(g.w<=0.0)return;
    vec3 p=positionAt(uv),n=normalize(g.xyz);
#if defined(PASS_TEMPORAL)
    vec3 current=max(texture(indirectImage,uv).rgb,vec3(0));indirect=vec4(current,1);
    if(!historyValid||max(max(current.r,current.g),current.b)<1e-6)return;
    vec3 expected=(currentToPrevious*vec4(p,1)).xyz;vec4 clip=previousProjection*vec4(expected,1);if(clip.w<=0.0)return;
    vec2 oldUV=clip.xy/clip.w*.5+.5;if(!inside(oldUV))return;
    ivec2 pixel=clamp(ivec2(oldUV*fullSize),ivec2(0),ivec2(fullSize)-1);
    vec4 oldGeometry=texelFetch(historyGeometry,pixel,0);if(oldGeometry.w<=0.0)return;
    vec4 oldRay=inversePreviousProjection*vec4((vec2(pixel)+.5)/fullSize*2.0-1.0,0,1);oldRay/=oldRay.w;
    vec3 oldPosition=orthographic?vec3(oldRay.xy,-oldGeometry.w):vec3(oldRay.xy*oldGeometry.w/max(-oldRay.z,1e-8),-oldGeometry.w);
    if(distance(oldPosition,expected)>max(.03,-expected.z*3.0/fullSize.y)||dot(normalize(mat3(currentToPrevious)*n),normalize(oldGeometry.xyz))<.95)return;
    vec4 history=texelFetch(historyImage,pixel,0);if(history.a<1.0)return;
    // Bound lighting changes rather than blurring them into persistent ghosts.
    vec3 allowance=vec3(.01)+current*.5;
    vec3 previous=clamp(history.rgb,max(current-allowance,vec3(0)),current+allowance);
    float count=min(history.a+1.0,32.0);indirect=vec4(mix(previous,current,1.0/count),count);
#elif defined(PASS_EVALUATE)
    int rays=quality==0?4:quality==1?8:16,steps=quality==0?16:quality==1?24:32;
    vec3 tangent=normalize(cross(abs(n.z)<.99?vec3(0,0,1):vec3(0,1,0),n)),bitangent=cross(n,tangent);
    uvec2 pixel=uvec2(gl_FragCoord.xy);uint seed=scramble(pixel.x)^scramble(pixel.y+0x9e3779b9u);
    vec3 sum=vec3(0);
    for(int i=0;i<16;++i){if(i>=rays)break;
        uint raySeed=seed+uint(i)*0x9e3779b9u+uint(sampleFrame)*0x68bc21ebu;
        float u=(float(i)+sample01(raySeed))/float(rays),angle=6.2831853*sample01(raySeed+0x68bc21ebu);
        vec3 direction=tangent*(sqrt(u)*cos(angle))+bitangent*(sqrt(u)*sin(angle))+n*sqrt(1.0-u);
        sum+=traceBounce(p,n,direction,steps);
    }
    // Cosine-weighted sampling estimates incoming diffuse irradiance / pi.
    indirect=vec4(max(sum*(strength/float(rays)),vec3(0)),1);
#else
    vec3 total=vec3(0);float weight=0;
#if defined(PASS_BLUR)
    // Run wide reconstruction on the half-resolution grid with contiguous taps.
    // Strided taps leave a comb pattern around geometry boundaries.
    int support=filterStep>1.5?5:3;float falloff=filterStep>1.5?.10:.25;
    for(int x=-5;x<=5;++x){if(abs(x)>support)continue;vec2 q=uv+filterDirection*float(x)/giSize;if(!inside(q))continue;
        float w=exp2(-float(x*x)*falloff)*edgeWeight(p,n,q);total+=texture(indirectImage,q).rgb*w;weight+=w;}
#else
    // Both axes have already been denoised at half resolution. Reconstruct only
    // the four neighboring samples, retaining the normal/plane discontinuities.
    vec2 base=floor(uv*giSize-.5);
    for(int y=0;y<=1;++y)for(int x=0;x<=1;++x){vec2 q=(base+vec2(x,y)+.5)/giSize;if(!inside(q))continue;
        vec2 d=abs((q-uv)*giSize);float w=max(1.0-d.x,0.0)*max(1.0-d.y,0.0)*edgeWeight(p,n,q);total+=texture(indirectImage,q).rgb*w;weight+=w;}
#endif
    indirect=vec4(weight>1e-6?max(total/weight,vec3(0)):vec3(0),1);
#endif
}
#endif
