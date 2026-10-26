// Optional transmission-only HDR exit. Reflection/GI continue their normal paths.
// Keep traversal inside the original mesh, including non-convex glass. Once a
// path leaves it, sample lighting HDR instead of traversing the rest of the scene.
bool hdrSelfTrace(vec3 o,vec3 d,int instance,out Hit h){
#if defined(HARDWARE_RAY_QUERY)
    rayQueryEXT query;rayQueryInitializeEXT(query,sceneAcceleration,gl_RayFlagsNoOpaqueEXT,255,o,0.0001,d,10000.0);
    RAY_LOOP while(rayQueryProceedEXT(query))if(rayQueryGetIntersectionTypeEXT(query,false)==gl_RayQueryCandidateIntersectionTriangleEXT&&int(rayQueryGetIntersectionInstanceCustomIndexEXT(query,false))==instance)rayQueryConfirmIntersectionEXT(query);
    if(rayQueryGetIntersectionTypeEXT(query,true)==gl_RayQueryCommittedIntersectionNoneEXT)return false;
    h.t=rayQueryGetIntersectionTEXT(query,true);h.instanceIndex=instance;h.triangleIndex=int(instanceAt(instance*10+9).z)+int(rayQueryGetIntersectionPrimitiveIndexEXT(query,true));h.bary=rayQueryGetIntersectionBarycentricsEXT(query,true);return true;
#else
    h.t=10000.0;h.instanceIndex=-1;meshTrace(instance,o,d,h);return h.instanceIndex>=0;
#endif
}
vec3 traceHdrGeneralTransmission(vec3 origin,vec3 ray,float footprint,float initialIor,vec3 absorption,float absorptionDistance,int channel,int instance,int material){
    uint key=transmissionKey(transmissionBaseKey,0xfffffffcu);
    if(initialIor<=1.0){recordTransmissionReceiver(origin+ray*10000.0,65504.0,key,vec3(1),vec3(0),-1.0,ray,vec3(1));return environmentRadiance(ray,0.0);}
    vec3 result=vec3(0),weight=vec3(1);bool guide=false;
    RAY_LOOP for(int bounce=0;bounce<128;++bounce){
        Hit hit;if(!hdrSelfTrace(origin,ray,instance,hit)){result+=weight*environmentRadiance(ray,0.0);break;}
        RaySurface surface=loadSurface(hit,origin,ray,footprint+hit.t*.002);
        weight*=absorb(absorption,hit.t,absorptionDistance);
        vec3 normal=surface.s.N;
        if(surface.s.r<=.12)normal=ConsistentGlassNormal(hit,normal,surface.geometric,ray);
        vec3 exitRay=GlassRefract(ray,normal,surface.geometric,initialIor);
        float f=dielectricReflectance(clamp(dot(-ray,normal),0.0,1.0),initialIor,1.0);
        if(dot(exitRay,exitRay)>1e-12){
            vec3 exiting=weight*(1.0-f);result+=exiting*environmentRadiance(exitRay,surface.s.r<=.12?0.0:surface.s.r);
            if(!guide){recordTransmissionReceiver(surface.position+exitRay*10000.0,65504.0,key,exiting,vec3(0),-1.0,exitRay,vec3(1));guide=true;}
        }
        weight*=f;if(max(weight.r,max(weight.g,weight.b))<.0005)break;
        ray=surface.s.r<=.12?SafeNormalize(reflect(ray,normal)):roughDirection(surface.s,-ray);
        origin=GlassRayOrigin(surface.position,surface.geometric,ray);
    }
    return max(result,vec3(0));
}
vec3 traceHdrConvexTransmission(vec3 origin,vec3 ray,float footprint,float initialIor,vec3 initialAbsorption,float initialDistance,int spectralChannel,int initialInstance,int initialMaterial){
    vec4 geometry=instanceAt(initialInstance*10+4);
    int count=int(geometry.y),offset=int(geometry.z);
    if(count<4)return traceHdrGeneralTransmission(origin,ray,footprint,initialIor,initialAbsorption,initialDistance,spectralChannel,initialInstance,initialMaterial);
    uint key=transmissionKey(transmissionBaseKey,0xfffffffdu);
    if(initialIor<=1.0){recordTransmissionReceiver(origin+ray*10000.0,65504.0,key,vec3(1),vec3(0),-1.0,ray,vec3(1));return environmentRadiance(ray,0.0);}
    mat4 inverse=instanceInverse(initialInstance);mat3 normals=transpose(mat3(inverse));
    vec3 result=vec3(0),weight=vec3(1);bool guide=false;
    RAY_LOOP for(int bounce=0;bounce<128;++bounce){
        vec3 localOrigin=(inverse*vec4(origin,1)).xyz,localRay=(inverse*vec4(ray,0)).xyz;
        float distance=1e30;vec3 outward=vec3(0);
        RAY_LOOP for(int facet=0;facet<count;++facet){
            vec4 plane=dataFloat(offset+facet);float denominator=dot(plane.xyz,localRay);
            if(denominator<=1e-12)continue;
            float t=(plane.w-dot(plane.xyz,localOrigin))/denominator;
            if(t>0.0&&t<distance){distance=t;outward=plane.xyz;}
        }
        if(distance==1e30){result+=weight*environmentRadiance(ray,0.0);break;}
        weight*=absorb(initialAbsorption,distance,initialDistance);
        vec3 position=origin+ray*distance,normal=-SafeNormalize(normals*outward);
        vec3 exitRay=GlassRefract(ray,normal,normal,initialIor);
        float f=dielectricReflectance(clamp(dot(-ray,normal),0.0,1.0),initialIor,1.0);
        if(dot(exitRay,exitRay)>1e-12){
            vec3 transmittedWeight=weight*(1.0-f);
            result+=transmittedWeight*environmentRadiance(exitRay,0.0);
            if(!guide){recordTransmissionReceiver(position+exitRay*10000.0,65504.0,key,transmittedWeight,vec3(0),-1.0,exitRay,vec3(1));guide=true;}
        }
        weight*=f;if(max(weight.r,max(weight.g,weight.b))<.0005)break;
        ray=SafeNormalize(reflect(ray,normal));origin=GlassRayOrigin(position,normal,ray);
    }
    return max(result,vec3(0));
}

vec3 traceHdrTransmission(vec3 o,vec3 r,float f,float i,vec3 a,float d,int c,int instance,int material){
    if(instanceAt(instance*10+4).y>=4.0)return traceHdrConvexTransmission(o,r,f,i,a,d,c,instance,material);
    return traceHdrGeneralTransmission(o,r,f,i,a,d,c,instance,material);
}
