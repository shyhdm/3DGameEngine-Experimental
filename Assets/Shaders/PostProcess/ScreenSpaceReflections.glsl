#if defined(VERTEX_SHADER)
out vec2 uv;
void main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);uv=p;gl_Position=vec4(p*2.0-1.0,0,1);}
#endif
#if defined(FRAGMENT_SHADER)
in vec2 uv;
layout(location=0) out vec4 reflected;
uniform sampler2D geometryImage,radianceImage,reflectionImage;
uniform mat4 projection,inverseProjection;
uniform vec2 fullSize,reflectionSize;
uniform float radius,strength,maxRoughness;
uniform int quality;uniform bool orthographic;
bool inside(vec2 q){return all(greaterThanEqual(q,vec2(0)))&&all(lessThan(q,vec2(1)));}
vec4 geometry(vec2 q){return texelFetch(geometryImage,clamp(ivec2(q*fullSize),ivec2(0),ivec2(fullSize)-1),0);}
vec3 decodeNormal(vec2 e){vec3 n=vec3(e,1.0-abs(e.x)-abs(e.y));float t=clamp(-n.z,0.0,1.0);n.xy+=mix(vec2(t),vec2(-t),greaterThanEqual(n.xy,vec2(0)));return normalize(n);}
vec3 positionAt(vec2 q){ivec2 pixel=clamp(ivec2(q*fullSize),ivec2(0),ivec2(fullSize)-1);float d=texelFetch(geometryImage,pixel,0).w;vec4 p=inverseProjection*vec4((vec2(pixel)+.5)/fullSize*2.0-1.0,0,1);p/=p.w;return orthographic?vec3(p.xy,-d):vec3(p.xy*d/max(-p.z,1e-8),-d);}
// Reconstruct depth on the sampled pixel's tangent plane at the actual ray UV.
// Nearest-texel depth otherwise forms stair steps on tilted surfaces.
float depthAt(vec2 q,vec4 g){
    if(g.w<=0.0)return 0.0;
    vec3 surface=positionAt(q),normal=decodeNormal(g.xy);
    vec4 v=inverseProjection*vec4(q*2.0-1.0,0,1);v/=v.w;
    vec3 ray=orthographic?vec3(0,0,-1):vec3(v.xy/max(-v.z,1e-8),-1);
    vec3 base=orthographic?vec3(v.xy,0):vec3(0);
    float denominator=dot(normal,ray);
    return abs(denominator)>1e-5?max(dot(normal,surface-base)/denominator,0.0):g.w;
}
vec4 traceReflection(vec3 p,vec3 n,vec3 direction,float roughness){
    vec3 origin=p+n*max(.002,-p.z*.00001),end=origin+direction*radius;
    vec4 nearPoint=inverseProjection*vec4(0,0,-1,1);float nearZ=nearPoint.z/nearPoint.w;
    if(end.z>nearZ)end=origin+direction*max(0.0,(nearZ-origin.z)/max(direction.z,1e-6));
    vec4 a=projection*vec4(origin,1),b=projection*vec4(end,1);
    if(a.w<=0.0||b.w<=0.0)return vec4(0);
    vec2 start=a.xy/a.w*.5+.5,finish=b.xy/b.w*.5+.5;
    float ka=1.0/a.w,kb=1.0/b.w;vec3 qa=origin*ka,qb=end*kb;
    // Clip the projected segment before distributing steps. Rays toward the
    // near plane otherwise spend their entire budget outside the viewport.
    vec2 deltaUV=finish-start;float limit=1.0;
    for(int axis=0;axis<2;++axis){if(deltaUV[axis]>1e-6)limit=min(limit,(.99999-start[axis])/deltaUV[axis]);else if(deltaUV[axis]<-1e-6)limit=min(limit,(.00001-start[axis])/deltaUV[axis]);}
    limit=clamp(limit,0.0,1.0);finish=mix(start,finish,limit);qb=mix(qa,qb,limit);kb=mix(ka,kb,limit);
    float pixels=length((finish-start)*fullSize);if(pixels<2.0)return vec4(0);
    // A fixed count over a long projected segment skips thin pillars and leaves
    // bands of environment fallback. Bound stride in screen pixels instead.
    float stride=quality==0?4.0:quality==1?2.0:1.0;
    // Cover the visible segment. A fixed 384-step budget used to truncate
    // grazing medium-quality rays and abruptly expose the environment fallback.
    int steps=max(1,min(4096,int(ceil(pixels/stride))));
    float previousF=0.0;
    for(int j=1;j<=4096;++j){if(j>steps)break;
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
        if(dot(decodeNormal(g.xy),n)>.95&&abs(dot(n,delta))<max(.03,distance*.002))continue;
        if(-point.z-depthAt(q,g)>max(.08,g.w*.003))return vec4(0);
        if(distance>radius||dot(n,delta)<.01*distance||dot(decodeNormal(g.xy),-direction)<.05)return vec4(0);
        float edge=min(min(q.x,q.y),min(1.0-q.x,1.0-q.y));
        float confidence=smoothstep(0.0,.08,edge)*(1.0-smoothstep(radius*.8,radius,distance))*strength;
        confidence*=1.0-smoothstep(maxRoughness*.7,maxRoughness,roughness);
        float footprint=distance*roughness*roughness*abs(projection[1][1])*fullSize.y/max(g.w,.01)*.25;
        float lod=clamp(log2(max(footprint,1.0)),0.0,log2(max(fullSize.x,fullSize.y)));
        vec3 radiance=min(max(textureLod(radianceImage,q,lod).rgb,vec3(0)),vec3(60000));
        return vec4(radiance*confidence,confidence);
    }
    return vec4(0);
}
void main(){
    reflected=vec4(0);vec4 g=geometry(uv);if(g.w<=0.0||g.z<0.0||g.z>=maxRoughness)return;
    vec3 p=positionAt(uv),n=decodeNormal(g.xy);
#if defined(PASS_EVALUATE)
    vec3 incident=orthographic?vec3(0,0,-1):normalize(p),direction=reflect(incident,n);
    reflected=traceReflection(p,n,direction,g.z);
#else
    vec2 base=floor(uv*reflectionSize-.5);vec4 sum=vec4(0);float weight=0;
    for(int y=-1;y<=2;++y)for(int x=-1;x<=2;++x){vec2 q=(base+vec2(x,y)+.5)/reflectionSize;if(!inside(q))continue;
        vec4 sampleGeometry=geometry(q);if(sampleGeometry.w<=0.0||sampleGeometry.z<0.0)continue;
        float plane=abs(dot(n,positionAt(q)-p));vec2 delta=(q-uv)*reflectionSize;
        float w=exp2(-dot(delta,delta)*.7-plane/max(.02,-p.z*.001))*pow(max(dot(n,decodeNormal(sampleGeometry.xy)),0.0),32.0)*exp2(-abs(g.z-sampleGeometry.z)*32.0);
        vec4 sampleValue=texture(reflectionImage,q);sum+=sampleValue*w;weight+=w;
    }
    reflected=weight>1e-6?sum/weight:vec4(0);
    reflected.a=clamp(reflected.a,0.0,1.0);

#endif
}
#endif
