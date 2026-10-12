#version 460
layout(local_size_x=64) in;
layout(std430,binding=0) readonly buffer BindVertices {vec4 bindData[];};
layout(std430,binding=1) readonly buffer Bones {mat4 bones[];};
layout(std430,binding=2) writeonly buffer PosedVertices {vec4 vertices[];};
layout(std430,binding=3) buffer RayTriangles {vec4 triangles[];};
layout(push_constant) uniform SkinConfig {uint firstTriangle;uint vertexCount;uint jointCount;uint unused;} config;
void main(){
    uint v=gl_GlobalInvocationID.x;if(v>=config.vertexCount)return;
    uint base=v*4;vec4 joints=bindData[base+2],weights=bindData[base+3];mat4 skin=mat4(0);
    for(int j=0;j<4;++j)if(weights[j]>0&&joints[j]>=0&&uint(joints[j])<config.jointCount)skin+=bones[uint(joints[j])]*weights[j];
    vec3 position=(skin*vec4(bindData[base].xyz,1)).xyz;
    vec3 normal=normalize(transpose(inverse(mat3(skin)))*bindData[base+1].xyz);
    vertices[v]=vec4(position,1);
    uint triangle=(config.firstTriangle+v/3)*16,c=v%3;
    triangles[triangle+c].xyz=position;triangles[triangle+3+c].xyz=normal;
}
