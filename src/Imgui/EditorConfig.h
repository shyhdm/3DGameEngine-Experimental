#pragma once
#include "Imgui/ParameterReset.h"
#include "Core/EditorPresentation.h"
#include "Imgui/ImGuiSystem.h"
#include <imgui.h>
#include <cfloat>

namespace engine {
class EditorConfig final {
public:
    inline static int selectedTheme=0;
    static void draw(auto& imgui) {
        if (!ImGui::CollapsingHeader(EditorPresentation::label("presentation/EditorConfig/text/编辑器配置","编辑器配置").c_str())) return;
        ImGui::PushID("EditorConfig");

        auto style=imgui.editorStyle();
        const auto& defaults=imgui.defaultEditorStyle();
        bool changed=false;
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x*EditorPresentation::number("presentation/EditorConfig/SetNextItemWidth/layout/width/1",0.60f));
        static constexpr const char* themes[]={"默认","深色","浅色","紫色"};

        if (ImGui::BeginCombo(EditorPresentation::label("presentation/EditorConfig/text/配色预设","配色预设").c_str(),themes[selectedTheme])) {
            for(int i=0;i<4;++i) {
                const bool selected=selectedTheme==i;
                if(ImGui::Selectable(themes[i],selected)) {
                    selectedTheme=i;

                    switch(i) {
                    case 0:
                        for(int color=0;color<ImGuiCol_COUNT;++color)
                            style.Colors[color]=imgui.defaultEditorStyle().Colors[color];
                        break;
                    case 1: ImGui::StyleColorsDark(&style); break;
                    case 2: ImGui::StyleColorsLight(&style); break;
                    case 3: ImGui::StyleColorsClassic(&style); break;
                    }
                    changed=true;
                }
                if(selected) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }else if(ParameterReset::requested()){
            selectedTheme=0;
            for(int i=0;i<ImGuiCol_COUNT;++i)style.Colors[i]=defaults.Colors[i];
            changed=true;
        }
        changed|=slider("字体大小",style.FontSizeBase,defaults.FontSizeBase,10.0f,28.0f);

        if (ImGui::TreeNode(EditorPresentation::label("presentation/EditorConfig/text/颜色","颜色").c_str())) {
            struct ColorEntry { const char* label; ImGuiCol color; };
            static constexpr ColorEntry colors[]={
                {"面板背景",ImGuiCol_WindowBg},
                {"子面板背景",ImGuiCol_ChildBg},
                {"弹出面板背景",ImGuiCol_PopupBg},
                {"文字",ImGuiCol_Text},
                {"禁用文字",ImGuiCol_TextDisabled},
                {"边框",ImGuiCol_Border},
                {"标题栏",ImGuiCol_TitleBg},
                {"标题栏激活",ImGuiCol_TitleBgActive},
                {"标题栏折叠",ImGuiCol_TitleBgCollapsed},
                {"折叠栏",ImGuiCol_Header},
                {"折叠栏悬停",ImGuiCol_HeaderHovered},
                {"折叠栏激活",ImGuiCol_HeaderActive},
                {"按钮",ImGuiCol_Button},
                {"按钮悬停",ImGuiCol_ButtonHovered},
                {"按钮激活",ImGuiCol_ButtonActive},
                {"输入框背景",ImGuiCol_FrameBg},
                {"输入框悬停",ImGuiCol_FrameBgHovered},
                {"输入框激活",ImGuiCol_FrameBgActive},
                {"勾选标记",ImGuiCol_CheckMark},
                {"滑块",ImGuiCol_SliderGrab},
                {"滑块激活",ImGuiCol_SliderGrabActive},
                {"滚动条背景",ImGuiCol_ScrollbarBg},
                {"滚动条滑块",ImGuiCol_ScrollbarGrab},
                {"滚动条悬停",ImGuiCol_ScrollbarGrabHovered},
                {"滚动条激活",ImGuiCol_ScrollbarGrabActive},
                {"缩放手柄",ImGuiCol_ResizeGrip},
                {"缩放手柄悬停",ImGuiCol_ResizeGripHovered},
                {"缩放手柄激活",ImGuiCol_ResizeGripActive},
                {"分隔线",ImGuiCol_Separator},
                {"分隔线悬停",ImGuiCol_SeparatorHovered},
                {"分隔线激活",ImGuiCol_SeparatorActive},
            };
            constexpr ImGuiColorEditFlags flags=ImGuiColorEditFlags_NoInputs |
                ImGuiColorEditFlags_AlphaPreviewHalf | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_NoOptions;
            for (const auto& entry:colors)
                changed|=ParameterReset::edit(style.Colors[entry.color],defaults.Colors[entry.color],ImGui::ColorEdit4(entry.label,&style.Colors[entry.color].x,flags));
            ImGui::TreePop();
        }
        if (ImGui::TreeNode(EditorPresentation::label("presentation/EditorConfig/text/圆角与边框","圆角与边框").c_str())) {
            changed|=slider("面板圆角",style.WindowRounding,defaults.WindowRounding,0.0f,20.0f);
            changed|=slider("子面板圆角",style.ChildRounding,defaults.ChildRounding,0.0f,20.0f);
            changed|=slider("弹出面板圆角",style.PopupRounding,defaults.PopupRounding,0.0f,20.0f);
            changed|=slider("控件圆角",style.FrameRounding,defaults.FrameRounding,0.0f,20.0f);
            changed|=slider("滚动条圆角",style.ScrollbarRounding,defaults.ScrollbarRounding,0.0f,20.0f);
            changed|=slider("滑块圆角",style.GrabRounding,defaults.GrabRounding,0.0f,20.0f);
            changed|=slider("面板边框",style.WindowBorderSize,defaults.WindowBorderSize,0.0f,2.0f);
            changed|=slider("子面板边框",style.ChildBorderSize,defaults.ChildBorderSize,0.0f,2.0f);
            changed|=slider("弹出面板边框",style.PopupBorderSize,defaults.PopupBorderSize,0.0f,2.0f);
            changed|=slider("控件边框",style.FrameBorderSize,defaults.FrameBorderSize,0.0f,2.0f);
            ImGui::TreePop();
        }
        if (ImGui::TreeNode(EditorPresentation::label("presentation/EditorConfig/text/尺寸与间距","尺寸与间距").c_str())) {
            changed|=spacing("面板内边距（横 / 纵）",style.WindowPadding,defaults.WindowPadding,0.0f,30.0f);
            changed|=spacing("控件内边距（横 / 纵）",style.FramePadding,defaults.FramePadding,0.0f,20.0f);
            changed|=spacing("控件间距（横 / 纵）",style.ItemSpacing,defaults.ItemSpacing,0.0f,30.0f);
            changed|=spacing("控件内部间距（横 / 纵）",style.ItemInnerSpacing,defaults.ItemInnerSpacing,0.0f,20.0f);
            changed|=slider("小折叠栏缩进",style.IndentSpacing,defaults.IndentSpacing,0.0f,40.0f);
            changed|=slider("滚动条宽度",style.ScrollbarSize,defaults.ScrollbarSize,8.0f,24.0f);
            changed|=slider("滑块最小尺寸",style.GrabMinSize,defaults.GrabMinSize,6.0f,30.0f);
            ImGui::TreePop();
        }
        if (changed) imgui.setEditorStyle(style);
        if (ImGui::Button(EditorPresentation::label("presentation/EditorConfig/text/恢复默认","恢复默认").c_str())) {
            imgui.resetEditorStyle();
            selectedTheme=0;
        }
        ImGui::PopID();
    }
private:
    static bool slider(const char* label,float& value,float initial,float minimum,float maximum,const char* format="%.1f") {
        ImGui::PushID(label);
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x*EditorPresentation::number("presentation/EditorConfig/SetNextItemWidth/layout/width/2",0.60f));
        const bool changed=ParameterReset::edit(value,initial,ImGui::SliderFloat("##Value",&value,minimum,maximum,format,ImGuiSliderFlags_AlwaysClamp));
        ImGui::SameLine(); ImGui::TextWrapped("%s",label);
        ImGui::PopID();
        return changed;
    }
    static bool spacing(const char* label,ImVec2& value,const ImVec2& initial,float minimum,float maximum) {
        ImGui::PushID(label);
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x*EditorPresentation::number("presentation/EditorConfig/SetNextItemWidth/layout/width/3",0.60f));
        const bool changed=ParameterReset::edit(value,initial,ImGui::SliderFloat2("##Value",&value.x,minimum,maximum,"%.1f",ImGuiSliderFlags_AlwaysClamp));
        ImGui::SameLine(); ImGui::TextWrapped("%s",label);
        ImGui::PopID();
        return changed;
    }
};
} // namespace engine
