#pragma once
#include <imgui.h>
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
    struct Sample { std::array<double,MetricCount> ms{}; unsigned steps=0; };
    void Reset() { samples.clear(); elapsed=refresh=0; copyText.clear(); sceneName.clear(); fps_=0; }
    void Record(const std::string& scene,unsigned rigid,int width,int height,const Sample& sample,int sceneIndex=0,double renderGpuMs=-1,bool useGpu=false) {
        for(double value:sample.ms) if(!std::isfinite(value) || value<0) return;
        if(sample.ms[Frame]<=0) return;
        if(sceneName!=scene || width_!=width || height_!=height || gpu_!=useGpu) Reset();
        gpu_=useGpu;
        sceneName=scene; width_=width; height_=height; sceneIndex_=sceneIndex; totalRenderMs=renderGpuMs;
        samples.push_back(sample); elapsed+=sample.ms[Frame]; refresh+=sample.ms[Frame];
        while(samples.size()>1 && (elapsed-samples.front().ms[Frame]>=2000 || samples.size()>16384)) {
            elapsed-=samples.front().ms[Frame]; samples.pop_front();
        }
        if(refresh<500 && !copyText.empty()) return;
        refresh=0; fps_=1000*samples.size()/elapsed; Build(rigid);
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
    void Draw() const
    {
        const auto* viewport = ImGui::GetMainViewport();
        float scale = ImGui::GetStyle().FontScaleDpi;
        ImVec2 position(viewport->WorkPos.x + 8 * scale, viewport->WorkPos.y + 6 * scale);
        auto* draw = ImGui::GetBackgroundDrawList();
        DrawText(copyText,position,15*scale);
        if (samples.empty()) return;
        position.y += 17 * scale * static_cast<float>(std::count(copyText.begin(), copyText.end(), '\n') + 1);
        const float w = 390 * scale, h = 52 * scale;
        draw->AddRectFilled(position, ImVec2(position.x + w, position.y + h), IM_COL32(0, 0, 0, 160));
        float budgetY = position.y + h * (1 - 16.667f / 50.f);
        draw->AddLine(ImVec2(position.x, budgetY), ImVec2(position.x + w, budgetY), IM_COL32(100, 160, 100, 180));
        const size_t n = std::min<size_t>(240, samples.size());
        for (size_t i = 1; i < n; ++i)
        {
            const auto& a = samples[samples.size() - n + i - 1];
            const auto& b = samples[samples.size() - n + i];
            draw->AddLine(ImVec2(position.x + w * float(i - 1) / float(n - 1), position.y + h * (1 - float(std::min(a.ms[Frame], 50.0)) / 50)),
                ImVec2(position.x + w * float(i) / float(n - 1), position.y + h * (1 - float(std::min(b.ms[Frame], 50.0)) / 50)),
                b.steps ? IM_COL32(255, 180, 60, 255) : IM_COL32(90, 200, 255, 255));
        }
        draw->AddText(ImGui::GetFont(), 14 * scale, ImVec2(position.x, position.y + h), IM_COL32(255, 255, 255, 255),
            "Last 240 frames | 0-50 ms | green: 16.67 ms | orange: physics");
    }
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

    void Build(unsigned rigid)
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
        std::snprintf(line, sizeof(line), "Rigid %zu | Soft %zu | Blast %u / Chunks %u / Bonds %u | Water %u / Sand %u / Particle %u\n",
            static_cast<size_t>(rigid), size_t{0}, 0u, 0u, 0u, 0u, 0u, 0u);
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
        copyText += "Water N/A  Sand N/A  ";
        copyText += "| excludes CUDA/GL upload\n";
        if (physicsStats.count) std::snprintf(line, sizeof(line), "PhysX %.2f ms", physicsStats.average);
        else std::snprintf(line, sizeof(line), "PhysX N/A");
        copyText += line;
        if (totalRenderMs >= 0) std::snprintf(line, sizeof(line), " | Render %.2f ms\n", totalRenderMs);
        else std::snprintf(line, sizeof(line), " | Render N/A\n");
        copyText += line;
        copyText += isolated ? "PhysX isolation ON (profiling changes overlap) | " : "PhysX isolation OFF | ";
        AddStats("Pre-PhysX GL wait/step", RenderWait, 1, true); copyText += '\n';
        copyText += "Water GPU passes: N/A (no water render or awaiting queries)\n";
        copyText += "Sand GPU: Depth N/A | Shade N/A\n";
        std::snprintf(line, sizeof(line), "Steps/s %.1f / target 60 | Sim/wall %.2fx\n", totalSteps * 1000 / elapsed, totalSteps * 1000 / (60 * elapsed)); copyText += line;
        AddStats("Submit/step", Submit, 1, true); copyText += " | "; AddStats("Fetch/step", Fetch, 1, true); copyText += '\n';
        AddStats("Particle fetch/step", ParticleFetch, 1, true); copyText += " (CPU API durations, not GPU kernels)\n";
        AddStats("Soft upload", Upload); copyText += " | "; AddStats("Soft sync", SoftSync); copyText += " | "; AddStats("Blast", Blast); copyText += " | F1 UI";
    }
    std::deque<Sample> samples;
    double elapsed=0,refresh=0;
    double fps_=0;
    int width_=0,height_=0,sceneIndex_=0;
    double totalRenderMs=-1;
    bool gpu_=false;
    std::string sceneName,copyText;
};
} // namespace engine
