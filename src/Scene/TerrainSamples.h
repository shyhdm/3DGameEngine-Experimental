#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <iterator>
#include <memory>
#include <type_traits>
#include <utility>
#include <vector>

namespace engine {
template<class T> class TerrainSamples final {
    static constexpr std::size_t pageSize_=256;
    using Page=std::array<T,pageSize_>;
    struct Storage {std::size_t size=0;std::vector<std::shared_ptr<Page>> pages;};
    std::shared_ptr<Storage> values_=std::make_shared<Storage>();
    std::uint64_t revision_=0;
    T& write(std::size_t i) {
        if(values_.use_count()!=1)values_=std::make_shared<Storage>(*values_);
        auto& page=values_->pages[i/pageSize_];if(page.use_count()!=1)page=std::make_shared<Page>(*page);
        ++revision_;return (*page)[i%pageSize_];
    }
    template<bool Mutable> class Iterator {
        using Owner=std::conditional_t<Mutable,TerrainSamples,const TerrainSamples>;
        Owner* owner_=nullptr;std::size_t index_=0;
    public:
        using iterator_category=std::forward_iterator_tag;
        using value_type=T;
        using difference_type=std::ptrdiff_t;
        using reference=std::conditional_t<Mutable,T&,const T&>;
        using pointer=std::conditional_t<Mutable,T*,const T*>;
        Iterator()=default;Iterator(Owner* owner,std::size_t index):owner_(owner),index_(index){}
        reference operator*()const{return (*owner_)[index_];}
        pointer operator->()const{return &**this;}
        Iterator& operator++(){++index_;return *this;}
        Iterator operator++(int){auto previous=*this;++*this;return previous;}
        bool operator==(const Iterator&)const=default;
    };
public:
    std::size_t size()const{return values_->size;}
    bool empty()const{return !size();}
    const T& operator[](std::size_t i)const{return (*values_->pages[i/pageSize_])[i%pageSize_];}
    T& operator[](std::size_t i){return write(i);}
    const T& front()const{return (*this)[0];}
    auto begin()const{return Iterator<false>(this,0);}
    auto end()const{return Iterator<false>(this,size());}
    auto begin(){return Iterator<true>(this,0);}
    auto end(){return Iterator<true>(this,size());}
    void resize(std::size_t size,const T& value=T{}) {
        if(size==this->size())return;
        auto next=std::make_shared<Storage>();next->size=size;next->pages.resize((size+pageSize_-1)/pageSize_);
        std::shared_ptr<Page> filled;
        for(std::size_t i=0;i<next->pages.size();++i) {
            if(i<values_->pages.size())next->pages[i]=values_->pages[i];
            else {if(!filled){filled=std::make_shared<Page>();filled->fill(value);}next->pages[i]=filled;}
        }
        if(size>this->size()&&this->size()%pageSize_) {
            const auto i=this->size()/pageSize_;auto page=std::make_shared<Page>(*next->pages[i]);
            std::fill(page->begin()+this->size()%pageSize_,page->begin()+std::min(pageSize_,size-i*pageSize_),value);next->pages[i]=std::move(page);
        }
        values_=std::move(next);++revision_;
    }
    bool sharesStorage(const TerrainSamples& other)const{return values_==other.values_;}
    std::uint64_t revision()const{return revision_;}
    std::size_t sharedPages(const TerrainSamples& other)const {
        std::size_t count=0;for(std::size_t i=0;i<std::min(values_->pages.size(),other.values_->pages.size());++i)count+=values_->pages[i]==other.values_->pages[i];return count;
    }
    template<class F> void forEachDifference(const TerrainSamples& other,F&& changed)const {
        if(sharesStorage(other))return;
        for(std::size_t page=0;page<values_->pages.size();++page) {
            if(page<other.values_->pages.size()&&values_->pages[page]==other.values_->pages[page])continue;
            const auto end=std::min(size(),(page+1)*pageSize_);
            for(auto i=page*pageSize_;i<end;++i)if(i>=other.size()||(*this)[i]!=other[i])changed(i);
        }
    }
    bool operator==(const TerrainSamples& other)const {
        if(size()!=other.size())return false;bool equal=true;forEachDifference(other,[&](std::size_t){equal=false;});return equal;
    }
};
}
