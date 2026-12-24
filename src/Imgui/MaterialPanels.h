#pragma once
#include "Core/EditorPresentation.h"
#include "Imgui/EditWidgets.h"
#include "Rendering/MaterialShading.h"

namespace engine {
class MaterialPanels final {
    using M=MaterialSettings;
    static void drawLayer(MetallicRoughnessParameters& material,const M& defaults){
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/金属度","金属度").c_str(),&material.metallic,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/金属度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/金属度/maximum/1",1),"%.3f");
        EditWidgets::resetOnRightClick(material.metallic,defaults.metallic);
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/粗糙度","粗糙度").c_str(),&material.roughness,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/粗糙度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/粗糙度/maximum/1",1),"%.3f");
        EditWidgets::resetOnRightClick(material.roughness,defaults.roughness);
    }
    static void drawLayer(ClearcoatParameters& material,const M& defaults){
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/清漆强度","清漆强度").c_str(),&material.clearcoat,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/清漆强度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/清漆强度/maximum/1",1),"%.3f");
        EditWidgets::resetOnRightClick(material.clearcoat,defaults.clearcoat);
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/清漆粗糙度","清漆粗糙度").c_str(),&material.clearcoatRoughness,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/清漆粗糙度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/清漆粗糙度/maximum/1",1),"%.3f");
        EditWidgets::resetOnRightClick(material.clearcoatRoughness,defaults.clearcoatRoughness);
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/清漆法线强度","清漆法线强度").c_str(),&material.clearcoatNormalScale,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/清漆法线强度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/清漆法线强度/maximum/1",4));
        EditWidgets::resetOnRightClick(material.clearcoatNormalScale,defaults.clearcoatNormalScale);
    }
    static void drawLayer(SheenParameters& material,const M& defaults){
        EditWidgets::ColorEdit3(EditorPresentation::label("presentation/MaterialEditor/text/绒光颜色","绒光颜色").c_str(),&material.sheenColor.x,ImGuiColorEditFlags_Float|ImGuiColorEditFlags_NoOptions);
        EditWidgets::resetOnRightClick(material.sheenColor,defaults.sheenColor);
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/绒光粗糙度","绒光粗糙度").c_str(),&material.sheenRoughness,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/绒光粗糙度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/绒光粗糙度/maximum/1",1));
        EditWidgets::resetOnRightClick(material.sheenRoughness,defaults.sheenRoughness);
    }
    static void drawLayer(SpecularParameters& material,const M& defaults){
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/镜面强度","镜面强度").c_str(),&material.specularFactor,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/镜面强度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/镜面强度/maximum/1",1));
        EditWidgets::resetOnRightClick(material.specularFactor,defaults.specularFactor);
        EditWidgets::ColorEdit3(EditorPresentation::label("presentation/MaterialEditor/text/镜面颜色","镜面颜色").c_str(),&material.specularColor.x,ImGuiColorEditFlags_Float|ImGuiColorEditFlags_NoOptions|ImGuiColorEditFlags_HDR);
        EditWidgets::resetOnRightClick(material.specularColor,defaults.specularColor);
    }
    static void drawLayer(AnisotropyParameters& material,const M& defaults){
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/各向异性","各向异性").c_str(),&material.anisotropy,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/各向异性/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/各向异性/maximum/1",1));
        EditWidgets::resetOnRightClick(material.anisotropy,defaults.anisotropy);
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/各向异性旋转","各向异性旋转").c_str(),&material.anisotropyRotation,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/各向异性旋转/minimum/1",-3.141593f),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/各向异性旋转/maximum/1",3.141593f));
        EditWidgets::resetOnRightClick(material.anisotropyRotation,defaults.anisotropyRotation);
    }
    static void drawLayer(IridescenceParameters& material,const M& defaults){
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/虹彩强度","虹彩强度").c_str(),&material.iridescence,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/虹彩强度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/虹彩强度/maximum/1",1));
        EditWidgets::resetOnRightClick(material.iridescence,defaults.iridescence);
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/薄膜折射率","薄膜折射率").c_str(),&material.iridescenceIor,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/薄膜折射率/minimum/1",1),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/薄膜折射率/maximum/1",3));
        EditWidgets::resetOnRightClick(material.iridescenceIor,defaults.iridescenceIor);
        EditWidgets::DragFloat(EditorPresentation::label("presentation/MaterialEditor/text/薄膜最小厚度","薄膜最小厚度").c_str(),&material.iridescenceThicknessMin,EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/薄膜最小厚度/speed/1",1),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/薄膜最小厚度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/薄膜最小厚度/maximum/1",10000),"%.1f nm",ImGuiSliderFlags_AlwaysClamp);
        EditWidgets::resetOnRightClick(material.iridescenceThicknessMin,defaults.iridescenceThicknessMin);
        EditWidgets::DragFloat(EditorPresentation::label("presentation/MaterialEditor/text/薄膜最大厚度","薄膜最大厚度").c_str(),&material.iridescenceThicknessMax,EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/薄膜最大厚度/speed/1",1),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/薄膜最大厚度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/薄膜最大厚度/maximum/1",10000),"%.1f nm",ImGuiSliderFlags_AlwaysClamp);
        EditWidgets::resetOnRightClick(material.iridescenceThicknessMax,defaults.iridescenceThicknessMax);
    }
    static void drawLayer(GlassParameters& material,const M& defaults){
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/透射强度","透射强度").c_str(),&material.transmission,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/透射强度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/透射强度/maximum/1",1));
        EditWidgets::resetOnRightClick(material.transmission,defaults.transmission);
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/折射率","折射率").c_str(),&material.ior,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/折射率/minimum/1",1),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/折射率/maximum/1",3));
        EditWidgets::resetOnRightClick(material.ior,defaults.ior);
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/色散","色散").c_str(),&material.dispersion,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/色散/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/色散/maximum/1",10));
        EditWidgets::resetOnRightClick(material.dispersion,defaults.dispersion);
    }
    static void drawLayer(AbsorptionParameters& material,const M& defaults){
        EditWidgets::DragFloat(EditorPresentation::label("presentation/MaterialEditor/text/厚度","厚度").c_str(),&material.thickness,EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/厚度/speed/1",.01f),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/厚度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/厚度/maximum/1",10000),"%.3f",ImGuiSliderFlags_AlwaysClamp);
        EditWidgets::resetOnRightClick(material.thickness,defaults.thickness);
        EditWidgets::ColorEdit3(EditorPresentation::label("presentation/MaterialEditor/text/吸收颜色","吸收颜色").c_str(),&material.attenuationColor.x,ImGuiColorEditFlags_Float|ImGuiColorEditFlags_NoOptions);
        EditWidgets::resetOnRightClick(material.attenuationColor,defaults.attenuationColor);
        EditWidgets::DragFloat(EditorPresentation::label("presentation/MaterialEditor/text/吸收距离","吸收距离").c_str(),&material.attenuationDistance,EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/吸收距离/speed/1",.01f),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/吸收距离/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/吸收距离/maximum/1",1e9f),"%.3f",ImGuiSliderFlags_AlwaysClamp);
        EditWidgets::resetOnRightClick(material.attenuationDistance,defaults.attenuationDistance);
    }
    static void drawLayer(DiffuseTransmissionParameters& material,const M& defaults){
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/漫透射","漫透射").c_str(),&material.diffuseTransmission,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/漫透射/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/漫透射/maximum/1",1));
        EditWidgets::resetOnRightClick(material.diffuseTransmission,defaults.diffuseTransmission);
        EditWidgets::ColorEdit3(EditorPresentation::label("presentation/MaterialEditor/text/漫透射颜色","漫透射颜色").c_str(),&material.diffuseTransmissionColor.x,ImGuiColorEditFlags_Float|ImGuiColorEditFlags_NoOptions);
        EditWidgets::resetOnRightClick(material.diffuseTransmissionColor,defaults.diffuseTransmissionColor);
    }
    static void drawLayer(RetroreflectionParameters& material,const M& defaults){
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/回归反射","回归反射").c_str(),&material.retroreflection,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/回归反射/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/回归反射/maximum/1",1));
        EditWidgets::resetOnRightClick(material.retroreflection,defaults.retroreflection);
    }
    static void drawLayer(VolumeParameters& material,const M& defaults){
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/体积散射","体积散射").c_str(),&material.volumeScatter,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/体积散射/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/体积散射/maximum/1",1));
        EditWidgets::resetOnRightClick(material.volumeScatter,defaults.volumeScatter);
        EditWidgets::ColorEdit3(EditorPresentation::label("presentation/MaterialEditor/text/散射颜色","散射颜色").c_str(),&material.multiscatterColor.x,ImGuiColorEditFlags_Float|ImGuiColorEditFlags_NoOptions);
        EditWidgets::resetOnRightClick(material.multiscatterColor,defaults.multiscatterColor);
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/散射方向性","散射方向性").c_str(),&material.scatterAnisotropy,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/散射方向性/minimum/1",-.9f),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/散射方向性/maximum/1",.9f));
        EditWidgets::resetOnRightClick(material.scatterAnisotropy,defaults.scatterAnisotropy);
    }
    static void drawDiamond(DiamondParameters material,const M& defaults){
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/粗糙度","粗糙度").c_str(),&material.roughness,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/粗糙度/minimum/1",0),.12f,"%.3f",ImGuiSliderFlags_AlwaysClamp);
        EditWidgets::resetOnRightClick(material.roughness,defaults.roughness);
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/折射率","折射率").c_str(),&material.ior,1.001f,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/折射率/maximum/1",3),"%.3f",ImGuiSliderFlags_AlwaysClamp);
        EditWidgets::resetOnRightClick(material.ior,defaults.ior);
        EditWidgets::ColorEdit3(EditorPresentation::label("presentation/MaterialEditor/text/吸收颜色","吸收颜色").c_str(),&material.attenuationColor.x,ImGuiColorEditFlags_Float|ImGuiColorEditFlags_NoOptions);
        EditWidgets::resetOnRightClick(material.attenuationColor,defaults.attenuationColor);
        EditWidgets::DragFloat(EditorPresentation::label("presentation/MaterialEditor/text/吸收距离","吸收距离").c_str(),&material.attenuationDistance,EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/吸收距离/speed/1",.01f),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/吸收距离/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/吸收距离/maximum/1",1e9f),"%.3f",ImGuiSliderFlags_AlwaysClamp);
        EditWidgets::resetOnRightClick(material.attenuationDistance,defaults.attenuationDistance);
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/色散","色散").c_str(),&material.dispersion,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/色散/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/色散/maximum/1",10));
        EditWidgets::resetOnRightClick(material.dispersion,defaults.dispersion);
    }
    static void drawJelly(JellyParameters material,const M& defaults){
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/粗糙度","粗糙度").c_str(),&material.roughness,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/粗糙度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/粗糙度/maximum/1",1),"%.3f");
        EditWidgets::resetOnRightClick(material.roughness,defaults.roughness);
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/清漆强度","清漆强度").c_str(),&material.clearcoat,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/清漆强度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/清漆强度/maximum/1",1),"%.3f");
        EditWidgets::resetOnRightClick(material.clearcoat,defaults.clearcoat);
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/透射强度","透射强度").c_str(),&material.transmission,.001f,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/透射强度/maximum/1",1),"%.3f",ImGuiSliderFlags_AlwaysClamp);
        EditWidgets::resetOnRightClick(material.transmission,defaults.transmission);
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/折射率","折射率").c_str(),&material.ior,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/折射率/minimum/1",1),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/折射率/maximum/1",3));
        EditWidgets::resetOnRightClick(material.ior,defaults.ior);
        EditWidgets::DragFloat(EditorPresentation::label("presentation/MaterialEditor/text/厚度","厚度").c_str(),&material.thickness,EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/厚度/speed/1",.01f),.001f,EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/厚度/maximum/1",10000),"%.3f",ImGuiSliderFlags_AlwaysClamp);
        EditWidgets::resetOnRightClick(material.thickness,defaults.thickness);
        EditWidgets::ColorEdit3(EditorPresentation::label("presentation/MaterialEditor/text/吸收颜色","吸收颜色").c_str(),&material.attenuationColor.x,ImGuiColorEditFlags_Float|ImGuiColorEditFlags_NoOptions);
        EditWidgets::resetOnRightClick(material.attenuationColor,defaults.attenuationColor);
        EditWidgets::DragFloat(EditorPresentation::label("presentation/MaterialEditor/text/吸收距离","吸收距离").c_str(),&material.attenuationDistance,EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/吸收距离/speed/1",.01f),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/吸收距离/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/吸收距离/maximum/1",1e9f),"%.3f",ImGuiSliderFlags_AlwaysClamp);
        EditWidgets::resetOnRightClick(material.attenuationDistance,defaults.attenuationDistance);
    }
    static void drawClassic(ClassicParameters material,const M& defaults,glm::vec2 highlights){
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/高光强度","高光强度").c_str(),&material.specular,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/高光强度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/高光强度/maximum/1",1),"%.3f");
        EditWidgets::resetOnRightClick(material.specular,highlights.x);
        EditWidgets::DragFloat(EditorPresentation::label("presentation/MaterialEditor/text/高光指数","高光指数").c_str(),&material.shininess,EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/高光指数/speed/1",.5f),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/高光指数/minimum/1",1),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/高光指数/maximum/1",1024),"%.1f",ImGuiSliderFlags_AlwaysClamp);
        EditWidgets::resetOnRightClick(material.shininess,highlights.y);
        EditWidgets::DragFloat(EditorPresentation::label("presentation/MaterialEditor/text/漫反射","漫反射").c_str(),&material.diffuse,EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/漫反射/speed/1",.005f),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/漫反射/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/漫反射/maximum/1",2),"%.3f",ImGuiSliderFlags_AlwaysClamp);
        EditWidgets::resetOnRightClick(material.diffuse,defaults.diffuse);
    }
    static void drawLayer(IorParameters& material,const M& defaults){
        EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/折射率","折射率").c_str(),&material.ior,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/折射率/minimum/1",1),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/折射率/maximum/1",3));
        EditWidgets::resetOnRightClick(material.ior,defaults.ior);
    }
public:
    static void draw(MaterialShading shader,M& material,glm::vec2& surface,const M& defaults,glm::vec2 highlights){
        using Model=MaterialShading::Model;
        switch(shader.model){
        case Model::Classic:drawClassic({surface.x,surface.y,material.diffuse},defaults,highlights);break;
        case Model::Diamond:
            drawDiamond({material.roughness,material.ior,material.attenuationColor,
                         material.attenuationDistance,material.dispersion},defaults);
            break;
        case Model::Bubble:
            EditWidgets::SliderFloat("粗糙度",&material.roughness,0.f,1.f);
            EditWidgets::resetOnRightClick(material.roughness,defaults.roughness);
            drawLayer(static_cast<IridescenceParameters&>(material),defaults);
            break;
        case Model::Jelly:
            drawJelly({material.roughness,material.clearcoat,material.transmission,material.ior,
                       material.thickness,material.attenuationColor,material.attenuationDistance},defaults);
            break;
        case Model::Pbr:
            engine::surface::visitLayers(shader.effects,static_cast<SurfaceInputs&>(material),
                                 [&](auto& layer){drawLayer(layer,defaults);});
            break;
        case Model::Unlit:break;
        }
    }
};
} // namespace engine
