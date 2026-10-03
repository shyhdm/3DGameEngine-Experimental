// =================== Vertex ===================
#if defined(VERTEX_SHADER)
layout(location = 0) in vec3 position;
layout(location = 3) in vec2 batchSurface;
layout(location = 4) in mat4 instanceModel;
layout(location = 9) in vec4 instanceColor;
uniform bool instanceColors;
layout(location = 8) in float transformIndex;
uniform mat4 model;
uniform bool instanced;
uniform mat4 instanceRotation;
uniform bool uniformScaleInstances;
uniform bool indexedTransforms;
uniform samplerBuffer transformMatrices;
mat4 GetIndexedModel()
{
    int first = int(transformIndex + 0.5) * 4;
    return mat4(texelFetch(transformMatrices,first),texelFetch(transformMatrices,first+1),texelFetch(transformMatrices,first+2),texelFetch(transformMatrices,first+3));
}
mat4 GetObjectModel() { return indexedTransforms ? GetIndexedModel() : (instanced ? instanceModel * instanceRotation : model); }
uniform mat4 lightSpaceMatrix;
#if defined(PASS_COLLISION)
layout(location=1) in vec3 color;
uniform mat4 mvp;
out vec3 collisionColor;
uniform bool overrideCollisionColor;
uniform vec3 collisionTint;
void main() { collisionColor=overrideCollisionColor?collisionTint:color; gl_Position=mvp*vec4(position,1.0); }
#elif defined(PASS_OUTLINE)
void main()
{
    vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);
    gl_Position=vec4(p*2.0-1.0,0.0,1.0);
}
#elif defined(PASS_WIREFRAME)
uniform mat4 mvp;
void main() { gl_Position=mvp*vec4(position,1.0); }
#elif defined(PASS_SELECTION)
uniform mat4 mvp;
void main() { gl_Position=mvp*vec4(position,1.0); }
#elif defined(PASS_SHADOW)
void main() { gl_Position = lightSpaceMatrix * GetObjectModel() * vec4(position,1.0); }
#else
layout(location = 1) in vec3 normal;
uniform bool softGpu;
uniform samplerBuffer softPositions;
uniform usamplerBuffer softRanges;
uniform usamplerBuffer softFaces;

vec3 GetNormal()
{
    if(!softGpu) return normal;
    uvec2 range=texelFetch(softRanges,gl_VertexID).rg;
    vec3 sum=vec3(0.0);
    for(uint j=0u;j<range.y;++j)
    {
        int offset=int(range.x+j*3u);
        int a=int(texelFetch(softFaces,offset).r);
        int b=int(texelFetch(softFaces,offset+1).r);
        int c=int(texelFetch(softFaces,offset+2).r);
        vec3 p=texelFetch(softPositions,a).xyz;
        vec3 q=texelFetch(softPositions,b).xyz;
        vec3 r=texelFetch(softPositions,c).xyz;
        sum+=cross(q-p,r-p);
    }
    return dot(sum,sum)>1e-16 ? normalize(sum) : vec3(0,1,0);
}
layout(location = 2) in vec2 texCoord;
uniform mat4 mvp;
out VS_OUT
{
    vec4 lightPosition;
    vec2 uv;
    vec3 worldPosition;
    vec3 worldNormal;
    vec3 tint;
    flat vec2 surface;
} v;
void main()
{
    mat4 objectModel = GetObjectModel();
    vec4 worldPosition = objectModel * vec4(position,1.0);
    v.lightPosition = lightSpaceMatrix * worldPosition;
    v.uv = texCoord;
    v.worldPosition = worldPosition.xyz;
    // The explicit uniform-scale contract avoids the per-vertex inverse for rigid instances.
    v.worldNormal = uniformScaleInstances ? mat3(objectModel) * GetNormal() : transpose(inverse(mat3(objectModel))) * GetNormal();
    v.tint = instanceColors ? instanceColor.rgb : vec3(1.0);
    v.surface = batchSurface;
    gl_Position = (instanced || indexedTransforms) ? (mvp * objectModel * vec4(position,1.0)) : (mvp * vec4(position,1.0));
}
#endif
#endif

