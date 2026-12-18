// Build in a VS x64 developer shell with cl /TP /EHsc /O2 /std:c++20 /I<glm include root>.
// Run from repository root. Linear RGB8, four by four tiles, row zero at v=0.
#include <glm/glm.hpp>
#include <fstream>
#include <sstream>
#include <vector>
#include <random>
#include <iostream>
#include <algorithm>
using namespace glm;
constexpr int N=320,W=N*4;
using Image=std::vector<vec3>;
unsigned char atlas[W*W*3];
struct Face{vec3 a,b,c,n;};
struct Hull{
    std::vector<Face> triangles;
    std::vector<vec4> planes;
    float floor=0;
    Hull(const char* file,float scale){
        std::ifstream input(file);
        std::vector<vec3> points;
        for(std::string line;std::getline(input,line);){
            std::istringstream row(line);
            std::string key;row>>key;
            if(key=="v"){
                vec3 p;row>>p.x>>p.y>>p.z;p*=scale;
                points.push_back(p);floor=std::min(floor,p.y);
            }
            if(key!="f")continue;
            std::vector<vec3> f;
            for(std::string x;row>>x;)f.push_back(points.at(std::stoi(x)-1));
            vec3 n=normalize(cross(f[1]-f[0],f[2]-f[0]));
            if(dot(n,f[0])<0)n=-n;
            planes.emplace_back(n,dot(n,f[0]));
            for(int i=2;i<f.size();++i)triangles.push_back({f[0],f[i-1],f[i],n});
        }
        if(planes.empty())throw std::runtime_error(file);
    }
};
void deposit(Image& buf,vec2 q,vec3 flux){
    vec2 xy=(q/3.6f+.5f)*float(N)-.5f;
    if(any(lessThan(xy,vec2(0)))||any(greaterThanEqual(xy,vec2(N-1))))return;
    int p=int(xy.x)+int(xy.y)*N;
    vec2 w=fract(xy);
    buf[p]+=flux*(1-w.x)*(1-w.y);buf[p+1]+=flux*w.x*(1-w.y);
    buf[p+N]+=flux*(1-w.x)*w.y;buf[p+N+1]+=flux*w.x*w.y;
}
Image blur(Image src,int r){
    Image tmp(N*N);
    for(int pass=0;pass<4;++pass){
        int step=pass%2?N:1;
        for(int y=r;y<N-r;++y)for(int x=r;x<N-r;++x){
            vec3 sum(0);
            for(int i=-r;i<=r;++i)sum+=src[y*N+x+i*step];
            tmp[y*N+x]=sum/float(2*r+1);
        }
        src.swap(tmp);
    }
    return src;
}
void save(int tile,const Image& data,bool gel){
    auto near=blur(data,1),wide=blur(near,5);
    for(int i=0;i<N*N;++i){
        int x=i%N,y=i/N;
        vec2 q=((vec2(x,y)+.5f)/float(N)-.5f)*3.6f;
        vec3 c=near[i]*.8f+wide[i]*.2f;
        if(gel){
            float d=pow(pow(abs(q.x),6.f)+pow(abs(q.y),6.f),1.f/6.f);
            c=vec3(c.r*.28f+.067f*exp(-6.f*abs(d-1)),.56f*(1-smoothstep(.78f,1.22f,d)),0);
        }else c*=.65f;
        c=c/(1.f+c)*(1-smoothstep(1.42f,1.76f,length(q)));
        int p=3*((tile/4*N+y)*W+tile%4*N+x);
        for(int k=0;k<3;++k)atlas[p+k]=(unsigned char)round(255.f*c[k]);
    }
}
void bake(const Hull& h,int tile){
    Image buf(N*N,vec3(0));
    std::mt19937 rng(123);
    std::uniform_real_distribution<float> random;
    float az=radians(11.25f*(tile%3)),slope=tile%6<3?.21f:.81f;
    vec3 light=normalize(vec3(cos(az)*slope,-1,sin(az)*slope));
    // Follow a beam through the actual convex OBJ, including total internal reflection.
    for(auto& f:h.triangles){
        float area=.5f*length(cross(f.b-f.a,f.c-f.a))*max(0.f,-dot(light,f.n));
        int samples=int(area*110000);
        for(int i=0;i<samples;++i){
            float u=random(rng),v=random(rng);
            if(u+v>1){u=1-u;v=1-v;}
            vec3 start=f.a+(f.b-f.a)*u+(f.c-f.a)*v;
            for(int ch=0;ch<3;++ch){
                float eta=2.395f+.035f*ch;
                vec3 ray=refract(light,f.n,1.f/eta),p=start;
                float energy=.82f;
                for(int bounce=0;bounce<10;++bounce){
                    float t=1000;vec3 n(0);
                    for(auto plane:h.planes){
                        vec3 normal(plane);float den=dot(normal,ray);
                        if(den<1e-6f)continue;
                        float hit=(plane.w-dot(normal,p))/den;
                        if(hit>1e-6f&&hit<t){t=hit;n=normal;}
                    }
                    if(t==1000)break;
                    p+=t*ray;
                    vec3 outRay=refract(ray,-n,eta);
                    if(dot(outRay,outRay)>.01f){
                        if(outRay.y<-.05f){
                            vec3 hit=p+outRay*((h.floor-.08f-p.y)/outRay.y);
                            vec3 flux(0);flux[ch]=energy*float(N*N)/(3.6f*3.6f*110000.f);
                            deposit(buf,{hit.x,hit.z},flux);
                        }
                        energy*=.18f;
                        if(energy<.01f)break;
                    }
                    ray=reflect(ray,n);
                }
            }
        }
    }
    save(tile,buf,false);
}
int main(){
    Hull large("Assets/Models/BrilliantDiamond.obj",1),small("Assets/Models/LowPolyDiamond.obj",2);
    for(int i=0;i<12;++i)bake(i<6?large:small,i);
    // A perturbed rounded rim focuses adjacent rays into folds. Store contact shadow in G.
    Image gel(N*N,vec3(0));
    for(int j=0;j<1024;++j)for(int i=0;i<4096;++i){
        float a=i*6.2831853f/4096,t=j/1024.f;
        vec2 d(cos(a),sin(a));
        vec2 rim=d/pow(pow(abs(d.x),6.f)+pow(abs(d.y),6.f),1.f/6.f);
        float wave=sin(9*a+3*t)+.6f*sin(17*a-6*t)+.4f*sin(25*a+4*t);
        float r=1.05f+.45f*t*t+.055f*wave+.042f*sin(18*t+wave);
        float drift=.077f*sin(13*a-4*t)+.035f*sin(23*a+6*t)+.09f*t*cos(7*a);
        deposit(gel,rim*r+vec2(-d.y,d.x)*drift,vec3(.012f*(1-t*t)));
    }
    save(12,gel,true);
    std::ofstream output("Assets/Shaders/Raster/LocalCaustics.rgb",std::ios::binary);
    output.write((char*)atlas,sizeof atlas);return output?0:1;
}
