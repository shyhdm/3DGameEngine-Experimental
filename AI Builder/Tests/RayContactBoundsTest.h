#include "Rendering/RayTracing/RayContactBounds.h"
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>
using namespace engine;
void require(bool b){if(!b)throw std::runtime_error("contact broad phase false negative");}
RayContactBounds box(float x,float y,float z,float size=1.f){return {{x,y,z},{x+size,y+size,z+size}};}
int main(){
    require(rayContactCandidates({}).empty());
    std::vector<RayContactBounds> b{box(0,0,0),box(3,0,0)};
    require(rayContactCandidates(b)==std::vector<float>({-1,-1}));
    b[1]=box(1,0,0);require(rayContactCandidates(b)==std::vector<float>({1,1}));
    b[1]=box(1.005f,0,0);require(rayContactCandidates(b)==std::vector<float>({1,1}));
    b[1]=box(.4f,.4f,.4f,.1f);require(rayContactCandidates(b)==std::vector<float>({1,1}));
    b[1]=box(-2,-2,-2,8);require(rayContactCandidates(b)==std::vector<float>({1,1}));
    b[1]=box(3,0,0);require(rayContactCandidates(b)[0]<0); // moved apart
    b[1]=box(.9f,0,0);require(rayContactCandidates(b)[0]>0); // falling into contact
    b[1].low[0]=std::numeric_limits<float>::quiet_NaN();require(rayContactCandidates(b)[0]>0);
    b[1]=box(0,0,0);require(rayContactCandidates(b,0)==std::vector<float>({1,1}));
    std::mt19937 rng(48153);std::uniform_real_distribution<float> pos(-100,100),size(.1f,20);
    for(int run=0;run<100;++run){
        b.clear();for(int i=0;i<200;++i)b.push_back(box(pos(rng),pos(rng),pos(rng),size(rng)));
        const auto flags=rayContactCandidates(b);
        for(int i=0;i<200;++i)for(int j=0;j<i;++j){
            bool overlaps=true;for(int k=0;k<3;++k)overlaps&=b[i].low[k]<=b[j].high[k]&&b[j].low[k]<=b[i].high[k];
            if(overlaps)require(flags[i]>0&&flags[j]>0);
        }
    }
    b.clear();for(int i=0;i<10000;++i)b.push_back(box(float(i)*3,0,0));
    auto flags=rayContactCandidates(b);require(flags.size()==10000);
    std::cout<<"PASS isolated, touching, near-contact, containment, motion, invalid, work cap and randomized conservative bounds\n";
}