// =================== Fragment ===================
#if defined(FRAGMENT_SHADER)
#if defined(PASS_COLLISION)
in vec3 collisionColor;
out vec4 outputColor;
void main() { outputColor=vec4(collisionColor,1.0); }
#elif defined(PASS_WIREFRAME)
out vec4 outputColor;
void main() { outputColor=vec4(0.0,0.0,0.0,1.0); }
#elif defined(PASS_SELECTION)
out vec4 outputColor;
void main() { outputColor=vec4(1.0); }
#elif defined(PASS_OUTLINE)
uniform sampler2D selectionMask;
uniform sampler2D selectionDepth;
uniform sampler2D sceneDepth;
uniform vec3 outlineColor;
out vec4 outputColor;
void main()
{
    ivec2 p=ivec2(gl_FragCoord.xy);
    ivec2 size=textureSize(selectionMask,0);
    if(texelFetch(selectionMask,p,0).r>0.5) discard;
    float edge=0.0;
    for(int x=-2;x<=2;++x)
        for(int y=-2;y<=2;++y)
        {
            if(x*x+y*y>4) continue;
            ivec2 q=p+ivec2(x,y);
            if(any(lessThan(q,ivec2(0))) || any(greaterThanEqual(q,size))) continue;
            if(texelFetch(selectionMask,q,0).r<0.5) continue;
            float objectDepth=texelFetch(selectionDepth,q,0).r;
            // 不把遮挡截断处当轮廓，也不把向外扩展的线画到前景物体上。
            const float tolerance=0.000002;
            if(objectDepth>texelFetch(sceneDepth,q,0).r+tolerance) continue;
            if(objectDepth>texelFetch(sceneDepth,p,0).r+tolerance) continue;
            edge=1.0;
        }
    if(edge<0.5) discard;
    outputColor=vec4(outlineColor,1.0);
}
#elif defined(PASS_SHADOW)
void main() {}
#else
in VS_OUT
{

    vec4 lightPosition;
    vec2 uv;
    vec3 worldPosition;
    vec3 worldNormal;
    vec3 tint;
    flat vec2 surface;
} i;

uniform sampler2D baseTexture;
uniform bool hasBaseTexture;
uniform sampler2D normalTexture,metallicTexture,roughnessTexture,aoTexture,emissiveTexture;
uniform bool hasNormalTexture,hasMetallicTexture,hasRoughnessTexture,hasAoTexture,hasEmissiveTexture;
uniform float normalScale = 1.0;
uniform float aoStrength = 1.0;
uniform vec3 emissiveColor = vec3(1.0);
uniform float emissiveStrength = 0.0;
uniform vec2 textureTiling;
uniform vec2 texturePatternCells;
uniform sampler2D shadowMap;
uniform bool hasShadowMap;
uniform float shadowStrength;
uniform float shadowBias;
uniform int shadowFilterRadius;
uniform vec3 materialColor;
uniform vec3 cameraPosition;
uniform vec3 lightDirection;
uniform vec3 lightColor;
uniform float ambientStrength;
uniform float diffuseStrength;
uniform float specularStrength;
uniform float shininess;
uniform bool dynamicBatch;
uniform float metallic;
uniform float roughness;
uniform int metallicChannel=0,roughnessChannel=0;
// 0: Lambert + Blinn-Phong; 1: metallic-roughness Cook-Torrance GGX.
uniform int lightingModel = 1;
uniform float exposureEV = 0.76;
uniform float environmentStrength = 0.60;
uniform bool hasEnvironmentMap = false;
uniform samplerCube environmentIrradiance,environmentSpecular;
uniform sampler2D environmentBrdf;
uniform float environmentMaxLod = 7.0;

out vec4 outputColor;

vec3 SafeNormalize(vec3 value)
{
    return value * inversesqrt(max(dot(value, value), 0.00000001));
}

vec3 SrgbToLinear(vec3 c)
{
    return mix(c/12.92,pow((c+0.055)/1.055,vec3(2.4)),step(vec3(0.04045),c));
}
vec3 LinearToSrgb(vec3 c)
{
    return mix(12.92*c,1.055*pow(c,vec3(1.0/2.4))-0.055,step(vec3(0.0031308),c));
}
float GeometryGGX(float cosine,float alpha2)
{
    return 2.0*cosine/max(cosine+sqrt(alpha2+(1.0-alpha2)*cosine*cosine),0.000001);
}

