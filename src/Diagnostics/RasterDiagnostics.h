#pragma once
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <string>
#include <vector>

namespace engine {
// Rendering-thread CPU wall times. Nested scopes include their children and driver waits.
class RasterDiagnostics final {
public:
    using Clock=std::chrono::steady_clock;
    enum Phase {Total,Setup,Prepare,Shadows,Environment,ScreenSpace,Opaque,Transparent,Post,Outline,TerrainPrepare,Cull,InstancePlan,InstanceUpload,TerrainBatch,BufferUpload,Count};
    inline static constexpr const char* names[Count]={"Total","Setup","Prepare","Shadows","Environment","ScreenSpace","Opaque","Transparent","Post","Outline","TerrainPrepare","Cull","InstancePlan","InstanceUpload","TerrainBatch","BufferUpload"};
    enum Counter {PlanBuilds,PlanReuses,OrderTests,InstanceUploads,TerrainPlans,TerrainParameters,TerrainTextureBytes,CameraChanged,CompatibilityChecks,CounterCount};
    inline static constexpr const char* counterNames[CounterCount]={"plan_builds","plan_reuses","order_tests","instance_uploads","terrain_plans","terrain_parameter_uploads","terrain_texture_bytes","camera_changed","compatibility_checks"};
    struct Sample {std::array<double,Count> ms{};std::array<std::uint64_t,CounterCount> counters{};bool valid=false;};
    struct Scope {
        RasterDiagnostics* owner=active_;Phase phase;Clock::time_point start;
        explicit Scope(Phase p):phase(p){if(owner)start=Clock::now();}
        ~Scope(){if(owner)owner->current_.ms[phase]+=std::chrono::duration<double,std::milli>(Clock::now()-start).count();}
    };
    struct Frame {
        RasterDiagnostics& owner;RasterDiagnostics* previous;Clock::time_point start;
        explicit Frame(RasterDiagnostics& value):owner(value),previous(active_),start(Clock::now()){owner.current_={};active_=&owner;}
        ~Frame(){owner.current_.ms[Total]=std::chrono::duration<double,std::milli>(Clock::now()-start).count();owner.current_.valid=true;owner.latest_=owner.current_;owner.samples_.push_back(owner.current_);if(owner.samples_.size()>120)owner.samples_.pop_front();active_=previous;}
    };
    void mark(Phase phase,double ms){current_.ms[phase]+=ms;}
    void add(Counter counter,std::uint64_t value){current_.counters[counter]+=value;}
    Sample latest()const noexcept{return latest_;}
    std::string text() const {
        if(samples_.empty())return "Raster CPU: awaiting samples";
        const auto now=Clock::now();if(!textCache_.empty()&&now<nextText_)return textCache_;nextText_=now+std::chrono::milliseconds(500);
        std::string result="Raster CPU wall AVG / P95 / MAX ms (nested; includes driver waits), "+std::to_string(samples_.size())+" frames\n";
        for(int phase=0;phase<Count;++phase){double sum=0;std::vector<double> values;values.reserve(samples_.size());for(const auto& s:samples_){sum+=s.ms[phase];values.push_back(s.ms[phase]);}std::sort(values.begin(),values.end());char row[160];std::snprintf(row,sizeof(row),"%s %.3f / %.3f / %.3f",names[phase],sum/values.size(),values[std::min(values.size()-1,std::size_t(values.size()*.95))],values.back());result+=row;result+=(phase%3==2||phase==Count-1)?"\n":" | ";}
        result+="Raster counters/frame AVG: ";for(int counter=0;counter<CounterCount;++counter){double sum=0;for(const auto& s:samples_)sum+=s.counters[counter];char row[100];std::snprintf(row,sizeof(row),"%s %.1f",counterNames[counter],sum/samples_.size());if(counter)result+=counter%3==0?"\n":" | ";result+=row;}
        textCache_=result;return result;
    }
private:
    inline static thread_local RasterDiagnostics* active_=nullptr;
    mutable std::string textCache_;mutable Clock::time_point nextText_{};
    Sample current_,latest_;std::deque<Sample> samples_;
};
}
