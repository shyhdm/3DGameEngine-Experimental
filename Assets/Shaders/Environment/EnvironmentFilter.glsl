uniform samplerCube sourceSky;
uniform int face,mode;
uniform float roughness;
#ifdef VERTEX_SHADER
out vec2 uv;
void main(){uv=vec2((gl_VertexID<<1)&2,gl_VertexID&2);gl_Position=vec4(uv*2-1,0,1);}
#endif
#ifdef FRAGMENT_SHADER
in vec2 uv;out vec4 color;
const float PI=3.141592653589793;
float radical(uint x){x=(x<<16u)|(x>>16u);x=((x&0x55555555u)<<1u)|((x&0xAAAAAAAAu)>>1u);x=((x&0x33333333u)<<2u)|((x&0xCCCCCCCCu)>>2u);x=((x&0x0F0F0F0Fu)<<4u)|((x&0xF0F0F0F0u)>>4u);x=((x&0x00FF00FFu)<<8u)|((x&0xFF00FF00u)>>8u);return float(x)*2.3283064365386963e-10;}
void main(){
 vec2 p=uv*2-1;vec3 n;
 if(face==0)n=vec3(1,-p.y,-p.x);else if(face==1)n=vec3(-1,-p.y,p.x);else if(face==2)n=vec3(p.x,1,p.y);else if(face==3)n=vec3(p.x,-1,-p.y);else if(face==4)n=vec3(p.x,-p.y,1);else n=vec3(-p.x,-p.y,-1);
 n=normalize(n);if(mode!=0&&roughness<.001){color=vec4(texture(sourceSky,n).rgb,1);return;}
 vec3 t=normalize(cross(abs(n.z)<.999?vec3(0,0,1):vec3(1,0,0),n)),b=cross(n,t),sum=vec3(0);float weight=0;
 for(uint i=0u;i<128u;++i){vec2 xi=vec2((float(i)+.5)/128.0,radical(i));float phi=2*PI*xi.x,ct;
  if(mode==0)ct=sqrt(1-xi.y);else if(mode==1){float a=max(roughness*roughness,.001);ct=sqrt((1-xi.y)/(1+(a*a-1)*xi.y));}else{float st=pow(xi.y,1.0/(2.0+1.0/max(roughness,.01)));ct=sqrt(max(1-st*st,0));}
  float st=sqrt(max(1-ct*ct,0));vec3 h=t*cos(phi)*st+b*sin(phi)*st+n*ct,l=mode==0?h:reflect(-n,h);float w=mode==0?1:max(dot(n,l),0);sum+=texture(sourceSky,l).rgb*w;weight+=w;
 }
 color=vec4(sum/max(weight,.0001),1);
}
#endif
