#pragma once
#include "Scene/SpecialObjectProviders.h"
#include "Editor/BatchGenerator.h"
#include "Editor/EditorHistory.h"
#include "Imgui/EditWidgets.h"
#include <vector>
#include <random>

namespace museum {
inline constexpr const char* DiamondGeneratorType="museum.diamond-generator";
using namespace engine;
namespace detail {
struct GeneratorRuntime final:SpecialObjectRuntime {std::string error;};
inline std::vector<const Prefab*> sources(const Object& object){
    const auto* large=Prefab::find("大钻石");if(!large)throw std::runtime_error("大钻石预制件不存在");
    std::vector<const Prefab*> result{large};
    if(object.specialData.value("mixSizes",false)){const auto* smallPrefab=Prefab::find("小钻石");if(!smallPrefab)throw std::runtime_error("小钻石预制件不存在");result.push_back(smallPrefab);}
    return result;
}
inline int requested(const Object& object){
    if(!object.specialData.is_object()||!object.specialData.contains("count")||!object.specialData.at("count").is_number_integer())throw std::runtime_error("钻石生成数量无效");
    const auto count=object.specialData.at("count").get<std::int64_t>();if(count<0||count>std::numeric_limits<int>::max())throw std::runtime_error("钻石生成数量超出范围");return int(count);
}
inline int capacity(const Object& object){const auto prefabs=sources(object);return BatchGenerator::layout(prefabs,object.transform().scale,requested(object)).capacity;}
inline void parameters(Scene& scene,Object& object){
    if(!ImGui::CollapsingHeader("生成器参数",ImGuiTreeNodeFlags_DefaultOpen))return;
    auto runtime=std::dynamic_pointer_cast<GeneratorRuntime>(object.specialRuntime);if(!runtime){runtime=std::make_shared<GeneratorRuntime>();object.specialRuntime=runtime;}
    int maximum=0;try{maximum=capacity(object);}catch(const std::exception& e){runtime->error=e.what();}
    int count=std::clamp(requested(object),maximum?1:0,maximum);
    if(object.specialData.at("count")!=count){EditorHistory::touch(&object);object.specialData["count"]=count;}
    ImGui::BeginDisabled(!maximum);
    if(ImGui::Button("生成"))try{scene.specialObjectAction(object,"generate");runtime->error.clear();}catch(const std::exception& e){runtime->error=e.what();}
    EditWidgets::DragInt("生成钻石数量",&count,.1f,maximum?1:0,maximum,"%d",ImGuiSliderFlags_AlwaysClamp);
    ImGui::EndDisabled();
    bool mixSizes=object.specialData.value("mixSizes",false);
    if(EditWidgets::Checkbox("大小钻石混合",&mixSizes)){EditorHistory::touch(&object);object.specialData["mixSizes"]=mixSizes;}
    count=std::clamp(count,maximum?1:0,maximum);if(object.specialData.at("count")!=count){EditorHistory::touch(&object);object.specialData["count"]=count;}
    if(!runtime->error.empty())ImGui::TextWrapped("%s",runtime->error.c_str());
}
inline void registerObjectTypes(Scene& scene){
    auto random=std::make_shared<std::mt19937>(std::random_device{}());
    SpecialObjectType type;type.id=DiamondGeneratorType;type.name="钻石生成器";type.scaleLabel="生成尺寸";
    type.create=[](Scene&,glm::vec3 position){auto object=std::make_unique<Object>("钻石生成器");object->specialData={{"count",32},{"mixSizes",false}};object->specialBox=true;object->specialRuntime=std::make_shared<GeneratorRuntime>();Transform transform;transform.position=position;transform.scale={8.7f,2.9f,8.2f};object->setTransform(transform);return object;};
    type.restore=[](Scene&,Object& object){requested(object);object.specialRuntime=std::make_shared<GeneratorRuntime>();};
    type.drawParameters=parameters;
    type.drawIcon=[](ImDrawList& draw,glm::vec2 center,float dpi,bool selected){
        const ImU32 color=selected?IM_COL32(255,245,185,255):IM_COL32(125,225,255,255);
        const auto point=[&](float x,float y){return ImVec2(center.x+x*dpi,center.y+y*dpi);};
        const auto line=[&](float x,float y,float a,float b){draw.AddLine(point(x,y),point(a,b),color,1.5f*dpi);};
        line(-5,-6,5,-6);line(5,-6,9,-1);line(9,-1,0,8);line(0,8,-9,-1);line(-9,-1,-5,-6);
        line(-9,-1,9,-1);line(-5,-6,-3,-1);line(5,-6,3,-1);line(-3,-1,0,8);line(3,-1,0,8);
    };
    type.actions["generate"]=[random](Scene& target,Object& generator,const nlohmann::json&)->nlohmann::json {
        const auto prefabs=sources(generator);std::uniform_real_distribution<float> hue(0.f,1.f),distance(7.f,15.f);std::bernoulli_distribution white(.125);
        return BatchGenerator::generatePrefabs(target,generator.transform(),requested(generator),prefabs,[&](Object& object,int){
            auto& material=object.meshRenderer->material;material.attenuationColor=glm::vec3(1.f);
            if(!white(*random))ImGui::ColorConvertHSVtoRGB(hue(*random),1.f,1.f,material.attenuationColor.r,material.attenuationColor.g,material.attenuationColor.b);
            material.attenuationDistance=distance(*random);
            for(auto& slot:object.meshRenderer->materialSlots){slot.material.attenuationColor=material.attenuationColor;slot.material.attenuationDistance=material.attenuationDistance;}
        });
    };
    scene.registerSpecialObjectType(std::move(type));
}
inline const bool registered=engine::SpecialObjectProviders::add(std::filesystem::u8path(__FILE__),[](engine::Scene& scene,const std::filesystem::path&){registerObjectTypes(scene);});
}
}
