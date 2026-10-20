#version 460
layout(local_size_x=64) in;
layout(std430,binding=0) readonly buffer BindVertices {vec4 bindData[];};
layout(std430,binding=1) readonly buffer Bones {vec4 boneData[];};
layout(std430,binding=2) writeonly buffer PosedVertices {vec4 vertices[];};
layout(std430,binding=3) buffer RayTriangles {vec4 triangles[];};
layout(push_constant) uniform SkinConfig {uint firstTriangle;uint vertexCount;uint jointCount;uint unused;} config;
vec4 terrainSample(ivec2 p){return boneData[p.y*int(bindData[13].x)+p.x];}
float terrainHeight(vec2 c){
    float n=bindData[8].w;c=clamp(c,vec2(0),vec2(n));
    ivec2 p=min(ivec2(c),ivec2(n)-1);vec2 f=c-vec2(p);
    float a=terrainSample(p).x,b=terrainSample(p+ivec2(1,0)).x;
    float e=terrainSample(p+ivec2(0,1)).x,d=terrainSample(p+ivec2(1,1)).x;
    return f.x+f.y<=1?a+(b-a)*f.x+(e-a)*f.y:d+(e-d)*(1-f.x)+(b-d)*(1-f.y);
}
void terrainTriangle(uint firstVertex){
    mat4 world=mat4(bindData[0],bindData[1],bindData[2],bindData[3]);
    mat4 textureMatrix=mat4(bindData[4],bindData[5],bindData[6],bindData[7]);
    vec4 rect=bindData[8],edges=bindData[9],bounds=bindData[10],limits=bindData[11],camera=bindData[12];
    uint triangle=(config.firstTriangle+firstVertex/3)*16;
    for(uint corner=0;corner<3;++corner){
        vec3 point=bindData[16+firstVertex+corner].xyz;
        vec2 c=min(rect.xy+point.xz*rect.z,limits.xy);float edge=1;
        if(c.x<=0)edge=max(edge,edges.x);if(c.x>=rect.w)edge=max(edge,edges.y);
        if(c.y<=0)edge=max(edge,edges.z);if(c.y>=rect.w)edge=max(edge,edges.w);
        if(edge>1)c=floor(c/(rect.z*edge))*(rect.z*edge);
        vec3 original=vec3(c.x/rect.w-.5,.5+terrainHeight(c),c.y/rect.w-.5);
        float distance=length((world*vec4(original,1)).xyz-camera.xyz);
        float a=clamp((distance-limits.z*edge)/((limits.w-limits.z)*edge),0,1);
        vec2 target=floor(c/(2*rect.z*edge))*(2*rect.z*edge);
        if(c.x>=rect.w)target.x=c.x;if(c.y>=rect.w)target.y=c.y;
        float height=mix(terrainHeight(c),terrainHeight(target),a);
        c=mix(c,target,a);vec2 clipped=clamp(c,(bounds.xy+.5)*rect.w,(bounds.zw+.5)*rect.w);
        if(any(notEqual(clipped,c)))height=terrainHeight(clipped);c=clipped;
        vec3 position=vec3(c.x/rect.w-.5,.5+height,c.y/rect.w-.5);
        if(point.y<0&&(c.x<=0||c.y<=0||c.x>=rect.w||c.y>=rect.w))position.y-=camera.w;
        vec2 l=max(c-vec2(1,0),vec2(0)),r=min(c+vec2(1,0),vec2(rect.w));
        vec2 b=max(c-vec2(0,1),vec2(0)),t=min(c+vec2(0,1),vec2(rect.w));
        vec3 normal=normalize(cross(vec3(0,terrainHeight(t)-terrainHeight(b),(t.y-b.y)/rect.w),vec3((r.x-l.x)/rect.w,terrainHeight(r)-terrainHeight(l),0)));
        vec3 local=(textureMatrix*vec4(position,1)).xyz;vec2 uv=vec2(local.x/200+.5,.5-local.z/200);
        ivec2 p=min(ivec2(c),ivec2(rect.w)-1);vec2 f=c-vec2(p);
        vec3 color=mix(mix(terrainSample(p).yzw,terrainSample(p+ivec2(1,0)).yzw,f.x),mix(terrainSample(p+ivec2(0,1)).yzw,terrainSample(p+ivec2(1,1)).yzw,f.x),f.y);
        uvec3 rgb=uvec3(round(clamp(color,0,1)*255));
        vertices[firstVertex+corner]=vec4(position,1);
        triangles[triangle+corner].xyz=position;triangles[triangle+3+corner].xyz=normal;
        triangles[triangle+2+corner].w=float(rgb.x|(rgb.y<<8)|(rgb.z<<16));
        vec2 scaled=uv*bindData[14].xy,rotation=bindData[15].xy;
        vec2 mapped=vec2(rotation.x*scaled.x-rotation.y*scaled.y,rotation.y*scaled.x+rotation.x*scaled.y)+bindData[14].zw;
        if(corner==0)triangles[triangle+7].xy=mapped;
        else if(corner==1)triangles[triangle+7].zw=mapped;
        else triangles[triangle+8].xy=mapped;
        for(uint channel=0;channel<3;++channel){uint component=(channel*3+corner)*2;triangles[triangle+10+component/4][component%4]=uv.x;triangles[triangle+10+component/4][component%4+1]=uv.y;}
    }
}
vec3 softFaceNormal(uvec3 face){
    precise vec3 ab=boneData[face.y].xyz-boneData[face.x].xyz;
    precise vec3 ac=boneData[face.z].xyz-boneData[face.x].xyz;
    precise vec3 n=vec3(ab.y*ac.z-ab.z*ac.y,ab.z*ac.x-ab.x*ac.z,ab.x*ac.y-ab.y*ac.x);return n;
}
void main(){
    uint v=gl_GlobalInvocationID.x;if(v>=config.vertexCount)return;
    // One invocation owns a complete packed triangle, including shared UV/color
    // records, so component writes from neighboring corners cannot race.
    if(config.jointCount==0xffffffffu){if(v%3==0)terrainTriangle(v);return;}
    uint base=v*4;vec3 position;precise vec3 normal;float angle=0;
    if(config.jointCount==0){
        uvec3 source=uvec3(bindData[base].xyz);position=boneData[source.x].xyz;normal=vec3(0);
        for(uint i=0;i<source.z;++i){uvec3 f=uvec3(bindData[source.y+i].xyz);normal+=softFaceNormal(f);}
        normal=dot(normal,normal)>1e-16?normalize(normal):vec3(0,1,0);
        if(bindData[base].w>0)normal=boneData[uint(bindData[base].w)+source.x*2].xyz;
        float cosine=1;
        for(uint i=0;i<source.z;++i){uvec3 f=uvec3(bindData[source.y+i].xyz);vec3 n=softFaceNormal(f);if(dot(n,n)>=1e-16)cosine=min(cosine,clamp(dot(normal,normalize(n)),0,1));}
        angle=acos(cosine)*(1+.03632*(1-cosine)*(1-cosine));
    }else{
        vec4 joints=bindData[base+2],weights=bindData[base+3];mat4 skin=mat4(0);
        for(int j=0;j<4;++j)if(weights[j]>0&&joints[j]>=0&&uint(joints[j])<config.jointCount){uint b=uint(joints[j])*4;skin+=mat4(boneData[b],boneData[b+1],boneData[b+2],boneData[b+3])*weights[j];}
        position=(skin*vec4(bindData[base].xyz,1)).xyz;
        normal=normalize(transpose(inverse(mat3(skin)))*bindData[base+1].xyz);
    }
    vertices[v]=vec4(position,1);
    uint triangle=(config.firstTriangle+v/3)*16,c=v%3;
    triangles[triangle+c].xyz=position;triangles[triangle+3+c].xyz=normal;
    if(config.jointCount==0)triangles[triangle+15][c]=angle;
}
