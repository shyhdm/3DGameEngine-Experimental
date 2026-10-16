#if defined(ENABLE_NEE_GI) && !defined(CLASSIC_RAYS) && (defined(HARDWARE_RAY_QUERY) || defined(FRAGMENT_SHADER))
float neeRandom(){return min(raySample1(),.99999994);}
float neeBsdfPdf(Surface s,vec3 V,vec3 L,bool unitDiffuse){
    float nl=max(dot(s.N,L),0.0);if(unitDiffuse)return nl/M_PI;
    float nv=max(dot(s.N,V),0.0);if(nl<=0.0||nv<=0.0)return 0.0;
    vec3 F=Fresnel(s,nv),kd=(1.0-F)*(1.0-s.metal)*s.base;
    float pd=max(averageColor(kd),0.0),ps=max(averageColor(F),0.0),sum=pd+ps;if(sum<=0.0)return 0.0;
    float specPdf=0.0;if(s.r>.045){vec3 H=SafeNormalize(V+L);float nh=max(dot(s.N,H),0.0),a2=pow(s.r,4.0),d=nh*nh*(a2-1.0)+1.0;specPdf=a2*GeometryGGX(nv,a2)/max(M_PI*d*d*4.0*nv,1e-12);}
    return (pd*nl/M_PI+ps*specPdf)/sum;
}
vec3 neeEval(Surface s,vec3 V,vec3 L,bool unitDiffuse){
    float nl=max(dot(s.N,L),0.0);if(unitDiffuse)return vec3(nl/M_PI);
    if(s.r<=.045)return (1.0-Fresnel(s,max(dot(s.N,V),0.0)))*(1.0-s.metal)*s.base*(nl/M_PI);
    return EvaluatePunctual(s,V,L);
}
int neeCdfIndex(int offset,int count,float u,bool emitter){
    int lo=0,hi=count-1;RAY_LOOP for(int i=0;i<32;++i){if(lo>=hi)break;int mid=(lo+hi)/2;vec4 row=dataFloat(offset+mid);float cdf=emitter?row.z:row.x;if(cdf<=u)lo=mid+1;else hi=mid;}return lo;
}
vec3 neeCubeDirection(int face,vec2 uv){
    if(face==0)return SafeNormalize(vec3(1,-uv.y,-uv.x));if(face==1)return SafeNormalize(vec3(-1,-uv.y,uv.x));
    if(face==2)return SafeNormalize(vec3(uv.x,1,uv.y));if(face==3)return SafeNormalize(vec3(uv.x,-1,-uv.y));
    if(face==4)return SafeNormalize(vec3(uv.x,-uv.y,1));return SafeNormalize(vec3(-uv.x,-uv.y,-1));
}
float neeEnvironmentPdf(vec3 d){
    vec3 a=abs(d);int face;vec2 uv;
    if(a.x>=a.y&&a.x>=a.z){face=d.x>0.0?0:1;uv=vec2(d.x>0.0?-d.z:d.z,-d.y)/a.x;}
    else if(a.y>=a.z){face=d.y>0.0?2:3;uv=vec2(d.x,d.y>0.0?d.z:-d.z)/a.y;}
    else{face=d.z>0.0?4:5;uv=vec2(d.z>0.0?d.x:-d.x,-d.y)/a.z;}
    ivec2 cell=clamp(ivec2((uv*.5+.5)*16.0),ivec2(0),ivec2(15));
    float probability=dataFloat(int(dataFloat(3).y)+face*256+cell.y*16+cell.x).y;
    return probability*64.0*pow(1.0+dot(uv,uv),1.5);
}
void neeTriangle(Hit h,out vec3 a,out vec3 b,out vec3 c){
    int i=h.instanceIndex*10,p=h.triangleIndex*16;mat4 model=mat4(instanceAt(i+5),instanceAt(i+6),instanceAt(i+7),instanceAt(i+8));
    a=(model*vec4(triangleAt(p).xyz,1)).xyz;b=(model*vec4(triangleAt(p+1).xyz,1)).xyz;c=(model*vec4(triangleAt(p+2).xyz,1)).xyz;
}
// Reuse the selected emitter row and world-space triangle when sampling it.
float neeEmitterSolidAnglePdf(float probability,vec3 crossEdges,vec3 delta,vec3 direction){
    float twiceArea=length(crossEdges),cosine=abs(dot(SafeNormalize(crossEdges),-direction));
    return probability*dot(delta,delta)/max(.5*twiceArea*cosine,1e-12);
}
float neeEmitterPdf(Hit h,vec3 origin,vec3 position,vec3 direction){
    int offset=int(textureAt(1).z),count=int(textureAt(1).w);if(count<=0)return 0.0;
    int lo=0,hi=count-1;RAY_LOOP for(int j=0;j<32;++j){if(lo>=hi)break;int mid=(lo+hi)/2;vec4 row=dataFloat(offset+mid);bool lessKey=int(row.y)<h.instanceIndex||(int(row.y)==h.instanceIndex&&int(row.x)<h.triangleIndex);if(lessKey)lo=mid+1;else hi=mid;}
    vec4 row=dataFloat(offset+lo);if(int(row.x)!=h.triangleIndex||int(row.y)!=h.instanceIndex)return 0.0;
    vec3 a,b,c;neeTriangle(h,a,b,c);return neeEmitterSolidAnglePdf(row.w,cross(b-a,c-a),position-origin,direction);
}
vec3 neeLocalRadiance(int index,vec3 position,out vec3 L,out float distance){
    int i=4+index*4;vec4 light=dataFloat(i),color=dataFloat(i+1),spot=dataFloat(i+2),kind=dataFloat(i+3);vec3 delta=light.xyz-position;float d2=max(dot(delta,delta),1e-6);distance=sqrt(d2);L=delta/distance;
    float attenuation=1.0/d2;if(light.w>0.0)attenuation*=sq(clamp(1.0-pow(distance/light.w,4.0),0.0,1.0));
    if(kind.y>1.5)attenuation*=sq(clamp((dot(-L,spot.xyz)-spot.w)/max(kind.x-spot.w,1e-6),0.0,1.0));
    return color.rgb*max(color.a,0.0)*attenuation;
}
vec3 neeLight(RaySurface surface,vec3 V,bool unitDiffuse,bool continuation,out vec2 sourceProbability){
    float mass[19];for(int i=0;i<19;++i)mass[i]=0.0;
    if(!unitDiffuse){
        mass[0]=max(averageColor(neeEval(surface.s,V,SafeNormalize(sun.xyz),false)*previousEye.rgb),0.0);
        RAY_LOOP for(int i=0;i<min(int(textureAt(0).x),16);++i){vec3 L;float distance;vec3 radiance=neeLocalRadiance(i,surface.position,L,distance);mass[i+1]=max(averageColor(neeEval(surface.s,V,L,false)*radiance),0.0);}
    }
    float materialWeight=unitDiffuse?1.0:max(averageColor(surface.s.base)*(1.0-surface.s.metal)+averageColor(surface.s.f0),.001);
    mass[17]=max(dataFloat(3).z*dataFloat(2).x*materialWeight,0.0);
    int emitterCount=int(textureAt(1).w);if(emitterCount>0){vec4 info=dataFloat(int(textureAt(1).z)-1);vec3 delta=info.xyz-surface.position;mass[18]=max(info.w*materialWeight/(4.0*M_PI*(dot(delta,delta)+1.0)),0.0);}
    float sum=0.0;for(int i=0;i<19;++i)sum+=mass[i];sourceProbability=vec2(0);if(sum<=0.0)return vec3(0);
    sourceProbability=vec2(mass[17],mass[18])/sum;float target=neeRandom()*sum,cumulative=0.0;int chosen=18;
    for(int i=0;i<19;++i){cumulative+=mass[i];if(target<cumulative){chosen=i;break;}}
    float probability=mass[chosen]/sum,pdf=probability,distance=10000.0;vec3 L,Li;bool deltaLight=chosen<17;
    if(chosen==0){L=SafeNormalize(sun.xyz);float radius=dataFloat(3).x;if(radius>0.0)L=SafeNormalize(L+basis(L)*vec3(shadowDisk()*radius,0));Li=previousEye.rgb;}
    else if(chosen<17){Li=neeLocalRadiance(chosen-1,surface.position,L,distance);float radius=dataFloat(7+(chosen-1)*4).z;if(radius>0.0){vec3 delta=L*distance+basis(L)*vec3(shadowDisk()*radius,0);distance=length(delta);L=SafeNormalize(delta);}}
    else if(chosen==17){int cell=neeCdfIndex(int(dataFloat(3).y),1536,neeRandom(),false);int face=cell/256,local=cell%256;vec2 jitterUV=raySample2();vec2 uv=(vec2(local%16,local/16)+jitterUV)/8.0-1.0;L=neeCubeDirection(face,uv);Li=environmentRadiance(L,0.0);pdf*=neeEnvironmentPdf(L);}
    else{
        int offset=int(textureAt(1).z),index=neeCdfIndex(offset,emitterCount,neeRandom(),true);vec4 row=dataFloat(offset+index);Hit hit;hit.instanceIndex=int(row.y);hit.triangleIndex=int(row.x);vec2 sampleUV=raySample2();float r=sqrt(sampleUV.x),v=sampleUV.y;hit.bary=vec2(r*(1.0-v),r*v);hit.t=0.0;
        vec3 a,b,c;neeTriangle(hit,a,b,c);vec3 position=a*(1.0-hit.bary.x-hit.bary.y)+b*hit.bary.x+c*hit.bary.y;vec3 direction=position-surface.position;distance=length(direction);if(distance<=.0004)return vec3(0);L=direction/distance;
        int m=materialIndex(hit);vec3 crossEdges=cross(b-a,c-a),normal=SafeNormalize(crossEdges);if(dataFloat(m+8).w<.5&&dot(normal,-L)<=0.0)return vec3(0);
        float coverage=dataFloat(m+8).x*mapSample(hit,0,.0001,L).a*vertexAlpha(hit);float mode=dataFloat(m+8).z;if(mode>.5&&mode<1.5&&coverage<dataFloat(m+8).y)return vec3(0);
        Li=dataFloat(m+11).rgb*linearColor(mapSample(hit,5,.0001,L).rgb)*(mode>1.5?coverage:1.0);pdf*=neeEmitterSolidAnglePdf(row.w,crossEdges,position-surface.position,L);
    }
    vec3 f=neeEval(surface.s,V,L,unitDiffuse);if(pdf<=0.0||max(f.r,max(f.g,f.b))<=0.0||dot(surface.geometric,L)<=0.0)return vec3(0);
    float visibility=rayVisibility(surface.position,surface.geometric,L,max(distance-.0003,0.0));if(visibility<=0.0)return vec3(0);
    float weight=deltaLight||!continuation?1.0:pdf/(pdf+neeBsdfPdf(surface.s,V,L,unitDiffuse));return f*Li*(visibility*weight/pdf);
}
vec3 sampledIndirectBudget(Surface surface,vec3 geometric,vec3 position,vec3 origin,float footprint,int samples,int bounces,out vec4 selected){
    selected=vec4(0);if(surface.metal>=.99)return vec3(0);samples=clamp(samples,1,32);bounces=clamp(bounces,1,4);vec3 sum=vec3(0);float hitDistanceSum=0.0;
    RAY_LOOP for(int sampleIndex=0;sampleIndex<samples;++sampleIndex){
        // Reserve dimension zero for the first diffuse direction, independent
        // of which light branch is selected. Fresh paths use translated time slices.
        vec3 firstDirection=vec3(0);
        if(rayBlueActive){rayBlueSample=uint(sampleIndex);rayBlueDimension=0u;firstDirection=cosineDirection(surface.N);rayBlueDimension=8u;}
        float firstHitDistance=65504.0;RaySurface current;current.s=surface;current.position=position;current.geometric=geometric;
        vec2 previousProbability;vec3 result=neeLight(current,surface.N,true,true,previousProbability);
        vec3 ray=rayBlueActive?firstDirection:cosineDirection(surface.N),throughput=vec3(1),previousOrigin=position;float previousPdf=max(dot(surface.N,ray),0.0)/M_PI;bool previousDelta=false;
        float pathFootprint=footprint;vec3 rayOrigin=origin;selected=vec4(ray,float(randomState&0xffffffu));if(dot(ray,geometric)<=0.0){sum+=result;hitDistanceSum+=firstHitDistance;continue;}
        RAY_LOOP for(int bounce=0;bounce<4;++bounce){
            if(bounce>=bounces)break;Hit hit;if(!trace(rayOrigin,ray,hit)){float lightPdf=previousProbability.x*neeEnvironmentPdf(ray);float weight=previousDelta?1.0:previousPdf/max(previousPdf+lightPdf,1e-12);result+=throughput*environmentRadiance(ray,0.0)*weight;break;}
            if(bounce==0)firstHitDistance=min(hit.t,65504.0);
            RaySurface next=loadSurface(hit,rayOrigin,ray,pathFootprint+hit.t*.002);if(next.alphaMode>1.5&&neeRandom()>next.alpha){rayOrigin=next.position+ray*.0003;continue;}
            // Non-emissive hits cannot contribute emission, so no emitter lookup is needed.
            if((next.front||next.doubleSided)&&any(notEqual(next.emission,vec3(0)))){
                float emitterPdf=previousDelta?0.0:previousProbability.y*neeEmitterPdf(hit,previousOrigin,next.position,ray);
                float emissionWeight=previousDelta?1.0:previousPdf/max(previousPdf+emitterPdf,1e-12);
                result+=throughput*next.emission*emissionWeight;
            }
            if(next.unlit){result+=throughput*next.s.base;break;}
            bool continuation=bounce+1<bounces;vec3 V=-ray;vec2 probability;result+=throughput*neeLight(next,V,false,continuation,probability);if(!continuation)break;
            Surface s=next.s;float nv=max(dot(s.N,V),0.0);vec3 F=Fresnel(s,nv),kd=(1.0-F)*(1.0-s.metal)*s.base;
            float pd=max(averageColor(kd),0.0),ps=max(averageColor(F),0.0),total=pd+ps;if(total<=0.0)break;float specularProbability=ps/total;
            bool specular=neeRandom()<specularProbability;vec3 direction=specular?roughDirection(s,V):cosineDirection(s.N);bool delta=specular&&s.r<=.045;
            float pdf=neeBsdfPdf(s,V,direction,false);if(dot(direction,next.geometric)<=0.0||(!delta&&pdf<=0.0))break;
            throughput*=delta?F/max(specularProbability,1e-8):neeEval(s,V,direction,false)/pdf;
            if(any(isnan(throughput))||any(isinf(throughput)))break;
            previousProbability=probability;previousPdf=pdf;previousDelta=delta;previousOrigin=next.position;ray=direction;
            rayOrigin=next.position+next.geometric*max(.0002,length(next.position)*.000004)+ray*.0001;pathFootprint*=1.5;
        }
        sum+=max(result,vec3(0));hitDistanceSum+=firstHitDistance;
    }
    // NEE does not reuse the legacy reservoir seed. Carry the actual mean
    // first-secondary hit distance to the NRD input adapter instead.
    selected.w=hitDistanceSum/float(samples);
    return sum/float(samples);
}
vec3 sampledIndirect(Surface surface,vec3 geometric,vec3 position,vec3 origin,float footprint,out vec4 selected){return sampledIndirectBudget(surface,geometric,position,origin,footprint,int(dataFloat(95).w),int(dataFloat(68).y),selected);}
#endif
