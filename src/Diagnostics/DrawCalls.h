#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <source_location>
#include <string>
#include <string_view>
#include <vector>
#include <optional>

namespace engine {
class DrawCalls final {
public:
    enum class Stage {Scene,Outline,Physics,Preview,ImGui,Other,Count};
    static constexpr std::size_t stageCount=static_cast<std::size_t>(Stage::Count);
    static constexpr int historySize=120;
    static constexpr const char* stageName(Stage stage)noexcept {
        constexpr const char* names[]={"Scene","Outline","Physics","Preview","ImGui","Other"};
        return names[static_cast<std::size_t>(stage)];
    }
    struct Context {
        Stage stage=Stage::Other;
        std::string_view pass,object,mesh;
        std::uint64_t objectId=0,resource=0;
    };
    class Scope final {
    public:
        Scope(std::optional<Stage> stage={},std::string_view pass={},std::string_view object={},std::string_view mesh={},std::uint64_t objectId=0,std::uint64_t resource=0):previous_(context_) {
            if(stage)context_.stage=*stage;
            if(!pass.empty())context_.pass=pass;
            if(!object.empty())context_.object=object;
            if(!mesh.empty())context_.mesh=mesh;
            if(objectId)context_.objectId=objectId;
            if(resource)context_.resource=resource;
        }
        ~Scope(){context_=previous_;}
        Scope(const Scope&)=delete;Scope& operator=(const Scope&)=delete;
    private:
        Context previous_;
    };
    struct Event {
        Stage stage;
        std::string api,pass,object,mesh;
        std::uint64_t objectId,resource,elements,instances;
        unsigned primitive;
        bool countsKnown;
        const char* file;
        std::uint_least32_t line;
        [[nodiscard]] std::uint64_t triangles()const noexcept {
            if(!countsKnown||!instances)return 0;
            if(primitive==4)return elements/3*instances;
            if(primitive==5||primitive==6)return (elements>2?elements-2:0)*instances;
            return 0;
        }
    };
    struct Frame {
        std::uint64_t number=0,triangles=0,instances=0,unknownCounts=0;
        std::array<std::uint64_t,stageCount> stages{};
        std::vector<Event> events;
    };
    void beginFrame() {
        ++frameNumber_;building_.number=frameNumber_;building_.triangles=building_.instances=building_.unknownCounts=0;
        building_.stages.fill(0);building_.events.clear();context_=Context{};
        recording_=!paused_;active_=recording_?this:nullptr;
    }
    void endFrame() {
        active_=nullptr;context_=Context{};
        if(!recording_)return;
        std::swap(frames_[completed_%historySize],building_);++completed_;
        if(!paused_)offset_=0;
        recording_=false;
    }
    void cancelFrame()noexcept{active_=nullptr;context_=Context{};recording_=false;}
    static void record(std::string_view api,unsigned primitive,std::uint64_t elements,std::uint64_t instances=1,bool countsKnown=true,std::source_location origin=std::source_location::current()) {
        if(!active_)return;
        const auto& c=context_;auto& f=active_->building_;
        f.events.push_back({c.stage,std::string(api),std::string(c.pass),std::string(c.object),std::string(c.mesh),c.objectId,c.resource,elements,instances,primitive,countsKnown,origin.file_name(),origin.line()});
        ++f.stages[static_cast<std::size_t>(c.stage)];
        if(countsKnown){f.triangles+=f.events.back().triangles();f.instances+=instances;}else ++f.unknownCounts;
    }
    [[nodiscard]] int count()const noexcept{return static_cast<int>(std::min<std::uint64_t>(completed_,historySize));}
    [[nodiscard]] const Frame& frame(int offset=0)const noexcept{
        return frames_[(completed_+historySize-1-static_cast<std::uint64_t>(std::clamp(offset,0,std::max(0,count()-1))))%historySize];
    }
    [[nodiscard]] bool paused()const noexcept{return paused_;}
    void setPaused(bool value)noexcept{paused_=value;if(!value)offset_=0;}
    [[nodiscard]] int historyOffset()const noexcept{return offset_;}
    void setHistoryOffset(int value)noexcept{offset_=paused_?std::clamp(value,0,std::max(0,count()-1)):0;}
private:
    inline static thread_local DrawCalls* active_=nullptr;
    inline static thread_local Context context_{};
    std::array<Frame,historySize> frames_{};
    Frame building_;
    std::uint64_t completed_=0,frameNumber_=0;
    int offset_=0;
    bool paused_=false,recording_=false;
};
}
