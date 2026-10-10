uniform vec3 photonU,photonV,photonDirection;
uniform vec4 photonDomain;
uniform float photonStart,photonArea;
uniform bool straightPhotons;
void evaluatePhoton(){
    outputColor=vec4(0);outputLighting=vec4(0);outputTransmission=vec4(0);
    vec2 uv=gl_FragCoord.xy/viewport;
    vec3 origin=photonU*mix(photonDomain.x,photonDomain.z,uv.x)+photonV*mix(photonDomain.y,photonDomain.w,uv.y)+photonDirection*photonStart;
    vec3 ray=-photonDirection,flux=previousEye.rgb*photonArea,medium=vec3(1);float currentIor=1,mediumDistance=0;bool crossed=false;
    for(int step=0;step<12;++step){
        Hit hit;if(!trace(origin,ray,hit))return;
        RaySurface surface=loadSurface(hit,origin,ray,.0001);Surface s=surface.s;
        if(!straightPhotons)flux*=absorb(medium,hit.t,mediumDistance);
        if(s.trans<=.001){
            if(!crossed||surface.unlit||s.metal>.95)return;
            outputColor=vec4(surface.position,1);outputLighting=vec4(surface.geometric,1);outputTransmission=vec4(flux,1);return;
        }
        if(s.r>.12)return;
        crossed=true;
        if(straightPhotons){flux*=s.trans;}
        else{
            float target=surface.front?surface.ior:1.0;
            vec3 next=SafeRefract(ray,s.N,currentIor/target);
            if(dot(next,next)<1e-12){ray=SafeNormalize(reflect(ray,s.N));}
            else{
                float ci=clamp(dot(-ray,s.N),0.0,1.0),eta=currentIor/target,ct=sqrt(max(0.0,1.0-eta*eta*(1.0-ci*ci)));
                float rs=(currentIor*ci-target*ct)/max(currentIor*ci+target*ct,1e-8),rp=(target*ci-currentIor*ct)/max(target*ci+currentIor*ct,1e-8);
                float fresnel=abs(currentIor-target)<1e-6?0.0:.5*(rs*rs+rp*rp);
                flux*=(1.0-fresnel)*(surface.front?s.trans:1.0);
                ray=next;currentIor=target;medium=surface.front?surface.attenuation:vec3(1);mediumDistance=surface.front?surface.attenuationDistance:0.0;
            }
        }
        if(max(flux.r,max(flux.g,flux.b))<1e-10)return;
        float epsilon=max(.0002,length(surface.position)*.000004);
        origin=surface.position+surface.geometric*sign(dot(ray,surface.geometric))*epsilon+ray*.0001;
    }
}