// Low-frequency sky/ground approximation; not a cubemap or prefiltered IBL.
vec3 EnvironmentColor(float up)
{
    return mix(vec3(0.12,0.10,0.08),vec3(0.25,0.30,0.40),clamp(up*0.5+0.5,0.0,1.0));
}
vec3 EnvironmentLight(vec3 N,vec3 V,vec3 albedo,vec3 f0,float metal,float r)
{
    float nv=max(dot(N,V),0.0);
    if(hasEnvironmentMap&&lightingModel==1) {
        vec3 F=f0+(max(vec3(1.0-r),f0)-f0)*pow(1.0-nv,5.0);
        vec3 diffuse=(1.0-F)*(1.0-metal)*albedo*texture(environmentIrradiance,N).rgb*max(ambientStrength,0.0);
        vec3 reflected=textureLod(environmentSpecular,reflect(-V,N),r*environmentMaxLod).rgb;
        vec2 brdf=texture(environmentBrdf,vec2(nv,r)).rg;
        vec3 specular=reflected*(f0*brdf.x+brdf.y);
        return (diffuse+specular)*max(environmentStrength,0.0);
    }
    vec3 F=f0+(max(vec3(1.0-r),f0)-f0)*pow(1.0-nv,5.0);
    vec3 diffuse=(1.0-F)*(1.0-metal)*albedo*EnvironmentColor(N.y)*max(ambientStrength,0.0);
    vec3 R=reflect(-V,N);
    vec3 reflected=mix(EnvironmentColor(R.y),EnvironmentColor(0.0),r*r);
    vec3 specular=reflected*F*(1.0-0.5*r);
    return (diffuse+specular)*max(environmentStrength,0.0);
}
vec3 DisplayColor(vec3 radiance)
{
    vec3 exposed=max(radiance,vec3(0.0))*exp2(clamp(exposureEV,-6.0,6.0));
    return LinearToSrgb(exposed/(1.0+exposed));
}

vec3 MaterialNormal(vec3 N,vec2 uv)
{
    // Reconstruct a tangent frame from position/UV derivatives, including mirrored UVs.
    vec3 dx=dFdx(i.worldPosition),dy=dFdy(i.worldPosition);
    vec2 tx=dFdx(uv),ty=dFdy(uv);
    float determinant=tx.x*ty.y-tx.y*ty.x;
    if(!hasNormalTexture || abs(determinant)<1e-10) return N;
    vec3 T=(dx*ty.y-dy*tx.y)/determinant;
    vec3 B=(dy*tx.x-dx*ty.x)/determinant;
    T-=N*dot(N,T);
    if(dot(T,T)<1e-12 || dot(B,B)<1e-12) return N;
    T=SafeNormalize(T);
    float handedness=dot(cross(N,T),B)<0.0?-1.0:1.0;
    B=cross(N,T)*handedness;
    vec3 mapped=texture(normalTexture,uv).xyz*2.0-1.0;
    mapped.xy*=max(normalScale,0.0);
    if(dot(mapped,mapped)<1e-12) return N;
    return SafeNormalize(mat3(T,B,N)*mapped);
}

