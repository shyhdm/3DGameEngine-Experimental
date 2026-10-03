#pragma once
#include "LegitProfiler/ProfilerTask.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <utility>

namespace engine {
class Profiler final {
public:
    static constexpr int historySize=300;
    void record(const std::array<double,7>& seconds,double gpuSeconds,double frameSeconds=0) {
        if(paused_) return;
        constexpr const char* names[]={"FrameSetup","EditorUI","SceneUpdate","RenderSubmit","SceneInput","ImGuiRender","Present"};
        constexpr uint32_t colors[]={legit::Colors::peterRiver,legit::Colors::amethyst,legit::Colors::emerald,legit::Colors::orange,legit::Colors::turqoise,legit::Colors::sunFlower,legit::Colors::alizarin};
        std::array<legit::ProfilerTask,7> tasks;
        double time=0;
        for(size_t i=0;i<tasks.size();++i) {
            const double duration=std::isfinite(seconds[i])?std::max(0.0,seconds[i]):0.0;
            tasks[i]={time,time+duration,names[i],colors[i]};time+=duration;
        }
        cpuFrames_[cpuSequence_%historySize]=std::move(tasks);++cpuSequence_;
        cpuCount_=std::min(historySize,cpuCount_+1);
        if(std::isfinite(gpuSeconds)&&gpuSeconds>=0) {
            const legit::ProfilerTask gpu{0,gpuSeconds,"SceneRender",legit::Colors::orange};
            gpuFrames_[gpuSequence_%historySize]=gpu;++gpuSequence_;gpuCount_=std::min(historySize,gpuCount_+1);
        }
        const double wall=std::isfinite(frameSeconds)&&frameSeconds>0?frameSeconds:time;
        if(wall>0) {
            const bool validGpu=std::isfinite(gpuSeconds)&&gpuSeconds>=0;
            averages_.push_back({time,validGpu?gpuSeconds:0,wall,validGpu});
            elapsed_+=wall;refresh_+=wall;cpuSum_+=time;
            if(validGpu){gpuSum_+=gpuSeconds;++gpuSamples_;}
            while(averages_.size()>1&&(elapsed_-averages_.front().wall>=2.0||averages_.size()>16384)) {
                const auto& old=averages_.front();elapsed_-=old.wall;cpuSum_-=old.cpu;
                if(old.validGpu){gpuSum_-=old.gpu;--gpuSamples_;}
                averages_.pop_front();
            }
            if(refresh_>=.5||!haveAverage_) {
                cpuAverageMs_=cpuSum_/averages_.size()*1000;
                gpuAverageMs_=gpuSamples_?gpuSum_/gpuSamples_*1000:-1;
                refresh_=0;haveAverage_=true;
            }
        }
        offset_=0;
    }
    [[nodiscard]] bool paused()const noexcept{return paused_;}
    void setPaused(bool value)noexcept{paused_=value;if(!value)offset_=0;}
    [[nodiscard]] int historyOffset()const noexcept{return offset_;}
    void setHistoryOffset(int value)noexcept{offset_=paused_?std::clamp(value,0,std::max(0,cpuCount_-1)):0;}
    [[nodiscard]] int cpuCount()const noexcept{return cpuCount_;}
    [[nodiscard]] int gpuCount()const noexcept{return gpuCount_;}
    [[nodiscard]] std::uint64_t cpuSequence()const noexcept{return cpuSequence_;}
    [[nodiscard]] std::uint64_t gpuSequence()const noexcept{return gpuSequence_;}
    [[nodiscard]] const std::array<legit::ProfilerTask,7>& cpuFrame(int offset)const noexcept{
        return cpuFrames_[(cpuSequence_+historySize-1-std::clamp(offset,0,std::max(0,cpuCount_-1)))%historySize];
    }
    [[nodiscard]] const legit::ProfilerTask& gpuFrame(int offset)const noexcept{
        return gpuFrames_[(gpuSequence_+historySize-1-std::clamp(offset,0,std::max(0,gpuCount_-1)))%historySize];
    }
    [[nodiscard]] double cpuMilliseconds()const noexcept{return paused_?cpuFrame(offset_).back().endTime*1000:cpuAverageMs_;}
    [[nodiscard]] double gpuMilliseconds()const noexcept{return paused_?(gpuCount_?gpuFrame(offset_).endTime*1000:-1):gpuAverageMs_;}
private:
    std::array<std::array<legit::ProfilerTask,7>,historySize> cpuFrames_{};
    std::array<legit::ProfilerTask,historySize> gpuFrames_{};
    std::uint64_t cpuSequence_=0,gpuSequence_=0;
    struct AverageSample {double cpu,gpu,wall;bool validGpu;};
    std::deque<AverageSample> averages_;
    double elapsed_=0,refresh_=0,cpuSum_=0,gpuSum_=0,cpuAverageMs_=0,gpuAverageMs_=-1;
    size_t gpuSamples_=0;
    bool haveAverage_=false;
    bool paused_=false;
    int offset_=0,cpuCount_=0,gpuCount_=0;
};
}
