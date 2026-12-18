#pragma once
#include "Rendering/SceneInstanceBatches.h"
#include <fstream>
#include <cmath>
#include <algorithm>
#include <array>
#include <span>

namespace engine {
// Unit 30 is available during opaque shading; the transparent thickness pass
// rebinds it afterwards. Never overwrite SSR (28) or the ray caustics texture.
class LocalCaustics final {
    GLuint atlas_=0;
    bool missing_=false;
    int gels_=0,gems_=0;
    glm::vec2 low_{},high_{};
    static constexpr int side=1280;
    bool bindAtlas(const std::filesystem::path& root){
        if(missing_)return false;
        if(!atlas_){
            std::ifstream file(root/"Raster"/"LocalCaustics.rgb",std::ios::binary|std::ios::ate);
            if(!file||file.tellg()!=side*side*3){
                std::cerr<<"Invalid or missing LocalCaustics.rgb\n";missing_=true;return false;
            }
            std::vector<unsigned char> data(side*side*3);
            file.seekg(0);
            if(!file.read(reinterpret_cast<char*>(data.data()),data.size()))return false;
            glGenTextures(1,&atlas_);
            glBindTexture(GL_TEXTURE_2D,atlas_);
            glTexImage2D(GL_TEXTURE_2D,0,0x8051 /* GL_RGB8 */,side,side,0,GL_RGB,GL_UNSIGNED_BYTE,data.data());
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,0x813D /* GL_TEXTURE_MAX_LEVEL */,4);
            gl::GenerateMipmap(GL_TEXTURE_2D);
        }
        gl::BindSampler(30,0);
        glBindTexture(GL_TEXTURE_2D,atlas_);
        return true;
    }
    static glm::vec2 xz(glm::vec3 v){return {v.x,v.z};}
    struct GelPose {
        Object::Id id{};
        const Mesh* mesh=nullptr;
        std::size_t part=0;
        glm::mat3 axes{1};
        glm::vec2 heading{1,0};
    };
    std::array<GelPose,4> previous_{},current_{};
    static glm::vec2 turn(glm::vec2 v){return {-v.y,v.x};}
    static glm::mat3 surfaceAxes(const SceneMeshDraw& d,std::span<const Vertex> vertices){
        glm::mat3 axes(d.matrix);
        // GenerateSoftSamples writes opposing faces in pairs. Use their
        // material coordinates, which move even when the actor pose is static.
        constexpr int side=23,face=side*side;
        if(vertices.size()==6*face){
            for(int a=0;a<3;++a){
                glm::vec3 delta(0);
                for(int y=8;y<=14;++y)for(int x=8;x<=14;++x){
                    int k=2*a*face+y*side+x;
                    delta+=vertices[k+face].position-vertices[k].position;
                }
                axes[a]=glm::mat3(d.matrix)*(delta/49.f);
            }
        }
        for(int a=0;a<3;++a)axes[a]/=std::max(glm::length(axes[a]),1e-6f);
        return axes;
    }
    glm::mat2 gelOrientation(const SceneMeshDraw& d,std::span<const Vertex> vertices){
        auto& pose=current_[gels_];
        pose={d.object?d.object->id():Object::Id{},d.mesh,d.rayPart,surfaceAxes(d,vertices),{1,0}};
        glm::mat3 reference(1);
        glm::vec2 prior(1,0);
        for(const auto& last:previous_){
            if(last.id==pose.id&&last.mesh==pose.mesh&&last.part==pose.part){
                reference=last.axes;
                prior=last.heading;
                break;
            }
        }
        // Least-squares rotation on the ground plane. The third axis carries
        // the turn when one of the other two points straight up. Never use
        // the length of a projected axis as the footprint scale.
        glm::vec2 fit(0);
        for(int a=0;a<3;++a){
            const auto from=xz(reference[a]),to=xz(pose.axes[a]);
            fit+=glm::vec2(glm::dot(from,to),glm::dot(turn(from),to));
        }
        const float len=glm::length(fit);
        pose.heading=len>1e-5f?glm::normalize(prior*fit.x+turn(prior)*fit.y):prior;
        return glm::mat2(pose.heading,turn(pose.heading));
    }
    void extend(glm::vec2 center,float extent){
        low_=glm::min(low_,center-extent);high_=glm::max(high_,center+extent);
    }
public:
    ~LocalCaustics(){if(atlas_)glDeleteTextures(1,&atlas_);}
    void begin(){
        previous_=current_;current_={};
        gels_=gems_=0;low_=glm::vec2(1e30f);high_=-low_;
    }
    // An off-screen refractor can illuminate a visible receiver. Test the
    // swept receiver box against the six clip planes, not the mesh silhouette.
    static bool receiverVisible(const glm::mat4& vp,const SceneMeshDraw& d,glm::vec3 incoming,bool gel){
        const auto [lo,hi]=d.mesh->selectionBounds(d.matrix);
        const auto half=(hi-lo)*.5f;
        const float h=std::max(half.y,.001f);
        const float r=gel?std::max(half.x,half.z):
            (d.object->meshRenderer->modelLabel=="Models/LowPolyDiamond.obj"?.5f:1.f)*
            std::max(glm::length(glm::vec3(d.matrix[0])),glm::length(glm::vec3(d.matrix[2])));
        // Enclose localFocus's rim, shear, receiver height and light displacement.
        const auto tilt=xz(incoming)/std::max(.4f,-incoming.y);
        const float reach=gel?2.11f*h:1.57f*r;
        const float start=gel?0.f:-.13f*r;
        const auto center=xz((lo+hi)*.5f)+tilt*((start+reach)*.5f);
        const auto extent=glm::abs(tilt)*((reach-start)*.5f)+(gel?3.5f:1.34f)*r;
        const float bottom=lo.y-(gel?2.f*h:1.65f*r);
        const float top=gel?lo.y+.28f*h:hi.y+.05f*r;
        const glm::vec4 mid(center.x,(bottom+top)*.5f,center.y,1);
        const glm::vec3 span(extent.x,(top-bottom)*.5f,extent.y);
        for(int axis=0;axis<3;++axis)for(float sign:{-1.f,1.f}){
            glm::vec4 plane;
            for(int col=0;col<4;++col)plane[col]=vp[col][3]+sign*vp[col][axis];
            if(glm::dot(plane,mid)+glm::dot(glm::abs(glm::vec3(plane)),span)<0)return false;
        }
        return true;
    }
    bool full()const{return gels_>=4&&gems_>=4;}
    bool acceptsJelly()const{return gels_<4;}
    bool acceptsDiamond()const{return gems_<4;}
    void diamond(Material& m,const SceneMeshDraw& d,glm::vec3 incoming){
        if(gems_>=4)return;
        bool lowPolyCut=(d.object?std::string_view(d.object->meshRenderer->modelLabel):d.meshName)=="Models/LowPolyDiamond.obj";
        const auto [lo,hi]=d.mesh->selectionBounds(d.matrix);
        const auto center=xz((lo+hi)*.5f);
        const float radius=std::max(.001f,(lowPolyCut?.5f:1.f)*std::max(glm::length(glm::vec3(d.matrix[0])),glm::length(glm::vec3(d.matrix[2]))));
        // Fold local incidence into one half of an octant using the cuts' D8 symmetry.
        auto light=glm::normalize(glm::inverse(glm::mat3(d.matrix))*incoming);
        float az=std::atan2(light.z,light.x);
        float sector=std::round(az/glm::radians(45.f))*glm::radians(45.f);
        float angle=sector+std::atan2(d.matrix[0].z,d.matrix[0].x);
        glm::vec2 axis(std::cos(angle),std::sin(angle));
        glm::vec2 across=glm::vec2(-axis.y,axis.x)*(az<sector?-1.f:1.f);
        float a=std::clamp(std::abs(az-sector)/glm::radians(11.25f),0.f,2.f);
        int col=a>1?1:0;
        float slope=glm::length(xz(light))/std::max(.2f,std::abs(light.y));
        auto i="["+std::to_string(gems_++)+"]";
        // A tilted box corner can be far below every vertex of a brilliant cut.
        // Only the actual hull support point defines the receiver gap.
        const glm::vec3 yRow(d.matrix[0].y,d.matrix[1].y,d.matrix[2].y);
        float floorY=hi.y;
        for(const auto& vertex:d.mesh->vertices())
            floorY=std::min(floorY,glm::dot(yRow,vertex.position)+d.matrix[3].y);
        m.set("cutOrigin"+i,glm::vec4(center,floorY,1/radius));
        m.set("cutAxes"+i,glm::vec4(axis,across));
        m.set("cutMix"+i,glm::vec4(float((lowPolyCut?6:0)+col),a-col,
            glm::smoothstep(.21f,.81f,slope),std::clamp(d.settings->dispersion*.5f,0.f,1.f)));
        extend(center,5.4f*radius);
    }
    void jelly(Material& m,const SceneMeshDraw& d){
        if(gels_>=4)return;
        // Track the entire deformed surface. A projected X/Z face pair can
        // collapse when the jelly rolls, even though its silhouette stays wide.
        const auto vertices=d.mesh->vertices();
        if(vertices.empty())return;
        const auto orientation=gelOrientation(d,vertices);
        // Compute the support and covariance in the rotating frame. World
        // bounds of a cube widen at 45 degrees even without deformation.
        const glm::mat3 localToWorld(
            glm::vec3(orientation[0].x,0,orientation[0].y),glm::vec3(0,1,0),
            glm::vec3(orientation[1].x,0,orientation[1].y));
        const glm::mat3 linear=glm::transpose(localToWorld)*glm::mat3(d.matrix);
        const glm::vec3 pivot=linear*vertices.front().position;
        glm::vec3 low(0),high(0),sum(0),square(0),products(0);
        for(const auto& v:vertices){
            const glm::vec3 p=linear*v.position-pivot;
            low=glm::min(low,p);high=glm::max(high,p);
            sum+=p;square+=p*p;
            products+=glm::vec3(p.x*p.z,p.x*p.y,p.z*p.y);
        }
        const float countInv=1.f/float(vertices.size());
        const auto mean=sum*countInv;
        const auto variance=glm::max(square*countInv-mean*mean,glm::vec3(0));
        const auto covariance=products*countInv-glm::vec3(mean.x*mean.z,mean.x*mean.y,mean.z*mean.y);
        const auto origin=glm::vec3(d.matrix[3])+localToWorld*pivot;
        const auto center=xz(origin)+orientation*xz((low+high)*.5f);
        const auto extent=glm::max((high-low)*.5f,glm::vec3(.001f));
        const float h=extent.y;
        // The authored rounded cube has resting sigma ~0.368 per unit side.
        // Blend the projected spread with the silhouette, without a mode switch.
        const auto bounds=xz(extent);
        const auto spread=glm::clamp(glm::sqrt(xz(variance))*(.5f/.368f),bounds*.65f,bounds*1.05f);
        const auto half=glm::mix(bounds,spread,.55f);
        const float skew=std::clamp(covariance.x/(half.x*half.y),-.65f,.65f)*.5f;
        const glm::mat2 basis(half.x,skew*half.y,skew*half.x,half.y);
        const auto inv=orientation*glm::transpose(glm::inverse(basis));
        const auto shear=glm::clamp(glm::vec2(covariance.y,covariance.z)/h,-half*.25f,half*.25f)*.45f;
        auto i="["+std::to_string(gels_++)+"]";
        m.set("gelOrigin"+i,glm::vec4(center-orientation*shear,origin.y+low.y,1/h));
        m.set("gelAxes"+i,glm::vec4(inv[0],inv[1]));
        m.set("gelTint"+i,glm::vec4(d.settings->attenuationColor*d.color,
            std::clamp(h/std::max(.001f,(half.x+half.y)*.5f),.4f,1.6f)));
        extend(center,5.f*std::max({h,half.x,half.y}));
    }
    void bind(Material& m,const std::filesystem::path& root){
        if(gems_||gels_){
            GLint unit;glGetIntegerv(0x84E0,&unit);gl::ActiveTexture(gl::Texture0+30);
            if(!bindAtlas(root))gels_=gems_=0;
            gl::ActiveTexture(unit);
            m.set("causticImage",30);
            m.set("focusBox",glm::vec4(low_,high_));
        }
        m.set("cutCount",gems_);m.set("gelCount",gels_);
    }
};
}
