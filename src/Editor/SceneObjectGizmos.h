#pragma once
#include "Scene/Scene.h"
#include "Tools/TranslationGizmo.h"
#include <glm/gtc/quaternion.hpp>
#include <array>

namespace engine {
class SceneObjectGizmos final {
public:
    static bool hasIcon(const Object& object){return !object.meshRenderer&&!object.isGroup();}
    static Object* pick(Scene& scene,glm::vec2 mouse,glm::vec2 size,float dpi) {
        if(!scene.showIcons()||!scene.toolsVisible()||!scene.camera()||size.x<=0||size.y<=0)return nullptr;
        const auto vp=scene.camera()->projection(size.x/size.y)*scene.camera()->view();
        Object* result=nullptr;float best=12*dpi,bestDepth=std::numeric_limits<float>::max();
        for(const auto& object:scene.objects())if(hasIcon(*object)&&object->camera.get()!=scene.camera()) {
            glm::vec2 screen;if(!TranslationGizmo::project(vp,object->transform().position,size,screen))continue;
            const float distance=glm::length(screen-mouse),depth=glm::length(object->transform().position-scene.camera()->position);
            if(distance<best||(result&&std::abs(distance-best)<.01f&&depth<bestDepth)){result=object.get();best=distance;bestDepth=depth;}
        }
        return result;
    }
    static void draw(Scene& scene,const Object* ghost=nullptr) {
        if(!scene.toolsVisible()||!scene.camera()||!ImGui::GetCurrentContext())return;
        const auto* viewport=ImGui::GetMainViewport();const glm::vec2 size{viewport->Size.x,viewport->Size.y};
        if(size.x<=0||size.y<=0)return;
        const float dpi=ImGui::GetStyle().FontScaleDpi;
        const auto vp=scene.camera()->projection(size.x/size.y)*scene.camera()->view();
        auto* draw=ImGui::GetBackgroundDrawList();
        draw->PushClipRect(viewport->Pos,ImVec2(viewport->Pos.x+size.x,viewport->Pos.y+size.y),true);
        for(const auto& object:scene.objects()) {
            if(object->camera){
                if(object->camera.get()==scene.camera()||!scene.showIcons())continue;
                debugCamera(*draw,vp,size,viewport->Pos,*object->camera,dpi,scene.isSelected(object->id()));
            }
            const auto transform=object->transform();
            const auto* light=object->spotLight?static_cast<const PointLight*>(object->spotLight.get()):object->pointLight.get();
            if(object->boxDebugGizmo())debugGenerator(scene,*draw,vp,size,viewport->Pos,*object,dpi);
            if(light&&light->debugGrid)debugLight(*draw,vp,size,viewport->Pos,*object,dpi);
            if(!scene.showIcons()||!hasIcon(*object))continue;
            glm::vec2 screen;if(!TranslationGizmo::project(vp,transform.position,size,screen))continue;
            if(screen.x<-16*dpi||screen.y<-16*dpi||screen.x>size.x+16*dpi||screen.y>size.y+16*dpi)continue;
            const ImVec2 center{viewport->Pos.x+screen.x,viewport->Pos.y+screen.y};
            icon(scene,*draw,*object,center,dpi,scene.isSelected(object->id()));
        }
        if(ghost&&ghost->specialBox){
            debugGenerator(scene,*draw,vp,size,viewport->Pos,*ghost,dpi);
            glm::vec2 screen;
            if(scene.showIcons()&&TranslationGizmo::project(vp,ghost->transform().position,size,screen))
                icon(scene,*draw,*ghost,{viewport->Pos.x+screen.x,viewport->Pos.y+screen.y},dpi,true);
        }
        draw->PopClipRect();
    }
private:
    static void icon(const Scene& scene,ImDrawList& draw,const Object& object,ImVec2 center,float dpi,bool selected) {
        const auto point=[&](float x,float y){return ImVec2(center.x+x*dpi,center.y+y*dpi);};
        const auto color=selected?IM_COL32(255,245,185,255):object.boxDebugGizmo()?IM_COL32(80,230,120,255):object.camera?IM_COL32(195,215,235,255):IM_COL32(245,200,85,255);
        draw.AddCircleFilled(center,12*dpi,IM_COL32(25,28,32,145),20);
        if(selected)draw.AddCircle(center,12*dpi,IM_COL32(255,235,145,230),24,1.3f*dpi);
        if(object.hasTypeDefinition())if(const auto* type=scene.typeDefinition(object);type&&type->drawIcon){type->drawIcon(draw,{center.x,center.y},dpi,selected);return;}
        const auto line=[&](float x,float y,float a,float b){draw.AddLine(point(x,y),point(a,b),color,1.7f*dpi);};
        if(object.boxDebugGizmo()) {
            for(int y=-1;y<=1;y+=2)for(int x=-1;x<=1;x+=2)draw.AddRect(point(x*5-3,y*5-3),point(x*5+3,y*5+3),color,0,0,1.5f*dpi);
        } else if(object.pointLight) {
            draw.AddCircle(point(0,-2),5*dpi,color,20,1.7f*dpi);
            line(-3,3,-3,6);line(3,3,3,6);line(-3,6,3,6);line(-2,8,2,8);
            for(int i=0;i<5;++i){const float angle=glm::radians(180.f+i*45.f);line(std::cos(angle)*8,-2+std::sin(angle)*8,std::cos(angle)*10,-2+std::sin(angle)*10);}
        } else if(object.spotLight) {
            line(-7,-7,1,-7);line(1,-7,1,-2);line(1,-2,-7,-2);line(-7,-2,-7,-7);
            line(1,-5,9,1);line(1,-3,5,7);line(9,1,5,7);line(-3,-2,-3,3);line(-6,3,0,3);
        } else if(object.light) {
            draw.AddCircle(center,4*dpi,color,20,1.7f*dpi);
            for(int i=0;i<8;++i){const float angle=glm::radians(i*45.f);line(std::cos(angle)*7,std::sin(angle)*7,std::cos(angle)*10,std::sin(angle)*10);}
        } else if(object.camera) {
            draw.AddRect(point(-9,-5),point(3,5),color,1*dpi,0,1.7f*dpi);
            line(3,-3,9,-7);line(9,-7,9,7);line(9,7,3,3);draw.AddCircle(point(-3,0),2*dpi,color,12,1.3f*dpi);
        } else {
            line(0,-8,8,0);line(8,0,0,8);line(0,8,-8,0);line(-8,0,0,-8);line(-3,0,3,0);line(0,-3,0,3);
        }
    }
    static bool segment(const glm::mat4& vp,glm::vec3 a,glm::vec3 b,glm::vec2 size,glm::vec2& start,glm::vec2& end) {
        auto first=vp*glm::vec4(a,1),last=vp*glm::vec4(b,1);
        constexpr std::array<glm::vec4,6> planes{{{1,0,0,1},{-1,0,0,1},{0,1,0,1},{0,-1,0,1},{0,0,1,1},{0,0,-1,1}}};
        for(const auto& plane:planes){const float x=glm::dot(plane,first),y=glm::dot(plane,last);if(x<0&&y<0)return false;if(x<0||y<0){const auto hit=glm::mix(first,last,x/(x-y));if(x<0)first=hit;else last=hit;}}
        if(first.w<=1e-5f||last.w<=1e-5f)return false;
        const auto screen=[&](glm::vec4 clip){const glm::vec2 ndc=glm::vec2(clip)/clip.w;return glm::vec2{(ndc.x+1)*size.x*.5f,(1-ndc.y)*size.y*.5f};};
        start=screen(first);end=screen(last);
        return std::isfinite(start.x)&&std::isfinite(start.y)&&std::isfinite(end.x)&&std::isfinite(end.y);
    }
    static void debugCamera(ImDrawList& draw,const glm::mat4& vp,glm::vec2 size,ImVec2 offset,
                            const SceneCamera& camera,float dpi,bool selected){
        const auto line=[&](glm::vec3 a,glm::vec3 b,ImU32 tint){
            glm::vec2 p,q;
            if(segment(vp,a,b,size,p,q))
                draw.AddLine({offset.x+p.x,offset.y+p.y},{offset.x+q.x,offset.y+q.y},tint,1.25f*dpi);
        };
        const float slope=std::tan(glm::radians(std::clamp(camera.fieldOfView,1.f,120.f))*.5f);
        const auto right=camera.right()*(slope*size.x/size.y),up=camera.up()*slope,forward=camera.forward();
        const auto plane=[&](float depth){
            const auto center=camera.position+forward*depth,x=right*depth,y=up*depth;
            return std::array<glm::vec3,4>{center-x-y,center+x-y,center+x+y,center-x+y};
        };
        const auto front=plane(camera.nearPlane);
        const auto frustum=[&](float depth,ImU32 tint){
            const auto back=plane(depth);
            for(int i=0;i<4;++i){
                line(front[i],front[(i+1)%4],tint);
                line(back[i],back[(i+1)%4],tint);
                line(front[i],back[i],tint);
            }
        };
        if(selected&&camera.debugGrid)
            frustum(camera.farPlane,IM_COL32(255,235,145,220));
        else
            frustum(std::min(camera.farPlane,camera.nearPlane+1.f),IM_COL32(160,210,250,170));
    }
    static void debugGenerator(const Scene& scene,ImDrawList& draw,const glm::mat4& vp,glm::vec2 size,ImVec2 offset,const Object& object,float dpi) {
        if(const auto* type=scene.typeDefinition(object);type&&type->debugSphereRadius){
            const float radius=type->debugSphereRadius(object);
            if(type->debugEmissionDirection){
                const auto start=object.transform().position;
                const auto tip=start+type->debugEmissionDirection(object)*(radius*1.45f);
                glm::vec2 a,b;
                if(segment(vp,start,tip,size,a,b)&&glm::length(b-a)>2.f*dpi){
                    const auto dir=glm::normalize(b-a);
                    const auto side=glm::vec2(-dir.y,dir.x);
                    const auto len=std::min(11.f*dpi,glm::length(b-a)*.4f);
                    const auto base=b-dir*len;
                    const auto screen=[&](glm::vec2 p){return ImVec2(offset.x+p.x,offset.y+p.y);};
                    constexpr auto color=IM_COL32(75,235,255,255);
                    draw.AddLine(screen(a),screen(base),color,2.f*dpi);
                    draw.AddTriangleFilled(screen(b),screen(base+side*len*.45f),screen(base-side*len*.45f),color);
                }
            }
            const auto origin=object.transform().position;
            for(int axis=0;axis<3;++axis){
                auto point=[&](int i){
                    glm::vec3 v=origin;
                    const float angle=glm::radians(i*7.5f);
                    v[axis]+=radius*std::cos(angle);
                    v[(axis+1)%3]+=radius*std::sin(angle);
                    return glm::vec4(v,1);
                };
                for(int i=0;i<48;++i){
                    glm::vec2 a,b;
                    if(segment(vp,point(i),point(i+1),size,a,b))
                        draw.AddLine({offset.x+a.x,offset.y+a.y},{offset.x+b.x,offset.y+b.y},IM_COL32(255,151,86,200),1.25f*dpi);
                }
            }
            return;
        }
        const ImU32 tint=object.particleGenerator=="particles.fluid"?IM_COL32(48,195,255,230):
            object.particleGenerator=="particles.solid"?IM_COL32(255,180,63,230):IM_COL32(65,225,105,230);
        const auto matrix=object.matrix();std::array<glm::vec3,8> corners;
        for(int i=0;i<8;++i)corners[i]=glm::vec3(matrix*glm::vec4((i&1)?.5f:-.5f,(i&2)?.5f:-.5f,(i&4)?.5f:-.5f,1));
        for(int i=0;i<8;++i)for(int axis=0;axis<3;++axis)if(!(i&(1<<axis))){glm::vec2 a,b;if(segment(vp,corners[i],corners[i|(1<<axis)],size,a,b))draw.AddLine({offset.x+a.x,offset.y+a.y},{offset.x+b.x,offset.y+b.y},tint,1.5f*dpi);}
    }
    static void debugLight(ImDrawList& draw,const glm::mat4& vp,glm::vec2 size,ImVec2 offset,const Object& object,float dpi) {
        const auto transform=object.transform();const auto origin=transform.position;
        const auto& light=object.spotLight?static_cast<const PointLight&>(*object.spotLight):*object.pointLight;
        if(light.unlimitedRange||light.range<=0)return;
        const ImU32 color=IM_COL32(245,205,90,210),innerColor=IM_COL32(245,205,90,110);
        const auto screen=[&](glm::vec2 p){return ImVec2(offset.x+p.x,offset.y+p.y);};
        const auto line=[&](glm::vec3 a,glm::vec3 b,ImU32 tint){glm::vec2 start,end;if(segment(vp,a,b,size,start,end))draw.AddLine(screen(start),screen(end),tint,1.2f*dpi);};
        const auto ring=[&](glm::vec3 center,glm::vec3 x,glm::vec3 y,float radius,ImU32 tint){for(int i=0;i<48;++i){const float a=glm::radians(i*7.5f),b=glm::radians((i+1)*7.5f);line(center+radius*(std::cos(a)*x+std::sin(a)*y),center+radius*(std::cos(b)*x+std::sin(b)*y),tint);}};
        if(object.pointLight) {
            if(light.range>0){ring(origin,{1,0,0},{0,1,0},light.range,color);ring(origin,{1,0,0},{0,0,1},light.range,color);ring(origin,{0,1,0},{0,0,1},light.range,color);}
        } else {
            const auto rotation=glm::quat(glm::radians(transform.rotationDegrees));
            const auto forward=rotation*glm::vec3(0,0,-1),x=rotation*glm::vec3(1,0,0),y=rotation*glm::vec3(0,1,0);
            const auto cone=[&](float degrees,ImU32 tint){const float angle=glm::radians(degrees),distance=light.range*std::cos(angle),radius=light.range*std::sin(angle);const auto center=origin+forward*distance;ring(center,x,y,radius,tint);for(int i=0;i<4;++i){const float a=glm::radians(i*90.f);line(origin,center+radius*(std::cos(a)*x+std::sin(a)*y),tint);}};
            cone(object.spotLight->outerDegrees,color);if(object.spotLight->innerDegrees>0)cone(object.spotLight->innerDegrees,innerColor);
            for(int side=0;side<4;++side){const float direction=glm::radians(side*90.f);const auto radial=std::cos(direction)*x+std::sin(direction)*y;for(int i=0;i<12;++i){const float a=glm::radians(object.spotLight->outerDegrees*i/12.f),b=glm::radians(object.spotLight->outerDegrees*(i+1)/12.f);line(origin+light.range*(std::cos(a)*forward+std::sin(a)*radial),origin+light.range*(std::cos(b)*forward+std::sin(b)*radial),color);}}
        }
    }
};
}
