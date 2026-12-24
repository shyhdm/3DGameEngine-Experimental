#pragma once
#include "Imgui/Properties/PropertyWidgets.h"
#include "Scene/PrefabAssembly.h"

namespace engine {
// Joint controls are shared by rigid, soft and mixed assemblies.
class HingeProperties final : private PropertyWidgets {
public:
    static void draw(SoftBody& body) {
        if(auto limits=body.AssemblyHingeLimits())
            drawLimits(limits->first,limits->second,HingeJointDesc{},[&](float low,float high){body.SetAssemblyHingeLimits(low,high);});
    }
    static void draw(PrefabAssembly::Part& part) {
        if(part.softCache) {
            if(auto limits=part.softCache->AssemblyHingeLimits()) {
                drawLimits(limits->first,limits->second,part.restHinge.value_or(HingeJointDesc{}),[&](float low,float high){
                    part.softCache->SetAssemblyHingeLimits(low,high);
                    if(part.hinge){part.hinge->lowerDegrees=low;part.hinge->upperDegrees=high;}
                });
                return;
            }
        }
        if(!part.hinge)return;
        const auto low=part.joint?part.joint->lowerDegrees():part.hinge->lowerDegrees;
        const auto high=part.joint?part.joint->upperDegrees():part.hinge->upperDegrees;
        drawLimits(low,high,part.restHinge.value_or(HingeJointDesc{}),[&](float lower,float upper){
            part.hinge->lowerDegrees=lower;part.hinge->upperDegrees=upper;
            if(part.joint)part.joint->setLimits(lower,upper);
        });
    }
private:
    template<class Apply> static void drawLimits(float low,float high,const HingeJointDesc& defaults,Apply&& apply) {
        ImGui::PushID("HingeParameters");
        bool changed=editFloat("最小角度（度）",low,defaults.lowerDegrees,-179.f,high-.01f,.1f);
        changed|=editFloat("最大角度（度）",high,defaults.upperDegrees,low+.01f,179.f,.1f);
        if(changed)apply(low,high);
        ImGui::PopID();
    }
};
} // namespace engine
