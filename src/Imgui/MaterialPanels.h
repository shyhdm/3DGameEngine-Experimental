#pragma once
#include "Core/EditorPresentation.h"
#include "Imgui/EditWidgets.h"
#include "Rendering/MaterialShading.h"

namespace engine {
class MaterialPanels final {
    using M=MaterialSettings;
    static void drawMetallicRoughness(MetallicRoughnessParameters& material){
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/金属度","金属度").c_str(),&material.metallic,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/金属度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/金属度/maximum/1",1),"%.3f");
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/粗糙度","粗糙度").c_str(),&material.roughness,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/粗糙度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/粗糙度/maximum/1",1),"%.3f");
    }
    static void drawClearcoat(ClearcoatParameters& material){
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/清漆强度","清漆强度").c_str(),&material.clearcoat,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/清漆强度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/清漆强度/maximum/1",1),"%.3f");
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/清漆粗糙度","清漆粗糙度").c_str(),&material.clearcoatRoughness,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/清漆粗糙度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/清漆粗糙度/maximum/1",1),"%.3f");
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/清漆法线强度","清漆法线强度").c_str(),&material.clearcoatNormalScale,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/清漆法线强度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/清漆法线强度/maximum/1",4));
    }
    static void drawSheen(SheenParameters& material){
        EditWidgets::ColorEdit3(EditorPresentation::label("presentation/MaterialEditor/text/绒光颜色","绒光颜色").c_str(),&material.sheenColor.x,ImGuiColorEditFlags_Float);
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/绒光粗糙度","绒光粗糙度").c_str(),&material.sheenRoughness,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/绒光粗糙度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/绒光粗糙度/maximum/1",1));
    }
    static void drawSpecular(SpecularParameters& material){
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/镜面强度","镜面强度").c_str(),&material.specularFactor,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/镜面强度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/镜面强度/maximum/1",1));
        EditWidgets::ColorEdit3(EditorPresentation::label("presentation/MaterialEditor/text/镜面颜色","镜面颜色").c_str(),&material.specularColor.x,ImGuiColorEditFlags_Float|ImGuiColorEditFlags_HDR);
    }
    static void drawAnisotropy(AnisotropyParameters& material){
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/各向异性","各向异性").c_str(),&material.anisotropy,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/各向异性/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/各向异性/maximum/1",1));
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/各向异性旋转","各向异性旋转").c_str(),&material.anisotropyRotation,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/各向异性旋转/minimum/1",-3.141593f),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/各向异性旋转/maximum/1",3.141593f));
    }
    static void drawIridescence(IridescenceParameters& material){
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/虹彩强度","虹彩强度").c_str(),&material.iridescence,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/虹彩强度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/虹彩强度/maximum/1",1));
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/薄膜折射率","薄膜折射率").c_str(),&material.iridescenceIor,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/薄膜折射率/minimum/1",1),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/薄膜折射率/maximum/1",3));
        EditWidgets::DragFloat(EditorPresentation::label("presentation/MaterialEditor/text/薄膜最小厚度","薄膜最小厚度").c_str(),&material.iridescenceThicknessMin,EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/薄膜最小厚度/speed/1",1),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/薄膜最小厚度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/薄膜最小厚度/maximum/1",10000),"%.1f nm",ImGuiSliderFlags_AlwaysClamp);
        EditWidgets::DragFloat(EditorPresentation::label("presentation/MaterialEditor/text/薄膜最大厚度","薄膜最大厚度").c_str(),&material.iridescenceThicknessMax,EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/薄膜最大厚度/speed/1",1),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/薄膜最大厚度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/薄膜最大厚度/maximum/1",10000),"%.1f nm",ImGuiSliderFlags_AlwaysClamp);
    }
    static void drawGlass(GlassParameters& material){
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/透射强度","透射强度").c_str(),&material.transmission,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/透射强度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/透射强度/maximum/1",1));
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/折射率","折射率").c_str(),&material.ior,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/折射率/minimum/1",1),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/折射率/maximum/1",3));
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/色散","色散").c_str(),&material.dispersion,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/色散/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/色散/maximum/1",10));
    }
    static void drawAbsorption(AbsorptionParameters& material){
        EditWidgets::DragFloat(EditorPresentation::label("presentation/MaterialEditor/text/厚度","厚度").c_str(),&material.thickness,EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/厚度/speed/1",.01f),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/厚度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/厚度/maximum/1",10000),"%.3f",ImGuiSliderFlags_AlwaysClamp);
        EditWidgets::ColorEdit3(EditorPresentation::label("presentation/MaterialEditor/text/吸收颜色","吸收颜色").c_str(),&material.attenuationColor.x,ImGuiColorEditFlags_Float);
        EditWidgets::DragFloat(EditorPresentation::label("presentation/MaterialEditor/text/吸收距离","吸收距离").c_str(),&material.attenuationDistance,EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/吸收距离/speed/1",.01f),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/吸收距离/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/吸收距离/maximum/1",1e9f),"%.3f",ImGuiSliderFlags_AlwaysClamp);
    }
    static void drawDiffuseTransmission(DiffuseTransmissionParameters& material){
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/漫透射","漫透射").c_str(),&material.diffuseTransmission,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/漫透射/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/漫透射/maximum/1",1));
        EditWidgets::ColorEdit3(EditorPresentation::label("presentation/MaterialEditor/text/漫透射颜色","漫透射颜色").c_str(),&material.diffuseTransmissionColor.x,ImGuiColorEditFlags_Float);
    }
    static void drawRetroreflection(RetroreflectionParameters& material){
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/回归反射","回归反射").c_str(),&material.retroreflection,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/回归反射/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/回归反射/maximum/1",1));
    }
    static void drawVolume(VolumeParameters& material){
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/体积散射","体积散射").c_str(),&material.volumeScatter,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/体积散射/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/体积散射/maximum/1",1));
        EditWidgets::ColorEdit3(EditorPresentation::label("presentation/MaterialEditor/text/散射颜色","散射颜色").c_str(),&material.multiscatterColor.x,ImGuiColorEditFlags_Float);
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/散射方向性","散射方向性").c_str(),&material.scatterAnisotropy,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/散射方向性/minimum/1",-.9f),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/散射方向性/maximum/1",.9f));
    }
    static void drawDiamond(DiamondParameters material){
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/粗糙度","粗糙度").c_str(),&material.roughness,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/粗糙度/minimum/1",0),.12f,"%.3f",ImGuiSliderFlags_AlwaysClamp);
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/折射率","折射率").c_str(),&material.ior,1.001f,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/折射率/maximum/1",3),"%.3f",ImGuiSliderFlags_AlwaysClamp);
        EditWidgets::ColorEdit3(EditorPresentation::label("presentation/MaterialEditor/text/吸收颜色","吸收颜色").c_str(),&material.attenuationColor.x,ImGuiColorEditFlags_Float);
        EditWidgets::DragFloat(EditorPresentation::label("presentation/MaterialEditor/text/吸收距离","吸收距离").c_str(),&material.attenuationDistance,EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/吸收距离/speed/1",.01f),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/吸收距离/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/吸收距离/maximum/1",1e9f),"%.3f",ImGuiSliderFlags_AlwaysClamp);
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/色散","色散").c_str(),&material.dispersion,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/色散/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/色散/maximum/1",10));
    }
    static void drawJelly(JellyParameters material){
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/粗糙度","粗糙度").c_str(),&material.roughness,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/粗糙度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/粗糙度/maximum/1",1),"%.3f");
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/清漆强度","清漆强度").c_str(),&material.clearcoat,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/清漆强度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/清漆强度/maximum/1",1),"%.3f");
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/透射强度","透射强度").c_str(),&material.transmission,.001f,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/透射强度/maximum/1",1),"%.3f",ImGuiSliderFlags_AlwaysClamp);
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/折射率","折射率").c_str(),&material.ior,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/折射率/minimum/1",1),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/折射率/maximum/1",3));
        EditWidgets::DragFloat(EditorPresentation::label("presentation/MaterialEditor/text/厚度","厚度").c_str(),&material.thickness,EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/厚度/speed/1",.01f),.001f,EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/厚度/maximum/1",10000),"%.3f",ImGuiSliderFlags_AlwaysClamp);
        EditWidgets::ColorEdit3(EditorPresentation::label("presentation/MaterialEditor/text/吸收颜色","吸收颜色").c_str(),&material.attenuationColor.x,ImGuiColorEditFlags_Float);
        EditWidgets::DragFloat(EditorPresentation::label("presentation/MaterialEditor/text/吸收距离","吸收距离").c_str(),&material.attenuationDistance,EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/吸收距离/speed/1",.01f),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/吸收距离/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/吸收距离/maximum/1",1e9f),"%.3f",ImGuiSliderFlags_AlwaysClamp);
    }
    static void drawClassic(ClassicParameters material){
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/高光强度","高光强度").c_str(),&material.specular,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/高光强度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/高光强度/maximum/1",1),"%.3f");
        EditWidgets::DragFloat(EditorPresentation::label("presentation/MaterialEditor/text/高光指数","高光指数").c_str(),&material.shininess,EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/高光指数/speed/1",.5f),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/高光指数/minimum/1",1),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/高光指数/maximum/1",1024),"%.1f",ImGuiSliderFlags_AlwaysClamp);
        EditWidgets::DragFloat(EditorPresentation::label("presentation/MaterialEditor/text/漫反射","漫反射").c_str(),&material.diffuse,EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/漫反射/speed/1",.005f),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/漫反射/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/漫反射/maximum/1",2),"%.3f",ImGuiSliderFlags_AlwaysClamp);
    }
    static void drawPbr(M& material,unsigned effects){
        drawMetallicRoughness(material);
        if(effects&M::Coat)drawClearcoat(material);
        if(effects&M::Velvet)drawSheen(material);
        if(effects&M::Specular)drawSpecular(material);
        if(effects&M::Brushed)drawAnisotropy(material);
        if(effects&M::Film)drawIridescence(material);
        if(effects&M::Glass)drawGlass(material);
        else if(effects&M::Refraction){
            EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/折射率","折射率").c_str(),&material.ior,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/折射率/minimum/1",1),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/折射率/maximum/1",3));
        }
        if(effects&(M::Glass|M::Scatter))drawAbsorption(material);
        if(effects&M::Translucent)drawDiffuseTransmission(material);
        if(effects&M::Retro)drawRetroreflection(material);
        if(effects&M::Scatter)drawVolume(material);
    }
public:
    static void draw(MaterialShading shader,M& material,glm::vec2& surface){
        using Model=MaterialShading::Model;
        switch(shader.model){
        case Model::Classic:drawClassic({surface.x,surface.y,material.diffuse});break;
        case Model::Diamond:
            drawDiamond({material.roughness,material.ior,material.attenuationColor,
                         material.attenuationDistance,material.dispersion});
            break;
        case Model::Jelly:
            drawJelly({material.roughness,material.clearcoat,material.transmission,material.ior,
                       material.thickness,material.attenuationColor,material.attenuationDistance});
            break;
        case Model::Pbr:drawPbr(material,shader.effects);break;
        case Model::Unlit:break;
        }
    }
};
} // namespace engine
