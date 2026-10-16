#if defined(PASS_TEMPORALOPAQUE)
#define PASS_TEMPORAL 1
#define NO_TRANSMISSION 1
#elif defined(PASS_FILTEROPAQUE)
#define PASS_FILTER 1
#define NO_TRANSMISSION 1
#endif
#if defined(VERTEX_SHADER)
void main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);gl_Position=vec4(p*2.0-1.0,0,1);}
#endif
#if defined(FRAGMENT_SHADER)
// Temporal moments and a-trous filtering adapted from RobotTraining_Physx.
uniform sampler2DArray surfaces,history,momentsImage,colorImage;
uniform samplerBuffer motionTransforms;
uniform bool objectMotionAvailable;
uniform int motionTransformCount;
uniform mat4 previousVP,currentVP;
uniform vec2 viewport;
uniform bool historyValid,cameraMoving,geometryMoving,lightingMoving,screenProbeGI,probeHistoryValid;
uniform int stepWidth,guideBank,momentOffset;
uniform bool firstPass,radianceCascadesGI,neeGI;
uniform bool roughReflectionReuse;
layout(location=0) out vec4 reflected;
layout(location=1) out vec4 lighting;
layout(location=2) out vec4 transmitted;
float luminance(vec3 c){return dot(c,vec3(.2126,.7152,.0722));}
vec4 guide(ivec2 p,int layer){int actual=layer<3?layer+guideBank*6:layer>=10&&layer<=12?(1-guideBank)*6+layer-10:(layer==6||layer==7)?9+guideBank*2+layer-6:layer;return texelFetch(surfaces,ivec3(p,actual),0);}
bool sharedGI(){return screenProbeGI||radianceCascadesGI;}
int giSpacing(){return radianceCascadesGI?1:4;}
// RC resolve writes fallback in Z and supported world reconstruction in W.
// This is a spatial reconstruction result, not a stochastic pixel estimate.
bool directCascade(ivec2 p){vec4 state=guide(p,7);return radianceCascadesGI&&state.z<.5&&state.w>=.0001&&guide(p,0).a>0.0;}

