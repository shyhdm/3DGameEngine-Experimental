#pragma once
#include <algorithm>
#include <cstdint>
#include <map>
#include <stdexcept>
#include <optional>
#include <utility>

namespace engine {
// Dormant geometry is never traced or dereferenced. Revisions protect against
// a destroyed mesh being replaced by another mesh at the same address.
template<class Key,class Value,class Compare=std::less<Key>>
class RayGeometryCache {
    struct Cached {Value value;std::uint64_t revision,frame;std::size_t bytes;};
    std::map<Key,Cached,Compare> entries_;
    std::size_t bytes_=0,maxEntries_,maxBytes_;
    std::uint64_t frame_=0,maxAge_;
    void erase(typename decltype(entries_)::iterator it){bytes_-=it->second.bytes;entries_.erase(it);}
public:
    explicit RayGeometryCache(std::size_t count=32,std::size_t bytes=32*1024*1024,std::uint64_t age=120):maxEntries_(count),maxBytes_(bytes),maxAge_(age){}
    void clear(){entries_.clear();bytes_=0;frame_=0;}
    void nextFrame(){++frame_;for(auto it=entries_.begin();it!=entries_.end();)if(frame_-it->second.frame>=maxAge_){auto old=it++;erase(old);}else ++it;}
    // Read-only lookup lets CPU preparation skip dormant, reusable geometry.
    template<class Predicate> bool containsMatching(Predicate predicate)const{
        for(const auto& [key,cached]:entries_)if(predicate(key,cached.revision))return true;
        return false;
    }
    std::size_t size()const{return entries_.size();}
    std::size_t bytes()const{return bytes_;}
    std::optional<Value> take(const Key& key,std::uint64_t revision){
        auto it=entries_.find(key);if(it==entries_.end())return {};
        std::optional<Value> value;if(it->second.revision==revision)value.emplace(std::move(it->second.value));
        erase(it);return value;
    }
    void put(const Key& key,std::uint64_t revision,Value value,std::size_t bytes){
        if(auto it=entries_.find(key);it!=entries_.end())erase(it);
        if(!maxEntries_||bytes>maxBytes_)return;
        while(!entries_.empty()&&(entries_.size()>=maxEntries_||bytes_>maxBytes_-bytes)){
            auto oldest=std::min_element(entries_.begin(),entries_.end(),[](const auto& a,const auto& b){return a.second.frame<b.second.frame;});erase(oldest);
        }
        entries_.emplace(key,Cached{std::move(value),revision,frame_,bytes});bytes_+=bytes;
    }
};
// Stable offsets keep entering/leaving patches from relocating every live mesh.
class RayGeometrySlots {
    std::map<uint32_t,uint32_t> free_;
    uint32_t end_=0;
public:
    void clear(){free_.clear();end_=0;}
    uint32_t allocate(uint32_t count){
        for(auto it=free_.begin();it!=free_.end();++it)if(it->second>=count){
            const auto start=it->first,remaining=it->second-count;free_.erase(it);
            if(remaining)free_.emplace(start+count,remaining);return start;
        }
        if(count>UINT32_MAX-end_)throw std::runtime_error("Ray geometry address space exhausted");
        const auto start=end_;end_+=count;return start;
    }
    void release(uint32_t start,uint32_t count){
        if(!count)return;
        auto next=free_.lower_bound(start);
        if(next!=free_.begin()){auto previous=std::prev(next);if(previous->first+previous->second==start){start=previous->first;count+=previous->second;free_.erase(previous);}}
        if(next!=free_.end()&&start+count==next->first){count+=next->second;free_.erase(next);}
        if(start+count==end_)end_=start;else free_.emplace(start,count);
    }
};
}
