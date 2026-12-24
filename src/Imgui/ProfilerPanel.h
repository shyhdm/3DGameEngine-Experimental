#pragma once
#include "Imgui/ParameterReset.h"
#include "Core/EditorPresentation.h"
#include "Imgui/PresentationWidgets.h"
#include "LegitProfiler/ImGuiProfilerRenderer.h"
#include <cmath>
#include <cfloat>
#include <cstdio>
#include "Diagnostics/Profiler.h"

namespace engine {

class ProfilerPanel final {
public:
    void draw(bool& open,Profiler& profiler,double debugFps) {
        syncGraphs(profiler);
        const int cpuCount_=profiler.cpuCount(),gpuCount_=profiler.gpuCount();
        int offset_=profiler.historyOffset();
        bool paused_=profiler.paused();
        const float dpi=ImGui::GetStyle().FontScaleDpi;
        const auto* viewport=ImGui::GetMainViewport();
        const float bottom=viewport->WorkPos.y+viewport->WorkSize.y;
        ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x,bottom),ImGuiCond_FirstUseEver,ImVec2(0,1));
        ImGui::SetNextWindowCollapsed(true,ImGuiCond_FirstUseEver);
        PresentationWidgets::initialSize("ProfilerPanel",ImVec2(EditorPresentation::number("presentation/ProfilerPanel/ImVec2/layout/x/1",420)*dpi,EditorPresentation::number("presentation/ProfilerPanel/ImVec2/layout/y/1",320)*dpi));
        ImGui::SetNextWindowSizeConstraints(ImVec2(EditorPresentation::number("presentation/ProfilerPanel/ImVec2/layout/x/2",420)*dpi,EditorPresentation::number("presentation/ProfilerPanel/ImVec2/layout/y/2",320)*dpi),ImVec2(FLT_MAX,FLT_MAX));
        ImGui::SetNextWindowBgAlpha(EditorPresentation::number("presentation/ProfilerPanel/SetNextWindowBgAlpha/layout/alpha/1",.82f));
        const int cpuOffset=std::clamp(offset_,0,std::max(0,cpuCount_-1));
        const int gpuOffset=std::clamp(offset_,0,std::max(0,gpuCount_-1));
        const double cpuMs=profiler.cpuMilliseconds();
        const double gpuMs=profiler.gpuMilliseconds();
        char title[180];
        if(gpuMs>=0)std::snprintf(title,sizeof(title),"Legit profiler [FPS: %.1f   CPU: %.2f ms   GPU: %.2f ms]###Legit profiler",debugFps,cpuMs,gpuMs);
        else std::snprintf(title,sizeof(title),"Legit profiler [FPS: %.1f   CPU: %.2f ms   GPU: --]###Legit profiler",debugFps,cpuMs);
        if(ImGui::Begin(title,&open,ImGuiWindowFlags_NoDocking|ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse)) {
            if(wasCollapsed_) {
                const auto pos=ImGui::GetWindowPos();const auto size=ImGui::GetWindowSize();
                if(pos.y+size.y>bottom) ImGui::SetWindowPos(ImVec2(pos.x,std::max(viewport->WorkPos.y,bottom-size.y)));
            }

            const auto available=ImGui::GetContentRegionAvail();
            const int legend=static_cast<int>(std::min(250*dpi,available.x*.40f));
            const int width=std::max(1,static_cast<int>(available.x)-legend);
            const int height=std::max(1,static_cast<int>((available.y-ImGui::GetFrameHeightWithSpacing()-ImGui::GetStyle().ItemSpacing.y)*.5f));
            const float range=scaleMs_*.001f;
            cpu_.useColoredLegendText=gpu_.useColoredLegendText=true;
            gpu_.RenderTimings(width,legend,height,gpuOffset,range);
            cpu_.RenderTimings(width,legend,height,cpuOffset,range);
            ParameterReset::edit(paused_,false,ImGui::Checkbox(EditorPresentation::label("presentation/ProfilerPanel/text/暂停采样","暂停采样").c_str(),&paused_));ImGui::SameLine();
            ImGui::BeginDisabled(!paused_||cpuCount_<=1);
            const auto& style=ImGui::GetStyle();
            const float sliderWidth=std::max(80*dpi,ImGui::GetContentRegionAvail().x-ImGui::CalcTextSize("历史回退").x-ImGui::CalcTextSize("尺度 (ms)").x-2*style.ItemInnerSpacing.x-style.ItemSpacing.x);
            const float scaleWidth=sliderWidth*.4f;
            ImGui::SetNextItemWidth(sliderWidth*EditorPresentation::number("presentation/ProfilerPanel/SetNextItemWidth/layout/width/1",.6f));
            ParameterReset::edit(offset_,0,ImGui::SliderInt(EditorPresentation::label("presentation/ProfilerPanel/text/历史回退","历史回退").c_str(),&offset_,EditorPresentation::number("presentation/ProfilerPanel/SliderInt/历史回退/minimum/1",0),std::max(0,cpuCount_-1)));
            ImGui::EndDisabled();ImGui::SameLine();
            ImGui::SetNextItemWidth(scaleWidth);
            ParameterReset::edit(scaleMs_,5.f,ImGui::SliderFloat(EditorPresentation::label("presentation/ProfilerPanel/text/尺度 (ms)","尺度 (ms)").c_str(),&scaleMs_,EditorPresentation::number<float>("presentation/ProfilerPanel/SliderFloat/尺度 (ms)/minimum/1",.1f),EditorPresentation::number<float>("presentation/ProfilerPanel/SliderFloat/尺度 (ms)/maximum/1",1000.f),"%.2f",ImGuiSliderFlags_Logarithmic|ImGuiSliderFlags_AlwaysClamp));
            if(!std::isfinite(scaleMs_))scaleMs_=5.f;
            scaleMs_=std::clamp(scaleMs_,.1f,1000.f);
            profiler.setPaused(paused_);profiler.setHistoryOffset(offset_);
        }
        wasCollapsed_=ImGui::IsWindowCollapsed();
        ImGui::End();
    }
private:
    void syncGraphs(const Profiler& profiler) {
        if(source_!=&profiler) {
            cpu_=ImGuiUtils::ProfilerGraph(Profiler::historySize);gpu_=ImGuiUtils::ProfilerGraph(Profiler::historySize);
            cpuLoaded_=gpuLoaded_=0;source_=&profiler;
        }
        const auto cpuLatest=profiler.cpuSequence(),gpuLatest=profiler.gpuSequence();
        for(auto sequence=std::max(cpuLoaded_+1,cpuLatest-profiler.cpuCount()+1);sequence<=cpuLatest;++sequence) {
            const auto& tasks=profiler.cpuFrame(static_cast<int>(cpuLatest-sequence));
            cpu_.LoadFrameData(tasks.data(),tasks.size());
        }
        for(auto sequence=std::max(gpuLoaded_+1,gpuLatest-profiler.gpuCount()+1);sequence<=gpuLatest;++sequence) {
            const auto& task=profiler.gpuFrame(static_cast<int>(gpuLatest-sequence));gpu_.LoadFrameData(&task,1);
        }
        cpuLoaded_=cpuLatest;gpuLoaded_=gpuLatest;
    }
    ImGuiUtils::ProfilerGraph cpu_{Profiler::historySize},gpu_{Profiler::historySize};
    const Profiler* source_=nullptr;
    std::uint64_t cpuLoaded_=0,gpuLoaded_=0;
    float scaleMs_=5.f;
    bool wasCollapsed_=true;
};
}
