#pragma once
#include "Imgui/ParameterReset.h"
#include "Core/EditorPresentation.h"
#include "Diagnostics/DrawCalls.h"
#include <imgui.h>
#include <imgui_stdlib.h>
#include <cfloat>
#include <cstdio>

namespace engine {
class DrawCallsPanel final {
public:
    void draw(bool& open,DrawCalls& stats) {
        const auto* viewport=ImGui::GetMainViewport();const auto dpi=ImGui::GetStyle().FontScaleDpi;
        ImGui::SetNextWindowPos({viewport->WorkPos.x,viewport->WorkPos.y+viewport->WorkSize.y-ImGui::GetFrameHeight()},ImGuiCond_FirstUseEver,{0,1});
        ImGui::SetNextWindowSize({420*dpi,320*dpi},ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowCollapsed(true,ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSizeConstraints({420*dpi,320*dpi},{FLT_MAX,FLT_MAX});
        const auto& frame=stats.frame();
        char title[100];std::snprintf(title,sizeof(title),"DrawCalls [Total: %llu]###DrawCalls",static_cast<unsigned long long>(frame.events.size()));
        if(ImGui::Begin(title,&open,ImGuiWindowFlags_NoDocking)) {
            if(wasCollapsed_) {
                const auto pos=ImGui::GetWindowPos();const auto size=ImGui::GetWindowSize();const auto bottom=viewport->WorkPos.y+viewport->WorkSize.y;
                if(pos.y+size.y>bottom)ImGui::SetWindowPos({pos.x,std::max(viewport->WorkPos.y,bottom-size.y)});
            }
            ImGui::SetNextItemWidth(EditorPresentation::number("presentation/DrawCallsPanel/SetNextItemWidth/layout/width/1",110)*dpi);
            ParameterReset::edit(stage_,0,ImGui::Combo(EditorPresentation::label("presentation/DrawCallsPanel/text/阶段","阶段").c_str(),&stage_,"All\0Scene\0Outline\0Physics\0Preview\0ImGui\0Other\0"));ImGui::SameLine();
            const auto& style=ImGui::GetStyle();
            const float copyWidth=ImGui::CalcTextSize("复制").x+2*style.FramePadding.x;
            ImGui::SetNextItemWidth(std::max(40*dpi,ImGui::GetContentRegionAvail().x-ImGui::CalcTextSize("搜索").x-style.ItemInnerSpacing.x-style.ItemSpacing.x-copyWidth));
            ImGui::InputText(EditorPresentation::label("presentation/DrawCallsPanel/text/搜索","搜索").c_str(),&filter_);ImGui::SameLine();
            const bool copy=ImGui::Button(EditorPresentation::label("presentation/DrawCallsPanel/text/复制","复制").c_str());
            const auto query=lower(filter_);std::vector<std::size_t> rows;rows.reserve(frame.events.size());
            for(std::size_t i=0;i<frame.events.size();++i) {
                const auto& e=frame.events[i];if(stage_&&static_cast<int>(e.stage)!=stage_-1)continue;
                if(!query.empty()&&lower(std::string(DrawCalls::stageName(e.stage))+" "+e.pass+" "+e.object+" "+e.mesh+" "+e.api+" "+std::to_string(e.objectId)).find(query)==std::string::npos)continue;
                rows.push_back(i);
            }
            if(copy) {
                const auto text=copyText(frame,rows,stage_?DrawCalls::stageName(static_cast<DrawCalls::Stage>(stage_-1)):"All",filter_);
                ImGui::SetClipboardText(text.c_str());
            }
            if(ImGui::BeginTable("DrawSources",7,ImGuiTableFlags_Borders|ImGuiTableFlags_RowBg|ImGuiTableFlags_Resizable|ImGuiTableFlags_ScrollX|ImGuiTableFlags_ScrollY,ImGui::GetContentRegionAvail())) {
                ImGui::TableSetupScrollFreeze(1,1);
                constexpr const char* columns[]={"#","Stage / Pass","Object","Mesh","API","Instances","Triangles"};
                constexpr float widths[]={45,120,140,130,185,75,75};
                for(int i=0;i<7;++i)ImGui::TableSetupColumn(columns[i],ImGuiTableColumnFlags_WidthFixed,widths[i]*dpi);
                ImGui::TableHeadersRow();ImGuiListClipper clipper;clipper.Begin(static_cast<int>(rows.size()));
                while(clipper.Step())for(int row=clipper.DisplayStart;row<clipper.DisplayEnd;++row) {
                    const auto index=rows[row];const auto& e=frame.events[index];ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);ImGui::Text("%llu",static_cast<unsigned long long>(index+1));
                    ImGui::TableSetColumnIndex(1);ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(colors_[static_cast<std::size_t>(e.stage)]),"%s / %s",DrawCalls::stageName(e.stage),e.pass.c_str());
                    ImGui::TableSetColumnIndex(2);if(e.objectId)ImGui::Text("%s #%llu",e.object.c_str(),static_cast<unsigned long long>(e.objectId));else ImGui::TextUnformatted(e.object.empty()?"—":e.object.c_str());
                    ImGui::TableSetColumnIndex(3);ImGui::TextUnformatted(e.mesh.empty()?"—":e.mesh.c_str());
                    if(ImGui::IsItemHovered())ImGui::SetTooltip("%s\nResource: %llu",e.mesh.c_str(),static_cast<unsigned long long>(e.resource));
                    ImGui::TableSetColumnIndex(4);ImGui::TextUnformatted(e.api.c_str());
                    ImGui::TableSetColumnIndex(5);if(e.countsKnown)ImGui::Text("%llu",static_cast<unsigned long long>(e.instances));else ImGui::TextUnformatted(EditorPresentation::text("presentation/DrawCallsPanel/text/—","—").c_str());
                    ImGui::TableSetColumnIndex(6);if(e.countsKnown)ImGui::Text("%llu",static_cast<unsigned long long>(e.triangles()));else ImGui::TextUnformatted(EditorPresentation::text("presentation/DrawCallsPanel/text/—","—").c_str());

                }
                ImGui::EndTable();
            }
        }
        wasCollapsed_=ImGui::IsWindowCollapsed();
        ImGui::End();
    }
private:
    inline static constexpr std::array<ImU32,DrawCalls::stageCount> colors_={IM_COL32(70,160,240,255),IM_COL32(180,90,225,255),IM_COL32(80,200,110,255),IM_COL32(55,185,175,255),IM_COL32(235,100,70,255),IM_COL32(160,160,160,255)};
    static std::string cell(std::string_view value) {
        std::string result;
        for(char c:value) {
            if(c=='\t')result+="\\t";
            else if(c=='\r')result+="\\r";
            else if(c=='\n')result+="\\n";
            else result+=c;
        }
        return result;
    }
    static std::string copyText(const DrawCalls::Frame& frame,const std::vector<std::size_t>& rows,std::string_view stage,std::string_view filter) {
        std::uint64_t triangles=0,instances=0,unknown=0;
        for(auto index:rows){const auto& e=frame.events[index];if(e.countsKnown){triangles+=e.triangles();instances+=e.instances;}else ++unknown;}
        std::string text="DrawCalls | Frame: "+std::to_string(frame.number)+" | Total: "+std::to_string(frame.events.size())+" | Listed: "+std::to_string(rows.size())+"\n";
        text+="Stage: "+cell(stage)+" | Search: "+cell(filter)+"\n";
        text+="Listed triangles: "+std::to_string(triangles)+" | Listed instances: "+std::to_string(instances)+" | Unknown GPU indirect counts: "+std::to_string(unknown)+"\n";
        text+="#\tStage / Pass\tObject\tMesh\tAPI\tInstances\tTriangles\n";
        for(auto index:rows) {
            const auto& e=frame.events[index];
            auto object=e.object.empty()?std::string("—"):e.object;
            if(e.objectId)object=e.object+" #"+std::to_string(e.objectId);
            text+=std::to_string(index+1)+"\t"+DrawCalls::stageName(e.stage)+" / "+cell(e.pass)+"\t"+cell(object)+"\t"+cell(e.mesh.empty()?"—":e.mesh)+"\t"+cell(e.api)+"\t";
            text+=e.countsKnown?std::to_string(e.instances)+"\t"+std::to_string(e.triangles()):"—\t—";
            text+='\n';
        }
        return text;
    }
    static std::string lower(std::string_view text){std::string result(text);for(auto& c:result)if(c>='A'&&c<='Z')c=static_cast<char>(c+('a'-'A'));return result;}
    int stage_=0;std::string filter_;bool wasCollapsed_=true;
};
}
