#pragma once
#include "Tools/TranslationGizmo.h"
#include <glm/gtc/quaternion.hpp>
namespace engine {
class RotationScaleGizmo final {
public:
    struct Layout {TranslationGizmo::Layout axes;std::array<std::array<glm::vec2,65>,3> rings{};std::array<std::array<bool,65>,3> visible{};};
    static Layout layout(const Camera& camera,glm::vec3 pivot,glm::vec2 size,float dpi,glm::mat3 basis) {
        Layout s;s.axes=TranslationGizmo::layout(camera,pivot,size,dpi,basis);if(!s.axes.visible)return s;
        auto vp=camera.projection(size.x/size.y)*camera.view();
        for(int a=0;a<3;++a)for(int i=0;i<=64;++i){float t=float(i)*6.2831853f/64;
            s.visible[a][i]=TranslationGizmo::project(vp,pivot+s.axes.length*(basis[(a+1)%3]*std::cos(t)+basis[(a+2)%3]*std::sin(t)),size,s.rings[a][i]);}
        return s;
    }
    bool active()const{return active_>=0;} glm::mat3 basis()const{return basis_;}void reset(){active_=hover_=-1;}void clearHover(){hover_=-1;}
    int hover(const Layout& s,glm::vec2 mouse,float dpi,bool rotate) {
        hover_=-1;if(!s.axes.visible)return -1;
        if(!rotate&&glm::length(mouse-s.axes.center)<9*dpi)return hover_=3;
        float best=8*dpi;
        for(int a=0;a<3;++a) {
            if(rotate)for(int i=0;i<64;++i)if(s.visible[a][i]&&s.visible[a][i+1]){float d=distance(mouse,s.rings[a][i],s.rings[a][i+1]);if(d<best){best=d;hover_=a;}}
            if(!rotate&&s.axes.axisVisible[a]){float d=distance(mouse,s.axes.center+(s.axes.tips[a]-s.axes.center)*.15f,s.axes.tips[a]);if(d<best){best=d;hover_=a;}}
        }
        return hover_;
    }
    bool begin(int handle,const Layout& s,glm::mat3 basis,glm::vec2 mouse,glm::vec3 eye,glm::vec3 ray,bool rotate) {
        if(handle<0)return false;basis_=basis;pivot_=s.axes.origin;mouse_=mouse;rotate_=rotate;angle_=0;axis_=handle;
        if(rotate){if(!vector(eye,ray,basis[handle],previous_))return false;}
        else {direction_=handle==3?glm::normalize(glm::vec2(1,-1)):glm::normalize(s.axes.tips[handle]-s.axes.center);}
        active_=handle;return true;
    }
    bool update(glm::vec2 mouse,glm::vec3 eye,glm::vec3 ray,glm::quat& rotation,glm::vec3& factor,bool uniform,float dpi) {
        if(!active())return false;rotation=glm::quat(1,0,0,0);factor=glm::vec3(1);
        if(rotate_) {glm::vec3 v;if(!vector(eye,ray,basis_[axis_],v))return false;angle_+=std::atan2(glm::dot(basis_[axis_],glm::cross(previous_,v)),glm::dot(previous_,v));previous_=v;rotation=glm::angleAxis(angle_,basis_[axis_]);}
        else {float f=std::exp(std::clamp(glm::dot(mouse-mouse_,direction_)/(100*dpi),-4.f,4.f));if(uniform||axis_==3)factor=glm::vec3(f);else factor[axis_]=f;}
        return true;
    }
    void draw(const Layout& s,ImVec2 offset,float dpi,bool rotate)const {
        if(!s.axes.visible)return;auto* d=ImGui::GetBackgroundDrawList();const auto p=[&](glm::vec2 v){return ImVec2(v.x+offset.x,v.y+offset.y);};
        const ImU32 colors[]={IM_COL32(235,70,75,255),IM_COL32(115,205,65,255),IM_COL32(70,150,245,255)};int hot=active()?active_:hover_;
        for(int a=0;a<3;++a){auto color=hot==a?IM_COL32(255,220,80,255):colors[a];
            if(rotate){for(int i=0;i<64;++i)if(s.visible[a][i]&&s.visible[a][i+1])d->AddLine(p(s.rings[a][i]),p(s.rings[a][i+1]),color,2*dpi);}
            else if(s.axes.axisVisible[a]){d->AddLine(p(s.axes.center),p(s.axes.tips[a]),color,2*dpi);auto t=p(s.axes.tips[a]);d->AddRectFilled(ImVec2(t.x-5*dpi,t.y-5*dpi),ImVec2(t.x+5*dpi,t.y+5*dpi),color);}}
        if(!rotate){auto c=p(s.axes.center);d->AddRectFilled(ImVec2(c.x-5*dpi,c.y-5*dpi),ImVec2(c.x+5*dpi,c.y+5*dpi),hot==3?IM_COL32(255,220,80,255):IM_COL32(235,235,235,255));}
    }
private:
    int active_=-1,hover_=-1,axis_=0;bool rotate_=false;float angle_=0;glm::mat3 basis_{1};glm::vec3 pivot_{0},previous_{0};glm::vec2 mouse_{0},direction_{1,0};
    static float distance(glm::vec2 p,glm::vec2 a,glm::vec2 b){auto v=b-a;float l=glm::dot(v,v);return glm::length(p-a-v*(l>1e-8f?std::clamp(glm::dot(p-a,v)/l,0.f,1.f):0.f));}
    bool vector(glm::vec3 eye,glm::vec3 ray,glm::vec3 normal,glm::vec3& result)const {float divisor=glm::dot(ray,normal);if(std::abs(divisor)<1e-5f)return false;float t=glm::dot(pivot_-eye,normal)/divisor;if(t<0)return false;auto v=eye+t*ray-pivot_;if(glm::dot(v,v)<1e-10f)return false;result=glm::normalize(v);return true;}
};
}
