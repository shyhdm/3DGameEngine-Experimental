#include "Rendering/TerrainPomFieldData.h"
#include <iostream>
using namespace engine;
static void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
static float sample(const TerrainPomFieldData& field,glm::vec2 point){
    if(point.x<field.bounds.x||point.y<field.bounds.y||point.x>field.bounds.z||point.y>field.bounds.w)throw std::out_of_range("outside");
    int node=0;
    for(int depth=0;depth<24;++depth){auto m=field.nodes.at(node*2);if(m.w>=0){
        auto q=glm::clamp((point-glm::vec2(m))*32.f/m.z,glm::vec2(0),glm::vec2(32));auto cell=glm::min(glm::ivec2(q),glm::ivec2(31));auto f=q-glm::vec2(cell);int p=int(m.w)+cell.y*33+cell.x;
        float a=field.heights.at(p),b=field.heights.at(p+1),c=field.heights.at(p+34),d=field.heights.at(p+33);
        return f.x+f.y<=1?a+(b-a)*f.x+(d-a)*f.y:c+(d-c)*(1-f.x)+(b-c)*(1-f.y);
    }int child=(point.x>=m.x+m.z*.5f?1:0)+(point.y>=m.y+m.z*.5f?2:0);node=int(field.nodes.at(node*2+1)[child]);if(node<0)throw std::out_of_range("uncovered");}
    throw std::logic_error("unbounded tree");
}
int main()try{
    TerrainPomFieldData field;std::vector<TerrainPomFieldData::Leaf> leaves;
    auto add=[&](int x,int z,int span){auto data=std::make_shared<TerrainData>(33);for(int j=0;j<=32;++j)for(int i=0;i<=32;++i){float px=-1+(x+float(i)*span/32)/32,pz=-1+(z+float(j)*span/32)/32;data->heights[data->index(i,j)]=.1f*px+.15f*pz;}leaves.push_back({x,z,span,data});};
    // One quadrant refines, its three neighbors remain coarse.
    for(int z=0;z<2;++z)for(int x=0;x<2;++x)add(x*16,z*16,16);
    // The production minimum node span is 32; scale the integer tree consistently.
    for(auto& leaf:leaves){leaf.x*=2;leaf.z*=2;leaf.span*=2;}
    add(64,0,64);add(0,64,64);add(64,64,64);
    // Refill using the final integer coordinates after scaling.
    for(auto& leaf:leaves){auto data=std::make_shared<TerrainData>(33);for(int j=0;j<=32;++j)for(int i=0;i<=32;++i){float x=-1+(leaf.x+float(i)*leaf.span/32)/64,z=-1+(leaf.z+float(j)*leaf.span/32)/64;data->heights[data->index(i,j)]=.1f*x+.15f*z;}leaf.data=data;}
    require(field.update(leaves,{-1,-1},128,1.f/64,{-1,-1,1,1}),"initial build missing");auto revision=field.revision;
    const auto packed=field.packed();for(std::size_t i=0;i<field.heights.size();++i)require(packed[field.nodes.size()+i/4][i%4]==field.heights[i],"packed GPU height offset mismatch");
    for(int j=0;j<=80;++j)for(int i=0;i<=80;++i){glm::vec2 p{-1+i/40.f,-1+j/40.f};require(std::abs(sample(field,p)-(.1f*p.x+.15f*p.y))<1e-5f,"cross-node/LOD height mismatch");}
    require(!field.update(leaves,{-1,-1},128,1.f/64,{-1,-1,1,1})&&field.revision==revision,"stationary field reuploaded");
    auto changed=std::make_shared<TerrainData>(*leaves[0].data);changed->colors[0]={.2f,.3f,.4f};leaves[0].data=changed;
    require(!field.update(leaves,{-1,-1},128,1.f/64,{-1,-1,1,1}),"color edit rebuilt height field");
    changed=std::make_shared<TerrainData>(*leaves[0].data);changed->heights[0]+=1;leaves[0].data=changed;
    require(field.update(leaves,{-1,-1},128,1.f/64,{-1,-1,1,1})&&field.revision==revision+1,"height edit did not invalidate field");
    leaves.pop_back();field.update(leaves,{-1,-1},128,1.f/64,{-1,-1,1,1});bool missing=false;try{sample(field,{.5f,.5f});}catch(const std::out_of_range&){missing=true;}require(missing,"missing source was fabricated");
    auto edge=std::make_shared<TerrainData>(33);edge->heights[edge->index(0,1)]=1;leaves={TerrainPomFieldData::Leaf{0,0,32,edge,{2,1,1,1}}};
    field.update(leaves,{-1,-1},32,1.f/16,{-1,-1,1,1});require(std::abs(sample(field,{-1,-.9375f}))<1e-6f,"coarse neighbor edge was not stitched");
    std::cout<<"PASS: 6561 packed-tree samples across nodes/LOD; unchanged and color-only reuse; height revision; missing coverage; coarse edge stitching. No window.\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
