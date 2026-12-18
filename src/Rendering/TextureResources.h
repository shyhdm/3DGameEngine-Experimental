#pragma once
#include "Rendering/Material.h"
#include <chrono>
#include <future>
#include <map>
#include <memory>
#include <string>

namespace engine {
// Material images are linear RGBA8 with mipmaps. File WIC rows are flipped,
// embedded rows are not. Samplers and UV transforms remain per binding.
class TextureResources final {
public:
    using Blob=std::shared_ptr<const std::vector<std::uint8_t>>;
    using Handle=std::shared_ptr<Texture>;
private:
    using Clock=std::chrono::steady_clock;
    struct Source {
        std::filesystem::path file;
        Blob blob;
        LiveFiles::Stamp stamp;
    };
    struct Upload {
        Source source;
        std::future<Texture::Image> decoding;
        Texture::Image image;
        Handle staging;
        int row=0;
    };
    struct Entry {
        std::weak_ptr<Texture> resident;
        Handle standby;
        std::unique_ptr<Upload> job;
        std::uint64_t used=0;
        bool failed=false;
    };
    GLFWwindow* owner_=glfwGetCurrentContext();
    const int limit_=Texture::maxDimension();
    inline static thread_local TextureResources* active_=nullptr;
    std::map<std::string,Entry> pool_;
    using WeakBlob=std::weak_ptr<const std::vector<std::uint8_t>>;
    std::map<WeakBlob,std::string,std::owner_less<WeakBlob>> digests_;
    static constexpr size_t reserveBytes=256ull<<20;
    static constexpr int frameBytes=4<<20;
    std::uint64_t frame_=1;
    unsigned pending_=0;
    std::string identity(const std::filesystem::path& file,const Blob& blob){
        if(!blob)return "file:"+std::filesystem::absolute(file).lexically_normal().generic_string();
        auto found=digests_.find(blob);
        if(found!=digests_.end())return found->second;
        auto key="embedded:"+RayCacheFingerprint::hex(RayCacheFingerprint::digest(*blob));
        digests_.emplace(blob,key);
        return key;
    }
    bool request(const std::filesystem::path& file,const Blob& blob){
        auto& e=pool_[identity(file,blob)];
        e.used=frame_;
        if(e.failed||!e.resident.expired())return true;
        if(e.job||pending_>=3)return false;
        try{
            auto job=std::make_unique<Upload>();
            job->source={file,blob,blob?LiveFiles::Stamp{}:LiveFiles::stamp(file)};
            job->decoding=std::async(std::launch::async,[file,blob,limit=limit_]{
                return blob?Texture::decodeEmbedded(*blob,limit):Texture::decodeFile(file,{},limit);
            });
            e.job=std::move(job);++pending_;++started;
        }catch(...){e.failed=true;++failed;return true;}
        return false;
    }
    void retire(Entry& e){
        e.job.reset();--pending_;
    }
    // Only the context owner may allocate or upload. An urgent synchronous
    // consumer can finish an existing transfer instead of decoding twice.
    void advance(Entry& e,int& bytes,bool urgent){
        auto& u=*e.job;
        if(u.decoding.valid()){
            if(!urgent&&u.decoding.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return;
            u.image=u.decoding.get();
            u.staging=std::make_shared<Texture>();
        }
        const int previous=u.row;
        bool done=u.staging->streamRows(u.image,u.row,bytes,u.source.file);
        const int sent=(u.row-previous)*u.image.width*4;
        bytes-=sent;uploadedBytes+=sent;++slices;
        if(!done)return;
        if(u.source.blob||u.source.stamp==LiveFiles::stamp(u.source.file)){
            e.resident=e.standby=u.staging;
            ++streamed;
        }
        retire(e);
    }
    Handle acquire(const std::filesystem::path& file,const Blob& blob){
        auto& e=pool_[identity(file,blob)];e.used=frame_;
        if(e.job){
            ++urgentLoads;
            int all=std::numeric_limits<int>::max();
            try{while(e.job)advance(e,all,true);}
            catch(...){retire(e);e.failed=true;++failed;throw;}
        }
        if(auto tex=e.resident.lock()){
            ++hits;e.standby.reset();return tex;
        }
        auto tex=blob?std::make_shared<Texture>(std::span<const std::uint8_t>(*blob)):std::make_shared<Texture>(file);
        e.resident=tex;e.failed=false;++direct;
        return tex;
    }
    void trim(){
        size_t bytes=0;
        for(auto& [key,e]:pool_)if(e.standby){
            if(frame_-e.used>1800)e.standby.reset();
            else bytes+=size_t(e.standby->width())*e.standby->height()*16/3;
        }
        while(bytes>reserveBytes){
            Entry* victim=nullptr;
            for(auto& [key,e]:pool_)if(e.standby&&frame_-e.used>2&&(!victim||e.used<victim->used))victim=&e;
            if(!victim)break;
            bytes-=size_t(victim->standby->width())*victim->standby->height()*16/3;
            victim->standby.reset();
        }
        std::erase_if(pool_,[&](const auto& item){
            const auto& e=item.second;
            return !e.job&&e.resident.expired()&&frame_-e.used>120;
        });
        std::erase_if(digests_,[](const auto& d){return d.first.expired();});
    }
public:
    std::uint64_t direct=0,hits=0,started=0,streamed=0,slices=0,uploadedBytes=0,failed=0,urgentLoads=0;
    double maxPumpMs=0,totalPumpMs=0,lastPumpMs=0;
    TextureResources(){active_=this;}
    ~TextureResources(){active_=nullptr;}
    TextureResources(const TextureResources&)=delete;
    static TextureResources* current(){
        return active_&&active_->owner_==glfwGetCurrentContext()?active_:nullptr;
    }
    static Handle get(const std::filesystem::path& path,const Blob& blob={}){
        if(auto* self=current())return self->acquire(path,blob);
        return blob?std::make_shared<Texture>(std::span<const std::uint8_t>(*blob)):std::make_shared<Texture>(path);
    }
    static bool prepare(const MaterialSettings& m){
        auto* self=current();if(!self)return true;
        bool ready=true;
        const std::filesystem::path* paths[]={&m.texture,&m.normalTexture,&m.metallicTexture,&m.roughnessTexture,&m.aoTexture,&m.emissiveTexture};
        for(size_t i=0;i<materialMapCount;++i){
            const auto& file=i<6?*paths[i]:m.extraTextures[i-6];
            if(m.images[i]||!file.empty())ready&=self->request(file,m.images[i]);
        }
        return ready;
    }
    template<class T> static bool prepareModel(const T& model){
        bool ready=prepare(model.material);
        for(const auto& slot:model.materialSlots)ready&=prepare(slot.material);
        if(model.materialSlots.empty()&&model.imported)for(const auto& part:model.imported->parts)ready&=prepare(part.material);
        return ready;
    }
    void pump(){
        ++frame_;lastPumpMs=0;
        if(!(frame_%120))trim();
        if(!pending_)return;
        auto start=Clock::now();
        int bytes=frameBytes;
        for(auto& [key,e]:pool_){
            if(!e.job)continue;
            try{advance(e,bytes,false);}
            catch(...){retire(e);e.failed=true;++failed;}
            if(bytes<=0||Clock::now()-start>=std::chrono::milliseconds(1))break;
        }
        lastPumpMs=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
        maxPumpMs=std::max(maxPumpMs,lastPumpMs);totalPumpMs+=lastPumpMs;
    }
};
}
