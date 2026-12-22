#pragma once
#include <imgui.h>
#include "Scene/Scene.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cfloat>
#include <cstdio>
#include <deque>
#include <string>
#include <string_view>
#include <vector>

namespace engine {
// CPU wall-clock scopes overlap; never sum their displayed durations.
class Debuger final {
public:
    enum Metric { Frame, Cpu, Update, DrawCpu, Present, Physics, Submit, Fetch, ParticleFetch, Upload, SoftSync, Blast, RenderWait, MetricCount };
    struct Sample { std::array<double,MetricCount> ms{}; unsigned steps=0; double rayCpuMs=-1; std::size_t softBodies=0,softTetrahedra=0; Scene::ParticleStats particles{}; };
    void Reset() { samples.clear(); graph_.clear(); elapsed=refresh=0; copyText.clear(); sceneName.clear(); fps_=0; }
    void Record(const std::string& scene,unsigned rigid,int width,int height,const Sample& sample,int sceneIndex=0,double renderGpuMs=-1,bool useGpu=false) {
        for(double value:sample.ms) if(!std::isfinite(value) || value<0) return;
        if(sample.ms[Frame]<=0) return;
        if(sceneName!=scene || width_!=width || height_!=height || gpu_!=useGpu) Reset();
        gpu_=useGpu;
        sceneName=scene; width_=width; height_=height; sceneIndex_=sceneIndex; totalRenderMs=renderGpuMs;
        graph_.push_back({sample.ms[Frame],sample.ms[Physics],sample.rayCpuMs});if(graph_.size()>240)graph_.pop_front();
        samples.push_back(sample); elapsed+=sample.ms[Frame]; refresh+=sample.ms[Frame];
        while(samples.size()>1 && (elapsed-samples.front().ms[Frame]>=2000 || samples.size()>16384)) {
            elapsed-=samples.front().ms[Frame]; samples.pop_front();
        }
        if(refresh<500 && !copyText.empty()) return;
        refresh=0; fps_=1000*samples.size()/elapsed; Build(rigid,sample.softBodies,sample.softTetrahedra);
    }
    [[nodiscard]] double fps() const noexcept { return fps_; }
    [[nodiscard]] const char* GetText() const noexcept { return copyText.c_str(); }
    static void DrawText(std::string_view text,ImVec2 position,float textSize) {
        auto* draw=ImGui::GetBackgroundDrawList();
        ImVec2 cursor=position;
        size_t begin=0;
        bool summaryLine=false;
        while(begin<text.size()) {
            const auto separator=text.find_first_of("|\n",begin);
            const auto end=separator==std::string_view::npos?text.size():separator;
            auto field=text.substr(begin,end-begin);
            while(!field.empty() && field.front()==' ') field.remove_prefix(1);
            if(begin==0 || text[begin-1]=='\n')
                summaryLine=field.starts_with("RayTracing ") || field.starts_with("PhysX N/A") ||
                    (field.size()>6 && field.starts_with("PhysX ") && field[6]>='0' && field[6]<='9');
            ImU32 color=summaryLine?IM_COL32(255,180,60,255):IM_COL32(255,255,255,255);
            if(!summaryLine && field.starts_with("FPS ")) color=IM_COL32(90,225,120,255);
            if(end>begin) {
                draw->AddText(ImGui::GetFont(),textSize,cursor,color,text.data()+begin,text.data()+end);
                cursor.x+=ImGui::GetFont()->CalcTextSizeA(textSize,FLT_MAX,0,text.data()+begin,text.data()+end).x;
            }
            if(separator==std::string_view::npos) break;
            if(text[separator]=='\n') { cursor.x=position.x; cursor.y+=textSize; }
            else {
                draw->AddText(ImGui::GetFont(),textSize,cursor,
                    summaryLine?IM_COL32(255,180,60,255):IM_COL32(255,255,255,255),"|");
                cursor.x+=ImGui::GetFont()->CalcTextSizeA(textSize,FLT_MAX,0,"|").x;
            }
            begin=separator+1;
        }
    }
    struct GraphSample {double frame,physics,rayCpu;};
    std::vector<GraphSample> graphSamples()const {
        return {graph_.begin(),graph_.end()};
    }
    double frameAverage()const{return samples.empty()?0:elapsed/samples.size();}
    bool gpuPhysics()const{return gpu_;}

private:
    struct Stats { double average=0,p95=0,maximum=0; size_t count=0; };
    Stats Summarize(Metric metric, int stepFilter = -1, bool perStep = false) const
    {
        std::vector<double> values; values.reserve(samples.size());
        double sum = 0, divisor = 0;
        for (const auto& s : samples)
        {
            if (stepFilter == 1 && !s.steps) continue;
            if (stepFilter == 0 && s.steps) continue;
            if (perStep && !s.steps) continue;
            double value = perStep ? s.ms[metric] / s.steps : s.ms[metric];
            values.push_back(value); sum += s.ms[metric]; divisor += perStep ? s.steps : 1;
        }
        if (values.empty()) return {};
        std::sort(values.begin(), values.end());
        return { sum / divisor, values[static_cast<size_t>(std::ceil(values.size() * .95)) - 1], values.back(), values.size() };
    }
    void AddStats(const char* name, Metric metric, int stepFilter = -1, bool perStep = false)
    {
        auto s = Summarize(metric, stepFilter, perStep);
        char line[256];
        if (s.count) std::snprintf(line, sizeof(line), "%s %.2f / %.2f / %.2f ms", name, s.average, s.p95, s.maximum);
        else std::snprintf(line, sizeof(line), "%s N/A", name);
        copyText += line;
    }

