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
    const char* name=object.specialData.value("smallDiamond",false)?"小钻石":"大钻石";
    const auto* prefab=Prefab::find(name);
    if(!prefab)throw std::runtime_error(std::string(name)+"预制件不存在");
    return {prefab};
}
inline void randomizeDiamond(Object& object,std::mt19937& rng){
    const auto sample=[&](float lo,float hi){return std::uniform_real_distribution<float>(lo,hi)(rng);};
    // Vary absorption instead of multiplying the surface tint. Keep bright highlights
    // and stay inside the Diamond shader's transmission and roughness limits.
    glm::vec3 absorption(1.f);
    if(!std::bernoulli_distribution(.125)(rng)){
        const float hue=sample(0.f,1.f),saturation=sample(.60f,.98f);
        ImGui::ColorConvertHSVtoRGB(hue,saturation,1.f,absorption.r,absorption.g,absorption.b);
    }
    const float distance=sample(3.f,9.f),roughness=sample(.022f,.065f);
    const float ior=sample(1.46f,1.62f),dispersion=sample(1.55f,2.25f),thickness=sample(.58f,.82f);
    const auto apply=[&](MaterialSettings& m){
        m.attenuationColor=absorption;
        m.attenuationDistance=distance;
        m.roughness=roughness;
        m.ior=ior;
        m.dispersion=dispersion;
        m.thickness=thickness;
    };
    apply(object.meshRenderer->material);
    for(auto& slot:object.meshRenderer->materialSlots)apply(slot.material);
}
inline int requested(const Object& object){
    if(!object.specialData.is_object()||!object.specialData.contains("count")||!object.specialData.at("count").is_number_integer())throw std::runtime_error("钻石生成数量无效");
    const auto count=object.specialData.at("count").get<std::int64_t>();if(count<0||count>std::numeric_limits<int>::max())throw std::runtime_error("钻石生成数量超出范围");return int(count);
}
inline int capacity(const Object& object){const auto prefabs=sources(object);return BatchGenerator::layout(prefabs,object.transform().scale,requested(object)).capacity;}
inline void parameters(Scene& scene,Object& object){
    auto runtime=std::dynamic_pointer_cast<GeneratorRuntime>(object.specialRuntime);if(!runtime){runtime=std::make_shared<GeneratorRuntime>();object.specialRuntime=runtime;}
    const auto getCapacity=[&](){
        try{return capacity(object);}catch(const std::exception& e){runtime->error=e.what();return 0;}
    };
    int maximum=getCapacity();
    int count=std::clamp(requested(object),maximum?1:0,maximum);
    if(object.specialData.at("count")!=count){EditorHistory::touch(&object);object.specialData["count"]=count;}
    ImGui::BeginDisabled(!maximum);
    if(ImGui::Button("生成"))try{scene.specialObjectAction(object,"generate");runtime->error.clear();}catch(const std::exception& e){runtime->error=e.what();}
    ImGui::EndDisabled();
    int size=object.specialData.value("smallDiamond",false)?1:0;
    if(EditWidgets::parameter(size,0,EditWidgets::Combo("钻石类型",&size,"大钻石\0小钻石\0"))){
        EditorHistory::touch(&object);
        object.specialData["smallDiamond"]=size==1;
        runtime->error.clear();
        maximum=getCapacity();
        count=std::clamp(count,maximum?1:0,maximum);
    }
    ImGui::BeginDisabled(!maximum);
    EditWidgets::parameter(count,std::min(32,maximum),EditWidgets::DragInt("生成钻石数量",&count,.1f,maximum?1:0,maximum,"%d",ImGuiSliderFlags_AlwaysClamp));
    ImGui::EndDisabled();
    bool randomize=object.specialData.value("randomizeMaterial",false);
    if(EditWidgets::parameter(randomize,false,EditWidgets::Checkbox("随机化实例材质参数",&randomize))){
        EditorHistory::touch(&object);
        object.specialData["randomizeMaterial"]=randomize;
    }
    count=std::clamp(count,maximum?1:0,maximum);if(object.specialData.at("count")!=count){EditorHistory::touch(&object);object.specialData["count"]=count;}
    if(!runtime->error.empty())ImGui::TextWrapped("%s",runtime->error.c_str());
}
inline void registerObjectTypes(Scene& scene){
    auto random=std::make_shared<std::mt19937>(std::random_device{}());
    SpecialObjectType type;type.id=DiamondGeneratorType;type.name="钻石生成器";type.scaleLabel="生成尺寸";
    type.defaultScale={8.7f,2.9f,8.2f};
    type.create=[scale=type.defaultScale](Scene&,glm::vec3 position){auto object=std::make_unique<Object>("钻石生成器");object->specialData={{"count",32},{"smallDiamond",false},{"randomizeMaterial",false}};object->specialBox=true;object->specialRuntime=std::make_shared<GeneratorRuntime>();Transform transform;transform.position=position;transform.scale=scale;object->setTransform(transform);return object;};
    type.restore=[](Scene&,Object& object){requested(object);
        object.specialData.erase("mixSizes");
        if(!object.specialData.contains("smallDiamond"))object.specialData["smallDiamond"]=false;
        if(!object.specialData.contains("randomizeMaterial"))object.specialData["randomizeMaterial"]=false;
        object.specialRuntime=std::make_shared<GeneratorRuntime>();};
    type.parameterSections.push_back({"生成器参数",parameters});
    type.drawIcon=[](ImDrawList& draw,glm::vec2 center,float dpi,bool selected){
        const ImU32 color=selected?IM_COL32(255,245,185,255):IM_COL32(125,225,255,255);
        const auto point=[&](float x,float y){return ImVec2(center.x+x*dpi,center.y+y*dpi);};
        const auto line=[&](float x,float y,float a,float b){draw.AddLine(point(x,y),point(a,b),color,1.5f*dpi);};
        line(-5,-6,5,-6);line(5,-6,9,-1);line(9,-1,0,8);line(0,8,-9,-1);line(-9,-1,-5,-6);
        line(-9,-1,9,-1);line(-5,-6,-3,-1);line(5,-6,3,-1);line(-3,-1,0,8);line(3,-1,0,8);
    };
    const auto generate=[](Scene& target,Object& generator,std::mt19937& rng){
        const auto prefabs=sources(generator);
        const bool randomize=generator.specialData.value("randomizeMaterial",false);
        return BatchGenerator::generatePrefabs(target,generator.transform(),requested(generator),prefabs,[&](Object& object,int){
            if(randomize)randomizeDiamond(object,rng);
        });
    };
    type.actions["generate"]=[random,generate](Scene& target,Object& generator,const nlohmann::json&){
        return generate(target,generator,*random);
    };
    type.actions["preview_generate"]=[generate](Scene& target,Object& generator,const nlohmann::json& args){
        std::mt19937 rng(args.at("seed").get<unsigned>());
        return generate(target,generator,rng);
    };
    scene.registerSpecialObjectType(std::move(type));
}
inline const bool registered=engine::SpecialObjectProviders::add(std::filesystem::u8path(__FILE__),[](engine::Scene& scene,const std::filesystem::path&){registerObjectTypes(scene);});
}
}