bool sharedReflection(ivec2 p){return roughReflectionReuse&&guide(p,1).w>=.75&&((uint(guide(p,2).a+.5)-1u)&4u)!=0u;}
bool compatible(ivec2 p,ivec2 q){vec4 a=guide(p,0),b=guide(q,0);vec4 n=guide(p,1),m=guide(q,1);return b.a>0.0&&dot(guide(p,2).xyz,guide(q,2).xyz)>.95&&dot(n.xyz,m.xyz)>.85&&abs(n.w-m.w)<.1;}
float toleranceAt(vec3 position){return max(length(dFdx(position))+length(dFdy(position)),.0001);}
vec3 clipHistory(vec3 color,vec3 center,vec3 extent){
    // Clip along the color difference, preserving its direction instead of
    // clamping each RGB component separately and shifting the hue.
    vec3 delta=color-center;vec3 normalized=abs(delta)/max(extent,vec3(.00001));
    float scale=max(max(normalized.x,normalized.y),normalized.z);
    return center+delta/max(scale,1.0);
}
#if defined(PASS_TEMPORAL)
layout(location=3) out vec4 reflectedMoments;
layout(location=4) out vec4 lightingMoments;
layout(location=5) out vec4 transmittedMoments;
vec4 accumulate(ivec2 p,int layer,out vec4 moments){
    vec4 current=guide(p,layer+3),position=guide(p,0),normal=guide(p,1);float l=luminance(current.rgb);vec2 m=vec2(l,l*l);float age=1.0;
    moments=vec4(m,0,age);
    if(layer==1&&directCascade(p)){moments.w=0.0;return current;}
    if(layer==0&&sharedReflection(p))return current;
    if(position.a<=0.0||((layer==0||layer==2)&&current.a<=0.0))return current;
    if(screenProbeGI&&layer==1){
        // Sparse donors correlate neighboring pixels. Reject isolated path
        // fireflies using compatible surfaces one donor period apart, while
        // retaining coherent bright indirect illumination.
        if(!neeGI){
        float values[9];int samples=0;float probeTolerance=toleranceAt(position.xyz);
        for(int y=-1;y<=1;++y)for(int x=-1;x<=1;++x){
            ivec2 q=clamp(p+ivec2(x,y)*8,ivec2(0),ivec2(viewport)-1);
            if(!compatible(p,q))continue;
            vec3 delta=guide(q,0).xyz-position.xyz;
            if(abs(dot(guide(p,2).xyz,delta))>max(probeTolerance*.5,.002))continue;
            values[samples++]=luminance(guide(q,4).rgb);
        }
        for(int i=1;i<samples;++i){float value=values[i];int j=i-1;while(j>=0&&values[j]>value){values[j+1]=values[j];--j;}values[j+1]=value;}
        if(samples>=5){float median=values[samples/2];float limit=max(median*4.0,median+.02);current.rgb*=min(1.0,limit/max(l,1e-6));}
        }
        l=luminance(current.rgb);m=vec2(l,l*l);moments=vec4(m,0,age);
        // Moving geometry invalidates raw probe radiance, not every validated
        // pixel history. Keep a short, clipped history on matching surfaces;
        // bounded light motion has its own clipped history; other edits reset.
        if(!probeHistoryValid&&!geometryMoving&&!lightingMoving)return current;
    }
    vec3 previousPosition=position.xyz,previousNormal=normal.xyz,previousFace=guide(p,2).xyz;
    float previousId=position.a;
    if(objectMotionAvailable){
        int id=int(position.a+.5);if(id<=0||id>=motionTransformCount)return current;
        int offset=id*5;vec4 metadata=texelFetch(motionTransforms,offset+4);
        if(metadata.x<.5)return current;
        mat4 transform=mat4(texelFetch(motionTransforms,offset),texelFetch(motionTransforms,offset+1),texelFetch(motionTransforms,offset+2),texelFetch(motionTransforms,offset+3));
        previousPosition=(transform*vec4(position.xyz,1)).xyz;
        mat3 normalTransform=transpose(inverse(mat3(transform)));
        previousNormal=normalize(normalTransform*normal.xyz);previousFace=normalize(normalTransform*previousFace);previousId=metadata.y;
    }
    // Scene-wide geometry changes invalidate raw probes, but should not
    // discard temporal convergence on an unchanged wall or floor.
    bool surfaceMoving=objectMotionAvailable
        ? distance(previousPosition,position.xyz)>1e-5||dot(previousNormal,normal.xyz)<.99999||dot(previousFace,guide(p,2).xyz)<.99999
        : geometryMoving;
    vec4 projected=previousVP*vec4(previousPosition,1);vec2 uv=projected.xy/max(projected.w,1e-20)*.5+.5;
    vec3 oldColor=vec3(0);vec2 oldMoments=vec2(0);float count=0.0,total=0.0;
    float tolerance=max(toleranceAt(position.xyz),toleranceAt(previousPosition));
    if(historyValid&&projected.w>0.0&&all(greaterThanEqual(uv,vec2(0)))&&all(lessThan(uv,vec2(1)))){
        vec2 qf=uv*viewport-.5,blend=fract(qf);ivec2 base=ivec2(floor(qf));
        for(int y=0;y<2;++y)for(int x=0;x<2;++x){ivec2 q=base+ivec2(x,y);if(any(lessThan(q,ivec2(0)))||any(greaterThanEqual(q,ivec2(viewport))))continue;
            vec4 oldPosition=guide(q,10),oldNormal=guide(q,11),old=texelFetch(history,ivec3(q,layer),0);
            if(oldPosition.a<=0.0||(objectMotionAvailable&&oldPosition.a!=previousId)||distance(oldPosition.xyz,previousPosition)>tolerance*2.5||dot(oldNormal.xyz,previousNormal)<.9||dot(guide(q,12).xyz,previousFace)<.95||abs(oldNormal.w-normal.w)>.1||((layer==0||layer==2)&&old.a<=0.0))continue;
            float w=(x==0?1.0-blend.x:blend.x)*(y==0?1.0-blend.y:blend.y);vec4 hm=texelFetch(history,ivec3(q,layer+momentOffset),0);
            // A clean world-space result must not seed pixel-space fallback history.
            if(layer==1&&radianceCascadesGI&&hm.w<=0.0)continue;
            oldColor+=old.rgb*w;oldMoments+=hm.xy*w;count+=hm.w*w;total+=w;
        }
    }
    if(total>.05){
        oldColor/=total;oldMoments/=total;count/=total;
        if(screenProbeGI&&layer==1&&probeHistoryValid&&guide(p,7).y<0.0){
            current.rgb=oldColor;
            moments=vec4(oldMoments,max(oldMoments.y-oldMoments.x*oldMoments.x,0.0)/max(count,1.0),count);
            return current;
        }
        bool signalChanged=false;
        if(lightingMoving||geometryMoving||(cameraMoving&&!(sharedGI()&&layer==1))){
        vec3 mean=vec3(0),square=vec3(0);float samples=0.0;
        for(int y=-1;y<=1;++y)for(int x=-1;x<=1;++x){ivec2 q=clamp(p+ivec2(x,y)*(sharedGI()&&layer==1?giSpacing():1),ivec2(0),ivec2(viewport)-1);if(!compatible(p,q))continue;
        if(sharedGI()&&layer==1&&abs(dot(guide(p,2).xyz,guide(q,0).xyz-position.xyz))>max(tolerance*.5,.002))continue;
        vec3 c=guide(q,layer+3).rgb;mean+=c;square+=c*c;samples+=1.0;}
        mean/=max(samples,1.0);vec3 deviation=sqrt(max(square/max(samples,1.0)-mean*mean,vec3(0)));vec3 extent=max(deviation*2.5,abs(mean)*.15+vec3(.02));
        // A moving object may change illumination/reflections on a static
        // receiver. React only where the new signal disagrees significantly
        // with history; noisy individual rays must not reset the whole room.
        signalChanged=any(greaterThan(abs(oldColor-mean),extent));
        if(lightingMoving||surfaceMoving||cameraMoving||signalChanged)oldColor=clipHistory(oldColor,mean,extent);
        }
        float motion=length(uv*viewport-(vec2(p)+.5));float limit=mix(surfaceMoving||signalChanged?16.0:48.0,8.0,clamp(motion*.1,0.0,1.0));
        // Reprojecting the same surface does not preserve a view-dependent
        // reflection/refraction when the camera moves. Smooth surfaces reset;
        // rough surfaces retain a short history to suppress stochastic noise.
        if((layer==0||layer==2)&&(cameraMoving||surfaceMoving||signalChanged)){
            bool glass=((uint(guide(p,2).a+.5)-1u)&1u)!=0u;
            // Only validated, slowly moving glass retains a short history.
            // Rapid motion / geometry / signal changes react in one frame.
            float shortHistory=glass&&!surfaceMoving&&!signalChanged&&!lightingMoving
                ?mix(3.0,1.0,clamp(motion/3.0,0.0,1.0)):1.0;
            limit=min(limit,mix(shortHistory,8.0,smoothstep(.04,.5,normal.w)));
        }
        if(layer==1&&(surfaceMoving||signalChanged))limit=min(limit,8.0);
        // Match history length to observed illumination change, rather than
        // forcing the entire room to reconverge during a small light edit.
        // Strong changes react in two frames; compatible diffuse receivers
        // retain up to sixteen samples, with neighborhood clipping above.
        // Smooth view-dependent signals still use the current frame.
        if(lightingMoving){
            float stableLimit=signalChanged?2.0:16.0;
            limit=min(limit,(layer==0||layer==2)?mix(1.0,min(stableLimit,8.0),smoothstep(.04,.5,normal.w)):stableLimit);
        }
        age=min(count+1.0,limit);
        current.rgb=mix(oldColor,current.rgb,1.0/age);m=mix(oldMoments,m,max(1.0/age,.1));
    }
    moments=vec4(m,max(m.y-m.x*m.x,0.0)/age,age);return current;
}
void main(){ivec2 p=ivec2(gl_FragCoord.xy);reflected=accumulate(p,0,reflectedMoments);lighting=accumulate(p,1,lightingMoments);
#if !defined(NO_TRANSMISSION)
transmitted=accumulate(p,2,transmittedMoments);
#endif
}
#elif defined(PASS_FILTER)
float giConnection(ivec2 p,ivec2 q,vec3 origin,vec3 face,float tolerance){
    if(stepWidth<4||length(vec2(q-p))<=4.0)return 1.0;
    vec3 target=guide(q,0).xyz;
    int taps=length(vec2(q-p))>12.0?2:1;
    for(int tap=1;tap<=2;++tap){
        if(tap>taps)break;
        vec3 expected=mix(origin,target,float(tap)/float(taps+1));
        vec4 clip=currentVP*vec4(expected,1);
        if(clip.w<=0.0)return 0.0;
        vec2 uv=clip.xy/clip.w*.5+.5;
        if(any(lessThan(uv,vec2(0)))||any(greaterThanEqual(uv,vec2(1))))return 0.0;
        vec4 surface=guide(ivec2(uv*viewport),0);
        if(surface.a<=0.0||abs(dot(face,surface.xyz-expected))>max(tolerance*2.0,.002))return 0.0;
    }
    return 1.0;
}
void main(){
    ivec2 p=ivec2(gl_FragCoord.xy);
    reflected=texelFetch(colorImage,ivec3(p,0),0);
    lighting=texelFetch(colorImage,ivec3(p,1),0);
#if defined(NO_TRANSMISSION)
    transmitted=vec4(0);
#else
    transmitted=texelFetch(colorImage,ivec3(p,2),0);
#endif
    vec4 position=guide(p,0),normal=guide(p,1);float tolerance=toleranceAt(position.xyz);
    if(position.a<=0.0)return;
    bool filterLighting=!directCascade(p);
    bool smoothGlass=((uint(guide(p,2).a+.5)-1u)&1u)!=0u&&normal.w<.12;
    bool filterReflection=!sharedReflection(p)&&reflected.a>0.0&&(normal.w>.045||smoothGlass)&&!(normal.w<.12&&stepWidth>1);
#if defined(NO_TRANSMISSION)
    const bool filterTransmission=false;
#else
    bool filterTransmission=transmitted.a>0.0&&!(normal.w<.12&&stepWidth>1);
#endif
    if(!filterLighting&&!filterReflection&&!filterTransmission)return;
    // All three signals use the same position/normal/roughness tests. Share
    // neighborhood traversal and guide reads while retaining separate variance.
    vec3 mean=vec3(0),square=vec3(0);float count=0.0;
    for(int y=-1;y<=1;++y)for(int x=-1;x<=1;++x){
        ivec2 q=clamp(p+ivec2(x,y),ivec2(0),ivec2(viewport)-1);
        if(!compatible(p,q))continue;
        float giLuminance=filterLighting?luminance(texelFetch(colorImage,ivec3(q,1),0).rgb):0.0;
        if(filterLighting&&sharedGI()){
            // A 3x3 pixel window can see only one shared probe and report zero
            // variance inside a firefly patch. Measure independent donors one
            // probe spacing apart so cold/moving surfaces can be filtered.
            ivec2 donor=clamp(p+ivec2(x,y)*giSpacing(),ivec2(0),ivec2(viewport)-1);
            if(compatible(p,donor)&&abs(dot(guide(p,2).xyz,guide(donor,0).xyz-position.xyz))<=max(tolerance*.5,.002))
                giLuminance=luminance(texelFetch(colorImage,ivec3(donor,1),0).rgb);
        }
        vec3 value=vec3(filterReflection?luminance(texelFetch(colorImage,ivec3(q,0),0).rgb):0.0,
                        giLuminance,
                        filterTransmission?luminance(texelFetch(colorImage,ivec3(q,2),0).rgb):0.0);
        mean+=value;square+=value*value;count+=1.0;
    }
    mean/=max(count,1.0);vec3 spatial=max(square/max(count,1.0)-mean*mean,vec3(0));
    vec4 mr=texelFetch(momentsImage,ivec3(p,momentOffset),0),ml=texelFetch(momentsImage,ivec3(p,momentOffset+1),0);
#if defined(NO_TRANSMISSION)
    vec4 mt=vec4(0);
#else
    vec4 mt=texelFetch(momentsImage,ivec3(p,momentOffset+2),0);
#endif
    vec3 variance=max(vec3(mr.z,ml.z,mt.z),spatial*(firstPass?min(vec3(1),4.0/max(vec3(mr.w,ml.w,mt.w),vec3(1))):vec3(.25)));
    if(sharedGI())variance.y=max(variance.y,spatial.y*.5);
    vec3 sigma=4.0*sqrt(variance+vec3(1e-6))+vec3(.01);
    vec3 centerLuminance=vec3(luminance(reflected.rgb),luminance(lighting.rgb),luminance(transmitted.rgb));
    vec3 sumReflection=vec3(0),sumLighting=vec3(0),sumTransmission=vec3(0),total=vec3(0);
    float kernel[5]=float[5](1,4,6,4,1);vec3 face=guide(p,2).xyz;
    float relativeNoise=sqrt(max(ml.z,0.0))/max(luminance(lighting.rgb),.02);
    float confidence=smoothstep(8.0,32.0,ml.w)*(1.0-smoothstep(.08,.35,relativeNoise));
    int giStride=firstPass?1:int(round(mix(4.0,1.0,confidence)));
    for(int y=-2;y<=2;++y)for(int x=-2;x<=2;++x){
        ivec2 q=clamp(p+ivec2(x,y)*stepWidth,ivec2(0),ivec2(viewport)-1);
        bool surfaceCompatible=compatible(p,q);
        vec3 delta=guide(q,0).xyz-position.xyz;
        float spatialWeight=kernel[x+2]*kernel[y+2]*pow(max(dot(normal.xyz,guide(q,1).xyz),0.0),64.0);
        spatialWeight*=exp(-abs(dot(face,delta))/max(tolerance*.5,.0001));
        vec4 r=filterReflection?texelFetch(colorImage,ivec3(q,0),0):vec4(0);
        ivec2 giPixel=sharedGI()?clamp(p+ivec2(x,y)*stepWidth*giStride,ivec2(0),ivec2(viewport)-1):q;
        vec4 l=filterLighting?texelFetch(colorImage,ivec3(giPixel,1),0):vec4(0);
        vec4 t=filterTransmission?texelFetch(colorImage,ivec3(q,2),0):vec4(0);
        vec3 weight=spatialWeight*exp(-abs(centerLuminance-vec3(luminance(r.rgb),luminance(l.rgb),luminance(t.rgb)))/sigma);
        if(filterLighting&&sharedGI()){
            vec4 giNormal=guide(giPixel,1);vec3 giDelta=guide(giPixel,0).xyz-position.xyz;
            float giSpatial=compatible(p,giPixel)?kernel[x+2]*kernel[y+2]*pow(max(dot(normal.xyz,giNormal.xyz),0.0),64.0)*exp(-abs(dot(face,giDelta))/max(tolerance*.5,.0001)):0.0;
            if(giSpatial>0.0)giSpatial*=giConnection(p,giPixel,position.xyz,face,tolerance);
            weight.y=giSpatial*exp(-abs(centerLuminance.y-luminance(l.rgb))/sigma.y);
        }else if(!surfaceCompatible)weight.y=0.0;
        if(!filterLighting)weight.y=0.0;
        if(!surfaceCompatible)weight.xz=vec2(0);
        // A small, same-object neighborhood keeps glass silhouettes sharp.
        if(smoothGlass&&(abs(x)>1||abs(y)>1||guide(q,0).a!=position.a))weight.xz=vec2(0);
        if(!filterReflection||r.a<=0.0)weight.x=0.0;
        if(!filterTransmission||t.a<=0.0)weight.z=0.0;
        sumReflection+=r.rgb*weight.x;sumLighting+=l.rgb*weight.y;sumTransmission+=t.rgb*weight.z;total+=weight;
    }
    if(filterReflection&&total.x>0.0)reflected.rgb=mix(reflected.rgb,sumReflection/total.x,smoothGlass&&firstPass?min(1.0,2.0/max(mr.w,1.0)):1.0);
    // Limit spatial feedback as temporal confidence grows. Repeatedly
    // feeding a full spatial blur into converged history erodes room detail.
    if(filterLighting&&total.y>0.0)lighting.rgb=mix(lighting.rgb,sumLighting/total.y,firstPass?min(1.0,4.0/max(ml.w,1.0)):1.0);
    if(filterTransmission&&total.z>0.0)transmitted.rgb=mix(transmitted.rgb,sumTransmission/total.z,smoothGlass&&firstPass?min(1.0,2.0/max(mt.w,1.0)):1.0);
    // Validity and the current shadow bitmask remain unchanged.
}
#endif
#endif
