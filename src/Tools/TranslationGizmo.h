#pragma once
#include "Tools/Camera.h"
#include <imgui.h>
#include <array>
#include <limits>

namespace engine {
// World/local translation handles. Screen-space size stays constant with camera distance.
class TranslationGizmo final {
public:
    enum Handle { None=-1,X,Y,Z,YZ,XZ,XY };
    struct Layout {
        glm::vec3 origin{0};
        float length=0;
        glm::vec2 center{0};
        std::array<glm::vec2,3> tips{};
        std::array<bool,3> axisVisible{};
        std::array<std::array<glm::vec2,4>,3> planes{};
        std::array<bool,3> planeVisible{};
        bool visible=false;
    };
    bool active() const noexcept { return active_!=None; }
    const glm::mat3& basis() const noexcept { return basis_; }
    glm::vec3 original() const noexcept { return original_; }
    void reset() noexcept { active_=hover_=None; }
    void clearHover() noexcept { hover_=None; }
    static glm::vec3 axis(int i) { glm::vec3 v{0}; v[i]=1; return v; }
    static bool project(const glm::mat4& vp,glm::vec3 point,glm::vec2 size,glm::vec2& result) {
        const auto clip=vp*glm::vec4(point,1);
        if(clip.w<=1e-5f || clip.z < -clip.w || clip.z>clip.w) return false;
        const glm::vec2 ndc=glm::vec2(clip)/clip.w;
        result={(ndc.x+1)*size.x*.5f,(1-ndc.y)*size.y*.5f};
        return std::isfinite(result.x)&&std::isfinite(result.y);
    }
    static Layout layout(const Camera& camera,glm::vec3 origin,glm::vec2 size,float dpi,const glm::mat3& basis=glm::mat3{1}) {
        Layout result; result.origin=origin;
        if(size.x<=0||size.y<=0) return result;
        const auto vp=camera.projection(size.x/size.y)*camera.view();
        const float depth=glm::dot(origin-camera.position,camera.forward());
        if(depth<=camera.nearPlane || !project(vp,origin,size,result.center)) return result;
        result.length=2*depth*std::tan(glm::radians(std::clamp(camera.fieldOfView,1.0f,120.0f))*.5f)*(90*dpi)/size.y;
        if(!std::isfinite(result.length)||result.length<=0) return result;
        result.visible=true;
        for(int i=0;i<3;++i) {
            result.axisVisible[i]=project(vp,origin+basis[i]*result.length,size,result.tips[i]) && glm::length(result.tips[i]-result.center)>14*dpi;
            const int a=(i+1)%3,b=(i+2)%3;
            const std::array<glm::vec2,4> corners{{{.22f,.22f},{.40f,.22f},{.40f,.40f},{.22f,.40f}}};
            result.planeVisible[i]=true;
            for(int j=0;j<4;++j)
                result.planeVisible[i]&=project(vp,origin+result.length*(basis[a]*corners[j].x+basis[b]*corners[j].y),size,result.planes[i][j]);
            // Edge-on planes have no useful selectable area.
            result.planeVisible[i]&=std::abs(cross(result.planes[i][1]-result.planes[i][0],result.planes[i][3]-result.planes[i][0]))>16*dpi*dpi;
        }
        return result;
    }
    Handle hover(const Layout& shape,glm::vec2 mouse,float dpi) {
        hover_=None;
        if(!shape.visible) return hover_;
        // Plane squares take precedence over nearby axis lines.
        for(int i=0;i<3;++i) if(shape.planeVisible[i] && inside(shape.planes[i],mouse))
            return hover_=static_cast<Handle>(YZ+i);
        float best=8*dpi;
        for(int i=0;i<3;++i) if(shape.axisVisible[i]) {
            const auto from=shape.center+(shape.tips[i]-shape.center)*.12f;
            const float distance=segmentDistance(mouse,from,shape.tips[i]);
            if(distance<best) { best=distance; hover_=static_cast<Handle>(i); }
        }
        return hover_;
    }
    bool begin(Handle handle,glm::vec3 position,glm::vec3 rayOrigin,glm::vec3 ray,const glm::mat3& basis=glm::mat3{1}) {
        if(handle==None) return false;
        original_=position;
        basis_=basis;
        if(handle<=Z) {
            const auto a=basis_[handle];
            normal_=ray-a*glm::dot(ray,a);
            if(glm::dot(normal_,normal_)<1e-6f) return false;
            normal_=glm::normalize(normal_);
        } else normal_=basis_[handle-YZ];
        if(!intersection(rayOrigin,ray,original_,normal_,grab_)) return false;
        active_=handle; return true;
    }
    bool move(glm::vec3 rayOrigin,glm::vec3 ray,glm::vec3& position) const {
        if(!active()) return false;
        glm::vec3 hit;
        if(!intersection(rayOrigin,ray,original_,normal_,hit)) return false;
        const auto delta=hit-grab_;
        if(active_<=Z) { const auto a=basis_[active_]; position=original_+a*glm::dot(delta,a); }
        else { const auto n=basis_[active_-YZ]; position=original_+delta-n*glm::dot(delta,n); }
        return std::isfinite(position.x)&&std::isfinite(position.y)&&std::isfinite(position.z);
    }
    void draw(const Layout& shape,ImVec2 offset,float dpi) const {
        if(!shape.visible) return;
        auto* draw=ImGui::GetBackgroundDrawList();
        const auto screen=[offset](glm::vec2 p){ return ImVec2(p.x+offset.x,p.y+offset.y); };
        constexpr ImU32 colors[]={IM_COL32(235,70,75,255),IM_COL32(115,205,65,255),IM_COL32(70,150,245,255)};
        const auto hot=active()?active_:hover_;
        for(int i=0;i<3;++i) if(shape.planeVisible[i]) {
            ImVec2 points[4]; for(int j=0;j<4;++j) points[j]=screen(shape.planes[i][j]);
            if(cross(shape.planes[i][1]-shape.planes[i][0],shape.planes[i][3]-shape.planes[i][0])<0)
                std::swap(points[1],points[3]);
            const bool selected=hot==YZ+i;
            const ImU32 color=selected?IM_COL32(255,220,80,255):colors[i];
            draw->AddConvexPolyFilled(points,4,(color&0x00ffffffu)|(selected?0xc0000000u:0x70000000u));
            draw->AddPolyline(points,4,color,ImDrawFlags_Closed,1.5f*dpi);
        }
        for(int i=0;i<3;++i) if(shape.axisVisible[i]) {
            const auto tip=shape.tips[i];
            const auto direction=glm::normalize(tip-shape.center);
            const glm::vec2 side{-direction.y,direction.x};
            const auto base=tip-direction*11.0f*dpi;
            const ImU32 color=hot==i?IM_COL32(255,220,80,255):colors[i];
            draw->AddLine(screen(shape.center),screen(base),color,2.5f*dpi);
            draw->AddTriangleFilled(screen(tip),screen(base+side*4.5f*dpi),screen(base-side*4.5f*dpi),color);
        }
        draw->AddCircle(screen(shape.center),4*dpi,IM_COL32(235,235,235,230),16,1.5f*dpi);
    }
private:
    glm::mat3 basis_{1};
    Handle active_=None,hover_=None;
    glm::vec3 original_{0},normal_{0},grab_{0};
    static float cross(glm::vec2 a,glm::vec2 b) { return a.x*b.y-a.y*b.x; }
    static bool inside(const std::array<glm::vec2,4>& polygon,glm::vec2 p) {
        bool positive=false,negative=false;
        for(int i=0;i<4;++i) { const float c=cross(polygon[(i+1)%4]-polygon[i],p-polygon[i]); positive|=c>0; negative|=c<0; }
        return !(positive&&negative);
    }
    static float segmentDistance(glm::vec2 p,glm::vec2 a,glm::vec2 b) {
        const auto ab=b-a;
        const float t=std::clamp(glm::dot(p-a,ab)/glm::dot(ab,ab),0.0f,1.0f);
        return glm::length(p-(a+ab*t));
    }
    static bool intersection(glm::vec3 origin,glm::vec3 ray,glm::vec3 point,glm::vec3 normal,glm::vec3& hit) {
        const float divisor=glm::dot(ray,normal);
        if(std::abs(divisor)<1e-5f) return false;
        const float distance=glm::dot(point-origin,normal)/divisor;
        if(distance<0 || !std::isfinite(distance)) return false;
        hit=origin+ray*distance; return true;
    }
};
} // namespace engine
