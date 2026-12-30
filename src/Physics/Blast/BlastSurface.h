#pragma once
#include "BlastPacket.h"
#include <glm/glm.hpp>

namespace surface {
constexpr int firstFace=1001; // Blast reserves 1000 for interior faces.
using V=glm::dvec3;
inline V pos(const BlastPoint& p){return {p.x,p.y,p.z};}
inline V unit(V v,V fallback){
    double d=glm::dot(v,v);
    return d>1e-28 && std::isfinite(d)?v/std::sqrt(d):fallback;
}
inline void frame(BlastPoint& p,V n,V tangent,double sign){
    V t=unit(tangent-n*glm::dot(n,tangent),V(0));
    p.nx=float(n.x);p.ny=float(n.y);p.nz=float(n.z);
    p.tx=float(t.x);p.ty=float(t.y);p.tz=float(t.z);
    p.tw=glm::dot(t,t)>.5?float(sign):0.f;
}
inline bool restore(BlastPoint* dst,const Nv::Blast::Triangle& tri,const ModelData& source){
    unsigned i=0;
    for(auto& v:{tri.a,tri.b,tri.c})
        dst[i++]={v.p.x,v.p.y,v.p.z,0,0,0,v.uv[0].x,v.uv[0].y,0,0,0,0,0,0,0,0,1,1,1,1};
    V e=pos(dst[1])-pos(dst[0]),f=pos(dst[2])-pos(dst[0]);
    V face=unit(glm::cross(e,f),unit({tri.a.n.x,tri.a.n.y,tri.a.n.z},V(0,1,0)));
    if(tri.materialId==1000){
        // Separate flat cut faces. Match the tangent frame to Blast's cut UVs.
        double u=dst[1].u-dst[0].u,v=dst[1].v-dst[0].v;
        double s=dst[2].u-dst[0].u,t=dst[2].v-dst[0].v;
        double sign=u*t-v*s<0?-1.:1.;
        V axis=std::abs(face.y)<.9?V(0,1,0):V(1,0,0);
        V tangent=std::abs(u*t-v*s)>1e-18?(e*t-f*v)*sign:glm::cross(axis,face);
        for(int j=0;j<3;j++)frame(dst[j],face,tangent,sign);
        return true;
    }
    if(tri.materialId<firstFace)return false;
    size_t offset=size_t(tri.materialId-firstFace)*3;
    if(offset+2>=source.vertices.size())return false;
    const auto& a=source.vertices[offset];
    const auto& b=source.vertices[offset+1];
    const auto& c=source.vertices[offset+2];
    V ab=pos(b)-pos(a),ac=pos(c)-pos(a),n=glm::cross(ab,ac);
    double area=glm::dot(n,n);
    if(!(area>0))return false;
    for(int j=0;j<3;j++){
        auto& p=dst[j];
        V d=pos(p)-pos(a);
        double y=glm::dot(glm::cross(d,ac),n)/area,z=glm::dot(glm::cross(ab,d),n)/area;
        V w=glm::clamp(V(1-y-z,y,z),0.,1.);
        w/=w.x+w.y+w.z;
        auto mix=[&](float BlastPoint::*m){return float(w.x*(a.*m)+w.y*(b.*m)+w.z*(c.*m));};
        for(auto m:{&BlastPoint::u,&BlastPoint::v,&BlastPoint::u1,&BlastPoint::v1,&BlastPoint::u2,
                    &BlastPoint::v2,&BlastPoint::r,&BlastPoint::g,&BlastPoint::b,&BlastPoint::a})p.*m=mix(m);
        V normal=unit({mix(&BlastPoint::nx),mix(&BlastPoint::ny),mix(&BlastPoint::nz)},face);
        V tangent{mix(&BlastPoint::tx),mix(&BlastPoint::ty),mix(&BlastPoint::tz)};
        float sign=mix(&BlastPoint::tw);
        frame(p,normal,tangent,sign==0?0:(sign<0?-1:1));
    }
    return true;
}
}
