vec3 BlinnPhongLight(vec3 N,vec3 V,vec3 L,vec3 albedo,float exponent,float strength)
{
    float nl=max(dot(N,L),0.0),nh=max(dot(N,SafeNormalize(L+V)),0.0);
    return max(diffuseStrength,0.0)*albedo*nl+max(strength,0.0)*(nl>0.0?pow(nh,max(exponent,1.0)):0.0);
}
vec3 PunctualBlinnPhongLighting(vec3 N,vec3 V,vec3 albedo,float exponent,float strength)
{
    vec3 result=vec3(0);
    for(int index=0;index<min(punctualCount,16);++index) {
        vec3 L,radiance;GetPunctualLight(index,L,radiance);
        result+=BlinnPhongLight(N,V,L,albedo,exponent,strength)*radiance;
    }
    return result;
}
