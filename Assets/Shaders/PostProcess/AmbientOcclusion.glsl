#if defined(VERTEX_SHADER)
out vec2 uv;
void main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);uv=p;gl_Position=vec4(p*2.0-1.0,0,1);}
#endif
#if defined(FRAGMENT_SHADER)
in vec2 uv;
layout(location=0) out float visibility;
uniform sampler2D depthImage,aoImage;
uniform mat4 inverseProjection;
uniform vec2 fullSize,aoSize,projectionScale;
uniform float radius,strength,bias;
uniform int quality;uniform bool orthographic;
vec3 positionPixel(ivec2 pixel){pixel=clamp(pixel,ivec2(0),ivec2(fullSize)-1);float d=texelFetch(depthImage,pixel,0).r;vec2 center=(vec2(pixel)+.5)/fullSize;vec4 p=inverseProjection*vec4(center*2.0-1.0,0,1);p/=p.w;return orthographic?vec3(p.xy,-d):vec3(p.xy*(d/max(-p.z,1e-8)),-d);}
vec3 positionAt(vec2 q){return positionPixel(ivec2(q*fullSize));}
bool inside(vec2 q){return all(greaterThanEqual(q,vec2(0)))&&all(lessThanEqual(q,vec2(1)));}
vec3 normalAt(vec2 q,vec3 p){
    ivec2 c=clamp(ivec2(q*fullSize),ivec2(0),ivec2(fullSize)-1);
    vec3 dl=p-positionPixel(c-ivec2(1,0)),dr=positionPixel(c+ivec2(1,0))-p;
    vec3 db=p-positionPixel(c-ivec2(0,1)),dt=positionPixel(c+ivec2(0,1))-p;
    vec3 dx=dot(dr,dr)<1e-16?dl:dot(dl,dl)<1e-16?dr:abs(dr.z)<abs(dl.z)?dr:dl;
    vec3 dy=dot(dt,dt)<1e-16?db:dot(db,db)<1e-16?dt:abs(dt.z)<abs(db.z)?dt:db;
    vec3 n=cross(dx,dy);float n2=dot(n,n);if(n2<1e-16)return vec3(0,0,1);n*=inversesqrt(n2);if(dot(n,-p)<0.0)n=-n;
    return n;
}
float edgeWeight(vec3 center,vec3 samplePosition,vec3 normal){return exp2(-abs(dot(normal,samplePosition-center))/max(.015,radius*.08));}
void main(){
    visibility=1.0;if(texture(depthImage,uv).r<=0.0)return;
    vec3 p=positionAt(uv);
#if defined(PASS_EVALUATE)
    vec3 n=normalAt(uv,p);
    vec2 extent=radius*projectionScale*(orthographic?.5:.5/max(-p.z,.001));
    float pixels=max(extent.x*fullSize.x,extent.y*fullSize.y);if(pixels<1.0)return;
    extent*=min(1.0,96.0/pixels);
    int directions=quality==0?4:quality==1?6:8,steps=quality==0?4:6;
    float rotation=fract(52.9829189*fract(dot(floor(gl_FragCoord.xy),vec2(.06711056,.00583715))))*6.2831853;
    float sum=0.0;
    for(int i=0;i<8;++i){if(i>=directions)break;
        float angle=rotation+6.2831853*float(i)/float(directions);vec2 direction=vec2(cos(angle),sin(angle));float horizon=0.0;
        for(int j=1;j<=6;++j){if(j>steps)break;
            float f=float(j)/float(steps);vec2 q=uv+direction*extent*f*f;if(!inside(q)||texture(depthImage,q).r<=0.0)continue;
            vec3 delta=positionAt(q)-p;float d2=dot(delta,delta);if(d2<1e-8||d2>=radius*radius)continue;
            float falloff=1.0-d2/(radius*radius);
            horizon=max(horizon,max(dot(n,delta)*inversesqrt(d2)-bias,0.0)*falloff/max(1.0-bias,.01));
        }
        sum+=horizon;
    }
    visibility=clamp(1.0-strength*sum/float(directions),0.0,1.0);
#else
    float total=0.0,weight=0.0;vec3 n=normalAt(uv,p);
#if defined(PASS_BLUR)
    for(int i=-3;i<=3;++i){vec2 q=uv+vec2(float(i)/aoSize.x,0);if(!inside(q))continue;
        float w=exp2(-float(i*i)*.3)*edgeWeight(p,positionAt(q),n);total+=texture(aoImage,q).r*w;weight+=w;}
#else
    // Joint bilateral upsample: use actual low-resolution sample centers and
    // the full-resolution receiver depth, not interpolated AO across silhouettes.
    vec2 base=floor(uv*aoSize-.5);
    for(int y=-2;y<=3;++y)for(int x=0;x<=1;++x){vec2 q=(base+vec2(x,y)+.5)/aoSize;if(!inside(q))continue;
        vec2 d=(q-uv)*aoSize;float w=exp2(-dot(d,d)*.3)*edgeWeight(p,positionAt(q),n);total+=texture(aoImage,q).r*w;weight+=w;}
#endif
    visibility=weight>1e-6?clamp(total/weight,0.0,1.0):1.0;
#endif
}
#endif
