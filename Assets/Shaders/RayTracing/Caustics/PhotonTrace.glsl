// Frisvad et al., CGF 33(6), 2014, DOI 10.1111/cgf.12347.
// Photon Differential Splatting: emission Eq. 5-6, transfer Eq. 7-9.
uniform vec3 photonU,photonV,photonDirection;
uniform vec4 photonDomain;
uniform float photonStart,photonArea,photonSmoothing;
uniform bool packedSpectrum;
uniform int photonGrid;
// Blanchette & Agu 2012, section 4: seven visible wavelengths and Cauchy refraction.
// Wyman, Sloan & Shirley 2013 Eq.4 CIE fits, converted to linear sRGB.
// Signed colour matching weights are white-normalized; clamp only after all
// wavelengths are accumulated. RGB light/tint/absorption remain approximations.
float photonWavelength(int band){return .420+float(band)*(.280/6.0);}
vec3 photonSpectralWeight(int band){
    const vec3 weights[7]=vec3[7](vec3(0.044924242,-0.045622470,0.345080309),
        vec3(-0.043423930,-0.005160838,0.755525718),
        vec3(-0.308088940,0.478781167,0.010539895),
        vec3(0.156987347,0.585303221,-0.081473483),
        vec3(0.916528502,0.010785708,-0.026541927),
        vec3(0.228833932,-0.025297266,-0.002851059),
        vec3(0.004238847,0.001210478,-0.000279454));
    return weights[clamp(band,0,6)];
}
float photonIor(float nd,float dispersionValue,int band){
    if(band<0||dispersionValue<=0.0)return max(nd,1.0);
    const float lambdaF=.48613,lambdaD=.58756,lambdaC=.65627;
    float wavelength=photonWavelength(band);
    float b=(nd-1.0)*dispersionValue*.05/(1.0/(lambdaF*lambdaF)-1.0/(lambdaC*lambdaC));
    return max(1.0,nd+b*(1.0/(wavelength*wavelength)-1.0/(lambdaD*lambdaD)));
}
vec3 photonTransfer(vec3 dx,vec3 dw,float t,vec3 ray,vec3 geometric){
    vec3 offset=dx+t*dw;float denominator=dot(geometric,ray);
    return abs(denominator)>1e-7?offset-ray*(dot(geometric,offset)/denominator):vec3(0);
}
// Differentiate the mesh's normalized barycentric shading normal. The ray
// intersection derivative uses the geometric plane, not the shading normal.
vec3 photonNormalDerivative(Hit hit,vec3 dx,vec3 ray){
    int p=hit.triangleIndex*16,instance=hit.instanceIndex*10;
    mat3 model=mat3(mat4(instanceAt(instance+5),instanceAt(instance+6),instanceAt(instance+7),instanceAt(instance+8)));
    mat3 normalMatrix=transpose(mat3(instanceInverse(hit.instanceIndex)));
    vec3 e1=model*(triangleAt(p+1).xyz-triangleAt(p).xyz),e2=model*(triangleAt(p+2).xyz-triangleAt(p).xyz);
    float a=dot(e1,e1),b=dot(e1,e2),c=dot(e2,e2),det=a*c-b*b;
    if(det<=1e-16)return vec3(0);
    float du=(dot(dx,e1)*c-dot(dx,e2)*b)/det,dv=(dot(dx,e2)*a-dot(dx,e1)*b)/det;
    vec3 n0=normalMatrix*triangleAt(p+3).xyz,n1=normalMatrix*triangleAt(p+4).xyz,n2=normalMatrix*triangleAt(p+5).xyz;
    vec3 raw=n0*(1.0-hit.bary.x-hit.bary.y)+n1*hit.bary.x+n2*hit.bary.y;
    float magnitude=length(raw);if(magnitude<=1e-8)return vec3(0);
    vec3 n=raw/magnitude,dn=(n1-n0)*du+(n2-n0)*dv;
    dn=(dn-n*dot(n,dn))/magnitude;
    return dot(n,ray)>0.0?-dn:dn;
}
// Igehy 1999 ray differentials, as required by PDS section 3.2.
vec3 photonReflectDerivative(vec3 ray,vec3 dw,vec3 n,vec3 dn){
    return dw-2.0*((dot(dw,n)+dot(ray,dn))*n+dot(ray,n)*dn);
}
vec3 photonRefractDerivative(vec3 ray,vec3 dw,vec3 n,vec3 dn,float eta){
    float ci=clamp(dot(-ray,n),0.0,1.0),ct=sqrt(max(1.0-eta*eta*(1.0-ci*ci),1e-12));
    float dci=-dot(dw,n)-dot(ray,dn),mu=eta*ci-ct;
    return eta*dw+mu*dn+(eta-eta*eta*ci/ct)*dci*n;
}
void storePhoton(RaySurface receiver,int receiverId,vec3 flux,int channel,float distance,vec3 du,vec3 dv){
    outputColor=vec4(receiver.position,float(receiverId+1));outputLighting=vec4(receiver.geometric,distance);
    outputTransmission=vec4(flux,channel<0?1.0:float(channel+2));
    outputReservoir=vec4(du,0);outputReservoirWeight=vec4(dv,0);
}
void evaluatePhoton(){
    outputColor=vec4(0);outputLighting=vec4(0);outputTransmission=vec4(0);outputReservoir=vec4(0);outputReservoirWeight=vec4(0);
    ivec2 cell=ivec2(gl_FragCoord.xy);vec2 uv=gl_FragCoord.xy/viewport;int channel=-1;
    if(packedSpectrum){int index=cell.y*int(viewport.x)+cell.x,emitter=index/3;channel=(index%3)*3;
        if(emitter>=photonGrid*photonGrid)return;uv=(vec2(emitter%photonGrid,emitter/photonGrid)+.5)/float(photonGrid);}
    vec3 origin=photonU*mix(photonDomain.x,photonDomain.z,uv.x)+photonV*mix(photonDomain.y,photonDomain.w,uv.y)+photonDirection*photonStart;
    vec3 ray=-photonDirection,flux=previousEye.rgb*photonArea,medium=vec3(1);
    // Collimated source: zero directional derivatives (Eq. 6); positional
    // lengths 2*s*sqrt(Ae/(pi*Ne)) (Eq. 5). Photon flux already includes 1/Ne.
    float extent=2.0*photonSmoothing*sqrt(photonArea/3.141592654);
    vec3 du=photonU*extent,dv=photonV*extent,dwu=vec3(0),dwv=vec3(0);
    float currentIor=1,mediumDistance=0;bool crossed=false;
    // Keep full RGB power in the three anchors; spectral integration is done at splat time.
    for(int step=0;step<12;++step){
        Hit hit;if(!trace(origin,ray,hit))return;
        RaySurface surface=loadSurface(hit,origin,ray,.0001);Surface s=surface.s;
        du=photonTransfer(du,dwu,hit.t,ray,surface.geometric);dv=photonTransfer(dv,dwv,hit.t,ray,surface.geometric);
        flux*=absorb(medium,hit.t,mediumDistance);
        if(s.trans<=.001){if(!crossed||surface.unlit||s.metal>.95)return;storePhoton(surface,hit.instanceIndex,flux,channel,hit.t,du,dv);return;}
        if(s.r>.12||surface.unlit)return;
        crossed=true;bool exited=false;
        vec3 dnu=photonNormalDerivative(hit,du,ray),dnv=photonNormalDerivative(hit,dv,ray);
        float target=surface.front?photonIor(surface.ior,surface.dispersion,channel):1.0,eta=currentIor/target;
        vec3 next=SafeRefract(ray,s.N,eta);
        if(dot(next,next)<1e-12){
            dwu=photonReflectDerivative(ray,dwu,s.N,dnu);dwv=photonReflectDerivative(ray,dwv,s.N,dnv);ray=SafeNormalize(reflect(ray,s.N));
        }else{
            float fresnel=dielectricReflectance(clamp(dot(-ray,s.N),0.0,1.0),currentIor,target);
            // Weighted transmission branch: power has no radiance eta^2 factor.
            flux*=(1.0-fresnel)*(surface.front?s.base*s.trans:vec3(1));
            dwu=photonRefractDerivative(ray,dwu,s.N,dnu,eta);dwv=photonRefractDerivative(ray,dwv,s.N,dnv,eta);
            exited=!surface.front;ray=next;currentIor=target;medium=surface.front?surface.attenuation:vec3(1);mediumDistance=surface.front?surface.attenuationDistance:0.0;
        }
        if(exited){float epsilon=max(.0002,length(surface.position)*.000004);vec3 contactOrigin=surface.position-ray*(epsilon*4.0);Hit contact;
            if(contactTrace(contactOrigin,ray,epsilon*8.0,hit.instanceIndex,contact)){
                RaySurface receiver=loadSurface(contact,contactOrigin,ray,.0001);
                if(receiver.s.trans<=.001&&!receiver.unlit&&receiver.s.metal<=.95){float distance=max(dot(receiver.position-surface.position,ray),0.0);
                    storePhoton(receiver,contact.instanceIndex,flux,channel,0.0,photonTransfer(du,dwu,distance,ray,receiver.geometric),photonTransfer(dv,dwv,distance,ray,receiver.geometric));return;}}
        }
        if(max(flux.r,max(flux.g,flux.b))<1e-10)return;
        float epsilon=max(.0002,length(surface.position)*.000004);origin=surface.position+surface.geometric*sign(dot(ray,surface.geometric))*epsilon+ray*.0001;
    }
}
