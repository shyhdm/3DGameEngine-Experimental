#version 460
layout(local_size_x=64) in;
layout(std430,binding=0) readonly buffer BindVertices {vec4 bindData[];};
layout(std430,binding=1) readonly buffer Bones {vec4 boneData[];};
layout(std430,binding=2) writeonly buffer PosedVertices {vec4 vertices[];};
layout(std430,binding=3) buffer RayTriangles {vec4 triangles[];};
layout(push_constant) uniform SkinConfig {uint firstTriangle;uint vertexCount;uint jointCount;uint unused;} config;
vec3 softFaceNormal(uvec3 face){
    precise vec3 ab=boneData[face.y].xyz-boneData[face.x].xyz;
    precise vec3 ac=boneData[face.z].xyz-boneData[face.x].xyz;
    precise vec3 n=vec3(ab.y*ac.z-ab.z*ac.y,ab.z*ac.x-ab.x*ac.z,ab.x*ac.y-ab.y*ac.x);return n;
}
void main(){
    uint v=gl_GlobalInvocationID.x;if(v>=config.vertexCount)return;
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