float CalculateShadow(vec3 N, vec3 L)
{
    if (!hasShadowMap || i.lightPosition.w <= 0.0) return 0.0;
    vec3 projected = i.lightPosition.xyz / i.lightPosition.w * 0.5 + 0.5;
    float bias = max(max(shadowBias, 0.0) * (1.0 - max(dot(N,L),0.0)), max(shadowBias, 0.00005) * 0.5);
    vec2 shadowSize = vec2(textureSize(shadowMap,0));
    vec2 texel = 1.0 / shadowSize;
    // Correct each PCF tap to the receiver plane at the sampled texel.
    vec3 dx = dFdx(projected), dy = dFdy(projected);
    float determinant = dx.x * dy.y - dx.y * dy.x;
    vec2 depthGradient = vec2(0.0);
    if (abs(determinant) > 1e-12)
        depthGradient = vec2(dy.y * dx.z - dx.y * dy.z,
                             dx.x * dy.z - dy.x * dx.z) / determinant;
    // Evaluate derivatives before the per-fragment coverage branch.
    if (any(lessThan(projected, vec3(0.0))) || any(greaterThan(projected, vec3(1.0)))) return 0.0;
    // Fractional tent PCF: compare depths first, then interpolate visibility.
    // Snapping the entire filter to a texel produces visible stair steps.
    vec2 texelPosition = projected.xy * shadowSize - 0.5;
    vec2 base = floor(texelPosition);
    vec2 fraction = fract(texelPosition);
    int radius = clamp(shadowFilterRadius,0,3);
    float support = float(radius + 1);
    float shadow = 0.0, totalWeight = 0.0;
    for (int x=-radius; x<=radius+1; ++x)
        for (int y=-radius; y<=radius+1; ++y)
        {
            vec2 weightXY = max(vec2(support) - abs(vec2(x,y) - fraction), vec2(0.0));
            float weight = weightXY.x * weightXY.y;
            vec2 sampleUV = (base + vec2(x,y) + 0.5) * texel;
            float depth = texture(shadowMap,sampleUV).r;
            float receiverDepth = projected.z + dot(depthGradient, sampleUV - projected.xy);
            shadow += (receiverDepth-bias > depth ? 1.0 : 0.0) * weight;
            totalWeight += weight;
        }
    return shadow/max(totalWeight,0.00001)*clamp(shadowStrength,0.0,1.0);
}
void main()
{
    vec3 geometricNormal=SafeNormalize(i.worldNormal);
    if(!gl_FrontFacing) geometricNormal=-geometricNormal;
    vec2 uv=i.uv*textureTiling;
    vec3 N=MaterialNormal(geometricNormal,uv);
    vec3 L=SafeNormalize(-lightDirection);
    vec3 V=SafeNormalize(cameraPosition-i.worldPosition);
    vec3 H=SafeNormalize(L+V);
    // Color, normal, AO and emissive maps are usable by either model.
    vec3 albedo=SrgbToLinear(clamp(materialColor*i.tint,0.0,1.0));
    if(hasBaseTexture) albedo*=SrgbToLinear(texture(baseTexture,uv).rgb);
    float ao=hasAoTexture?mix(1.0,texture(aoTexture,uv).r,clamp(aoStrength,0.0,1.0)):1.0;
    vec3 emission=SrgbToLinear(clamp(emissiveColor,0.0,1.0))*max(emissiveStrength,0.0);
    if(hasEmissiveTexture) emission*=SrgbToLinear(texture(emissiveTexture,uv).rgb);
    vec3 illumination=max(lightColor,vec3(0.0));
    float nl=max(dot(N,L),0.0),nv=max(dot(N,V),0.0);
    float nh=max(dot(N,H),0.0),vh=max(dot(V,H),0.0);
    float shadow=CalculateShadow(geometricNormal,L);
    if(lightingModel==0)
    {
        // Traditional Lambert diffuse + Blinn-Phong highlight. No metallic/roughness conversion.
        float exponent=dynamicBatch?i.surface.y:shininess;
        float strength=dynamicBatch?i.surface.x:specularStrength;
        float highlight=nl>0.0?pow(nh,max(exponent,1.0)):0.0;
        vec3 diffuse=max(diffuseStrength,0.0)*albedo*illumination*nl;
        vec3 specular=max(strength,0.0)*highlight*illumination;
        vec3 ambient=(max(ambientStrength,0.0)*albedo*illumination+
                      EnvironmentLight(N,V,albedo,vec3(0.04),0.0,0.5))*ao;
        outputColor=vec4(DisplayColor(ambient+(1.0-shadow)*(diffuse+specular)+emission),1.0);
        return;
    }
    float metal=clamp(metallic*(hasMetallicTexture?texture(metallicTexture,uv)[clamp(metallicChannel,0,3)]:1.0),0.0,1.0);
    float r=clamp(roughness*(hasRoughnessTexture?texture(roughnessTexture,uv)[clamp(roughnessChannel,0,3)]:1.0),0.08,1.0);
    vec3 f0=mix(vec3(0.04),albedo,metal);
    vec3 F=f0+(1.0-f0)*pow(1.0-vh,5.0);
    vec3 kD=(1.0-F)*(1.0-metal);
    float alpha2=pow(r,4.0);
    float denominator=nh*nh*(alpha2-1.0)+1.0;
    float D=alpha2/(3.14159265*denominator*denominator);
    float G=GeometryGGX(nv,alpha2)*GeometryGGX(nl,alpha2);
    vec3 specular=D*G*F/max(4.0*nv*nl,0.000001);
    vec3 direct=(kD*albedo/3.14159265+specular)*illumination*nl;
    // AO affects ambient only; emissive is independent of light, shadows and AO.
    vec3 ambientF=f0+(1.0-f0)*pow(1.0-nv,5.0);
    vec3 ambient=max(ambientStrength,0.0)*(1.0-ambientF)*(1.0-metal)*albedo*illumination*ao;
    if(hasEnvironmentMap)ambient=EnvironmentLight(N,V,albedo,f0,metal,r)*ao;
    else ambient+=EnvironmentLight(N,V,albedo,f0,metal,r)*ao;
    vec3 linearColor=max(ambient+(1.0-shadow)*direct+emission,vec3(0.0));
    outputColor=vec4(DisplayColor(linearColor),1.0);
}

#endif
#endif
