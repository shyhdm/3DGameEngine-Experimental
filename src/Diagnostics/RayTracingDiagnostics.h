#pragma once
#include "Rendering/OpenGL.h"
#include <array>
#include <chrono>
#include <cstdio>
#include <string>
#include <deque>
#include <vector>
#include <algorithm>
#include <cmath>
namespace engine {
struct RayTimingWindow {
    std::deque<double> samples;
    void clear(){samples.clear();}
    void record(double ms){samples.push_back(ms);if(samples.size()>240)samples.pop_front();}
    std::string format(const char* label)const {
        if(samples.empty())return std::string(label)+" N/A";
        std::vector<double> sorted(samples.begin(),samples.end());double sum=0;for(double ms:sorted)sum+=ms;
        std::sort(sorted.begin(),sorted.end());char line[160];
        std::snprintf(line,sizeof(line),"%s %.2f / %.2f / %.2f ms",label,sum/sorted.size(),sorted[static_cast<std::size_t>(std::ceil(sorted.size()*.95))-1],sorted.back());return line;
    }
};
class RayGpuTimer {
public:
    ~RayGpuTimer() { if (initialized_) remove_(8, queries_.data()); }
    RayGpuTimer() = default;
    RayGpuTimer(const RayGpuTimer&) = delete;
    RayGpuTimer& operator=(const RayGpuTimer&) = delete;
    void Reset() {
        if(initialized_)remove_(8,queries_.data());
        initialized_=measuring_=hasResult_=freshSample_=false;
        read_=write_=pending_=0;milliseconds_=lastMilliseconds_=0;window_.clear();
    }
    struct Scope {
        RayGpuTimer* timer;
        explicit Scope(RayGpuTimer* value):timer(value){if(timer)timer->Begin();}
        ~Scope(){if(timer)timer->End();}
        Scope(const Scope&)=delete;Scope& operator=(const Scope&)=delete;
    };
    std::string Stats(const char* label)const{return window_.format(label);}
    double Milliseconds() const { return milliseconds_; }
    bool HasResult() const { return hasResult_; }
    double FreshMilliseconds() const { return freshSample_ ? lastMilliseconds_ : -1.0; }
    void Begin() {
        freshSample_=false;
        if (!supported_) return;
        if (!initialized_) {
            generate_ = reinterpret_cast<decltype(generate_)>(glfwGetProcAddress("glGenQueries"));
            remove_ = reinterpret_cast<decltype(remove_)>(glfwGetProcAddress("glDeleteQueries"));
            counter_ = reinterpret_cast<decltype(counter_)>(glfwGetProcAddress("glQueryCounter"));
            available_ = reinterpret_cast<decltype(available_)>(glfwGetProcAddress("glGetQueryObjectiv"));
            result_ = reinterpret_cast<decltype(result_)>(glfwGetProcAddress("glGetQueryObjectui64v"));
            if (!generate_ || !remove_ || !counter_ || !available_ || !result_) { supported_=false; return; }
            generate_(8, queries_.data()); initialized_ = true;
        }
        while (pending_) {
            GLint ready = 0; available_(queries_[read_ * 2 + 1], 0x8867, &ready);
            if (!ready)break;
            unsigned long long start = 0, end = 0;
            result_(queries_[read_ * 2], 0x8866, &start);
            result_(queries_[read_ * 2 + 1], 0x8866, &end);
            const double sample = double(end - start) / 1000000.0;
            lastMilliseconds_=sample;freshSample_=true;window_.record(sample);
            milliseconds_ = hasResult_ ? milliseconds_ * .9 + sample * .1 : sample;
            hasResult_ = true; read_ = (read_ + 1) % 4; --pending_;
        }
        measuring_ = pending_ < 4;
        if (measuring_)counter_(queries_[write_ * 2], 0x8E28);
    }
    void End() {
        if (!measuring_)return;
        counter_(queries_[write_ * 2 + 1], 0x8E28);
        write_ = (write_ + 1) % 4; ++pending_; measuring_ = false;
    }
private:
    RayTimingWindow window_;
    std::array<GLuint, 8> queries_{};
    unsigned read_ = 0, write_ = 0, pending_ = 0;
    bool supported_ = true;
    bool initialized_ = false, measuring_ = false, hasResult_ = false;
    double milliseconds_ = 0, lastMilliseconds_ = 0;
    bool freshSample_=false;
    void(APIENTRY* generate_)(GLsizei, GLuint*) = nullptr;
    void(APIENTRY* remove_)(GLsizei, const GLuint*) = nullptr;
    void(APIENTRY* counter_)(GLuint, GLenum) = nullptr;
    void(APIENTRY* available_)(GLuint, GLenum, GLint*) = nullptr;
    void(APIENTRY* result_)(GLuint, GLenum, unsigned long long*) = nullptr;
};
class RayTracingDiagnostics final {
public:
    enum Phase{Inputs,Hardware,Reflection,Indirect,Transmission,Shadows,Denoise,Count};
    bool enabled=false;
    void setEnabled(bool value){if(value!=enabled){enabled=value;reset();}}
    void reset(){for(auto& timer:timers_)timer.Reset();cpuMs_=prepareMs_=geometryMs_=hardwareSetupMs_=0;cpuValid_=false;cpuWindow_.clear();prepareWindow_.clear();geometryWindow_.clear();hardwareSetupWindow_.clear();}
    RayGpuTimer* timer(Phase phase){return enabled?&timers_[phase]:nullptr;}
    struct CpuScope {
        RayTracingDiagnostics* owner;
        std::chrono::steady_clock::time_point begin;
        explicit CpuScope(RayTracingDiagnostics* value):owner(value),begin(value&&value->enabled?std::chrono::steady_clock::now():std::chrono::steady_clock::time_point{}){if(owner)owner->prepareMs_=owner->geometryMs_=owner->hardwareSetupMs_=0;}
        ~CpuScope(){if(owner&&owner->enabled){double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count();owner->cpuMs_=owner->cpuValid_?owner->cpuMs_*.9+ms*.1:ms;owner->cpuValid_=true;owner->cpuWindow_.record(ms);owner->prepareWindow_.record(owner->prepareMs_);owner->geometryWindow_.record(owner->geometryMs_);owner->hardwareSetupWindow_.record(owner->hardwareSetupMs_);}}
    };
    // Commit all CPU phases together, including zero for skipped phases. Empty
    // ray ranges and pipeline warmup must not give each phase a different window.
    void prepared(std::chrono::steady_clock::time_point begin){if(enabled)prepareMs_=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count();}
    void geometryPrepared(std::chrono::steady_clock::time_point begin){if(enabled)geometryMs_=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count();}
    void hardwarePrepared(std::chrono::steady_clock::time_point begin){if(enabled)hardwareSetupMs_=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count();}
    std::vector<double> cpuSamples()const{return {cpuWindow_.samples.begin(),cpuWindow_.samples.end()};}
    std::string text(bool hardware,bool transmission,bool shadows,bool denoise,int width,int height,std::size_t instances,std::size_t triangles)const {
        char line[256];std::snprintf(line,sizeof(line),"Trace %dx%d | Instances %zu | BVH triangles %zu | Window %zu frames\n",width,height,instances,triangles,cpuWindow_.samples.size());std::string result=line;
        if(!enabled)return result+"Timing OFF\n";
        result+="CPU wall time: AVG / P95 / MAX (overlapping scopes; do not add)\n";
        result+=cpuWindow_.format("RayTracing CPU")+" | "+prepareWindow_.format("Prepare CPU")+'\n';
        result+=geometryWindow_.format("Geometry CPU")+" | "+hardwareSetupWindow_.format("Hardware setup CPU")+" (included in Prepare CPU)\n";
        result+="GPU time (async): AVG / P95 / MAX\n";
        result+=timers_[Inputs].Stats("Inputs")+" | ";
        if(hardware)result+=timers_[Hardware].Stats("HardwareTrace")+'\n';
        else{
            result+=timers_[Reflection].Stats("Reflection")+'\n';
            result+=timers_[Indirect].Stats("Indirect");
            if(transmission)result+=" | "+timers_[Transmission].Stats("Transmission");
            if(shadows)result+=" | "+timers_[Shadows].Stats("SoftShadow");result+='\n';
        }
        result+=denoise?timers_[Denoise].Stats("Denoise")+" (includes shadow denoise)\n":"Denoise OFF\n";
        result+="CPU includes waits | GPU timings are delayed\n";
        if(hardware)result+="HardwareTrace includes GL/Vulkan synchronization\n";
        return result;
    }
private:
    std::array<RayGpuTimer,Count> timers_{};
    RayTimingWindow cpuWindow_,prepareWindow_,geometryWindow_,hardwareSetupWindow_;
    double cpuMs_=0,prepareMs_=0,geometryMs_=0,hardwareSetupMs_=0;bool cpuValid_=false;
};
} // namespace engine
