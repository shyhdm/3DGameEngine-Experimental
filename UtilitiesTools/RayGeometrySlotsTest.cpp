#include "Rendering/RayTracing/RayGeometrySlots.h"
#include <iostream>
#include <random>
#include <vector>
#include <memory>

int main()try{
    engine::RayGeometrySlots slots;
    struct Range{uint32_t offset,count;};std::vector<Range> live;
    std::mt19937 random(42);
    for(int step=0;step<10000;++step){
        if(!live.empty()&&(live.size()>=128||random()%2)){
            const auto index=random()%live.size();const auto range=live[index];
            slots.release(range.offset,range.count);live.erase(live.begin()+index);
        }else{
            const uint32_t count=1+random()%257,offset=slots.allocate(count);
            for(const auto& range:live)if(offset<range.offset+range.count&&range.offset<offset+count)throw std::runtime_error("Live geometry slots overlap");
            live.push_back({offset,count});
        }
    }
    for(const auto& range:live)slots.release(range.offset,range.count);
    if(slots.allocate(1<<20)!=0)throw std::runtime_error("Released slots did not coalesce");
    slots.clear();const auto a=slots.allocate(16),b=slots.allocate(16),c=slots.allocate(16);
    slots.release(b,16);
    if(a!=0||c!=32||slots.allocate(8)!=b||slots.allocate(8)!=b+8)throw std::runtime_error("Hole reuse changed live offsets");
    engine::RayGeometryCache<int,std::unique_ptr<int>> cache(2,16,3);
    const auto put=[&](int key,uint64_t revision,std::size_t bytes){cache.put(key,revision,std::make_unique<int>(key),bytes);};
    put(1,10,8);auto hit=cache.take(1,10);
    if(!hit||**hit!=1||cache.size()||cache.bytes())throw std::runtime_error("Cached terrain was not restored by move");
    put(1,10,8);
    if(cache.take(1,11)||cache.bytes())throw std::runtime_error("Stale mesh address/revision was reused");
    put(1,10,8);cache.nextFrame();put(2,20,8);cache.nextFrame();put(3,30,8);
    if(cache.take(1,10)||!cache.take(2,20)||cache.bytes()!=8)throw std::runtime_error("Terrain cache did not evict the oldest entry");
    put(3,31,12);
    if(cache.bytes()!=12||cache.size()!=1)throw std::runtime_error("Replacement leaked cache budget");
    put(4,40,8);
    if(cache.take(3,31)||cache.bytes()!=8)throw std::runtime_error("Byte budget was not enforced");
    put(5,50,17);
    if(cache.take(5,50)||cache.bytes()!=8)throw std::runtime_error("Oversized entry disturbed cache");
    cache.nextFrame();cache.nextFrame();cache.nextFrame();
    if(cache.size()||cache.bytes())throw std::runtime_error("Dormant terrain did not expire");
    put(6,60,8);cache.clear();
    if(cache.take(6,60)||cache.bytes())throw std::runtime_error("Scene reset retained old terrain");
    engine::RayGeometryCache<int,std::unique_ptr<int>> churn(8,64,120);
    for(int step=0;step<10000;++step){churn.nextFrame();const int key=random()%16;const uint64_t revision=step/32;
        if(auto value=churn.take(key,revision))if(**value!=key)throw std::runtime_error("Wrong cached geometry after churn");
        churn.put(key,revision,std::make_unique<int>(key),8);
        if(churn.size()>8||churn.bytes()>64)throw std::runtime_error("Unbounded terrain cache under movement");
    }
    std::cout<<"PASS stable slots; terrain cache restoration, stale revisions, eviction, byte budget, expiry, reset and 10000 churn operations\n";
    return 0;
}catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
