#pragma once
#include "Imgui/ImGuiSystem.h"
#include <imgui.h>
#include <cfloat>

namespace engine {
class EditorConfig final {
public:
    static void draw(ImGuiSystem& imgui) {
        if (!ImGui::CollapsingHeader("编辑器配置")) return;
        ImGui::PushID("EditorConfig");

        auto style=imgui.editorStyle();
        bool changed=false;
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x*0.60f);
        static constexpr const char* themes[]={"默认","深色","浅色","紫色"};
        const ImGuiID themeId=ImGui::GetID("SelectedTheme");
        auto* storage=ImGui::GetStateStorage();
        int selectedTheme=storage->GetInt(themeId,0);
        if (ImGui::BeginCombo("配色预设",themes[selectedTheme])) {
            for(int i=0;i<4;++i) {
                const bool selected=selectedTheme==i;
                if(ImGui::Selectable(themes[i],selected)) {
                    selectedTheme=i;
                    storage->SetInt(themeId,i);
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
        }
        changed|=slider("字体大小",style.FontSizeBase,10.0f,28.0f);

        if (ImGui::TreeNode("颜色")) {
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
                ImGuiColorEditFlags_AlphaPreviewHalf | ImGuiColorEditFlags_AlphaBar;
            for (const auto& entry:colors)
                changed|=ImGui::ColorEdit4(entry.label,&style.Colors[entry.color].x,flags);
            ImGui::TreePop();
        }
        if (ImGui::TreeNode("圆角与边框")) {
            changed|=slider("面板圆角",style.WindowRounding,0.0f,20.0f);
            changed|=slider("子面板圆角",style.ChildRounding,0.0f,20.0f);
            changed|=slider("弹出面板圆角",style.PopupRounding,0.0f,20.0f);
            changed|=slider("控件圆角",style.FrameRounding,0.0f,20.0f);
            changed|=slider("滚动条圆角",style.ScrollbarRounding,0.0f,20.0f);
            changed|=slider("滑块圆角",style.GrabRounding,0.0f,20.0f);
            changed|=slider("面板边框",style.WindowBorderSize,0.0f,2.0f);
            changed|=slider("子面板边框",style.ChildBorderSize,0.0f,2.0f);
            changed|=slider("弹出面板边框",style.PopupBorderSize,0.0f,2.0f);
            changed|=slider("控件边框",style.FrameBorderSize,0.0f,2.0f);
            ImGui::TreePop();
        }
        if (ImGui::TreeNode("尺寸与间距")) {
            changed|=spacing("面板内边距（横 / 纵）",style.WindowPadding,0.0f,30.0f);
            changed|=spacing("控件内边距（横 / 纵）",style.FramePadding,0.0f,20.0f);
            changed|=spacing("控件间距（横 / 纵）",style.ItemSpacing,0.0f,30.0f);
            changed|=spacing("控件内部间距（横 / 纵）",style.ItemInnerSpacing,0.0f,20.0f);
            changed|=slider("小折叠栏缩进",style.IndentSpacing,0.0f,40.0f);
            changed|=slider("滚动条宽度",style.ScrollbarSize,8.0f,24.0f);
            changed|=slider("滑块最小尺寸",style.GrabMinSize,6.0f,30.0f);
            ImGui::TreePop();
        }
        if (changed) imgui.setEditorStyle(style);
        if (ImGui::Button("恢复默认")) {
            imgui.resetEditorStyle();
            storage->SetInt(themeId,0);
        }
        ImGui::PopID();
    }
private:
    static bool slider(const char* label,float& value,float minimum,float maximum,const char* format="%.1f") {
        ImGui::PushID(label);
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x*0.60f);
        const bool changed=ImGui::SliderFloat("##Value",&value,minimum,maximum,format,ImGuiSliderFlags_AlwaysClamp);
        ImGui::SameLine(); ImGui::TextWrapped("%s",label);
        ImGui::PopID();
        return changed;
    }
    static bool spacing(const char* label,ImVec2& value,float minimum,float maximum) {
        ImGui::PushID(label);
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x*0.60f);
        const bool changed=ImGui::SliderFloat2("##Value",&value.x,minimum,maximum,"%.1f",ImGuiSliderFlags_AlwaysClamp);
        ImGui::SameLine(); ImGui::TextWrapped("%s",label);
        ImGui::PopID();
        return changed;
    }
};
} // namespace engine