    void Build(unsigned rigid,std::size_t softBodies,std::size_t softTetrahedra)
    {
        constexpr bool isolated=false;
        unsigned totalSteps = 0, over16 = 0, over33 = 0;
        for (const auto& s : samples)
        {
            totalSteps += s.steps; over16 += s.ms[Frame] > 16.667; over33 += s.ms[Frame] > 33.333;
        }
        char line[512];
        std::snprintf(line, sizeof(line), "Scene %d | %s%s | %dx%d | Window %.2f s (%zu frames) | FPS %.1f\n",
            sceneIndex_ + 1, gpu_?"GPU":"CPU", "", width_, height_, elapsed / 1000, samples.size(), fps_);
        copyText = line;
        const auto& ps=samples.back().particles;
        std::snprintf(line, sizeof(line), "Rigid %zu | Soft %zu (%zu tets) | Blast %u / Chunks %u / Bonds %u | Water %u / Sand %u / Particle %u\n",
            static_cast<size_t>(rigid), softBodies, softTetrahedra, 0u, 0u, 0u, ps.water, ps.sand, ps.water+ps.sand);
        copyText += line;
        copyText += "CPU wall time: AVG / P95 / MAX (overlapping scopes; do not add)\n";
        AddStats("Frame", Frame);
        std::snprintf(line, sizeof(line), " | >16.67 ms %u | >33.33 ms %u\n", over16, over33); copyText += line;
        AddStats("Frame with step", Frame, 1); copyText += " | "; AddStats("without step", Frame, 0); copyText += '\n';
        AddStats("CPU before Present", Cpu); copyText += " | "; AddStats("Present", Present); copyText += '\n';
        AddStats("Scene update", Update); copyText += " | "; AddStats("Scene+Flow draw CPU", DrawCpu); copyText += '\n';
        AddStats(isolated ? "PhysX scene/step (GL drained)" : "PhysX scene/step (wall, includes waits)", Physics, 1, true);
        const auto physicsStats = Summarize(Physics, 1, true);
        copyText += '\n';
        copyText += "Particle GPU draw (async/smoothed): ";
        std::snprintf(line,sizeof(line),"Water %.3f ms  Sand %.3f ms  ",ps.waterMs,ps.sandMs);copyText+=line;
        copyText += "| excludes CUDA/GL upload\n";
        if (physicsStats.count) std::snprintf(line, sizeof(line), "PhysX %.2f ms", physicsStats.average);
        else std::snprintf(line, sizeof(line), "PhysX N/A");
        copyText += line;
        if (totalRenderMs >= 0) std::snprintf(line, sizeof(line), " | Render %.2f ms\n", totalRenderMs);
        else std::snprintf(line, sizeof(line), " | Render N/A\n");
        copyText += line;
        copyText += isolated ? "PhysX isolation ON (profiling changes overlap) | " : "PhysX isolation OFF | ";
        AddStats("Pre-PhysX GL wait/step", RenderWait, 1, true); copyText += '\n';
        if(ps.waterReady){
            const char* names[]={"Background","Depth","Thickness","Pack","Smooth","Normals","Lighting","Composite","Whitewater"};
            copyText+="Water GPU passes (ms)";
            for(int i=0;i<9;++i){std::snprintf(line,sizeof(line)," | %s %.3f",names[i],ps.passes[i]);copyText+=line;}
            copyText+="\n";
        }
        if(ps.sandReady){
            std::snprintf(line,sizeof(line),"Sand GPU: Depth %.3f ms | Shade %.3f ms\n",ps.depth,ps.shade);
            copyText+=line;
        }
        std::snprintf(line, sizeof(line), "Steps/s %.1f / target 60 | Sim/wall %.2fx\n", totalSteps * 1000 / elapsed, totalSteps * 1000 / (60 * elapsed)); copyText += line;
        AddStats("Submit/step", Submit, 1, true); copyText += " | "; AddStats("Fetch/step", Fetch, 1, true); copyText += '\n';
        AddStats("Particle fetch/step", ParticleFetch, 1, true); copyText += " (CPU API durations, not GPU kernels)\n";
        AddStats("Soft upload", Upload); copyText += " | "; AddStats("Soft sync", SoftSync); copyText += " | "; AddStats("Blast", Blast); copyText += " | F1 UI";
    }
    std::deque<Sample> samples;
    std::deque<GraphSample> graph_;
    double elapsed=0,refresh=0;
    double fps_=0;
    int width_=0,height_=0,sceneIndex_=0;
    double totalRenderMs=-1;
    bool gpu_=false;
    std::string sceneName,copyText;
};
} // namespace engine
