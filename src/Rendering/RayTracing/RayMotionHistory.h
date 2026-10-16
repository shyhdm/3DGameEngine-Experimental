#pragma once
#include "Rendering/SceneInstanceBatches.h"
#include "Rendering/RayTracing/RayTransform.h"
#include <map>
#include <tuple>

namespace engine {
// Previous successful ray-input submission, rather than the previous UI frame.
// Five texels per visible surface: current-world -> previous-world plus validity
// and the previous guide ID. IDs are compact per frame and never guessed by position.
class RayMotionHistory final {
public:
    ~RayMotionHistory(){if(texture_)glDeleteTextures(1,&texture_);}
    void clear(){previous_.clear();next_.clear();stable_.clear();nextStable_=1;surfaceCount_=1;}
    void prepare(std::span<SceneMeshDraw> draws) {
        next_.clear();data_.assign(5,glm::vec4(0));
        struct Palette {int id;glm::mat4 model;std::vector<glm::mat4> joints;};std::vector<Palette> palettes;
        for(auto& draw:draws) {
            const auto key=std::tuple{draw.object->id(),draw.mesh->geometryRevision(),draw.rayPart};
            const int id=static_cast<int>(data_.size()/5);draw.raySurfaceId=id;
            if(id>=16777216)throw std::runtime_error("Ray motion surface IDs exceed float precision");
            glm::mat4 delta{1};glm::vec4 metadata{0};
            if(const auto old=previous_.find(key);old!=previous_.end()&&
               ((draw.mesh->skinned()&&old->second.joints.size()==draw.mesh->jointPalette().size())||(!draw.mesh->skinned()&&old->second.joints.empty()&&old->second.pose==draw.mesh->poseRevision()))&&old->second.settings.renderEquivalent(*draw.settings)&&
               old->second.color==draw.color&&old->second.surface==std::pair{draw.style.specularStrength,draw.style.shininess}&&
               rayTransformInvertible(draw.matrix)&&rayTransformInvertible(old->second.matrix)) {
                delta=old->second.matrix*glm::inverse(draw.matrix);metadata={1,float(old->second.id),0,0};
                for(const auto& mapping:draw.settings->mappings)if(mapping.animation)metadata.x=0;
                if(metadata.x>.5f&&draw.mesh->skinned())palettes.push_back({id,old->second.matrix,old->second.joints});
            }
            const bool animated=std::any_of(draw.settings->mappings.begin(),draw.settings->mappings.end(),[](const auto& mapping){return bool(mapping.animation);});
            const bool cacheable=!draw.mesh->skinned()&&!draw.settings->advanced()&&!animated&&
                draw.settings->alphaMode==0&&draw.settings->opacity>=1.f&&
                draw.settings->metallic<.95f&&!draw.settings->unlit;
            if(cacheable){
                auto found=stable_.find(key);
                if(found==stable_.end()&&nextStable_<1048576)found=stable_.emplace(key,nextStable_++).first;
                if(found!=stable_.end())metadata.z=float(found->second);
            }
            for(int column=0;column<4;++column)data_.push_back(delta[column]);data_.push_back(metadata);
            next_.insert_or_assign(key,Record{draw.matrix,*draw.settings,draw.color,
                {draw.style.specularStrength,draw.style.shininess},draw.mesh->poseRevision(),id,{draw.mesh->jointPalette().begin(),draw.mesh->jointPalette().end()}});
        }
        surfaceCount_=static_cast<int>(data_.size()/5);
        for(const auto& palette:palettes){
            if(data_.size()+palette.joints.size()*4>=16777216)throw std::runtime_error("Ray previous-pose table exceeds float addressing");
            data_[palette.id*5+4].w=float(data_.size());
            for(const auto& joint:palette.joints){auto world=palette.model*joint;for(int column=0;column<4;++column)data_.push_back(world[column]);}
        }
        GLint maximum=0;glGetIntegerv(0x8C2B,&maximum);
        if(data_.size()>static_cast<std::size_t>(maximum))throw std::runtime_error("Ray motion table exceeds texture buffer limit");
        buffer_.Upload(data_.data(),data_.size()*sizeof(glm::vec4));
        if(!texture_)glGenTextures(1,&texture_);
        GLint active=0,binding=0;glGetIntegerv(0x84E0,&active);gl::ActiveTexture(gl::Texture0+9);glGetIntegerv(0x8C2C,&binding);
        glBindTexture(0x8C2A,texture_);gl::TexBuffer(0x8C2A,0x8814,buffer_.id());glBindTexture(0x8C2A,binding);gl::ActiveTexture(active);
    }
    void commit(){previous_.swap(next_);next_.clear();}
    std::span<const glm::vec4> records()const noexcept{return data_;}
    GLuint texture()const noexcept{return texture_;}
    int count()const noexcept{return surfaceCount_;}
private:
    struct Record {glm::mat4 matrix;MaterialSettings settings;glm::vec3 color;std::pair<std::optional<float>,std::optional<float>> surface;std::uint64_t pose;int id;std::vector<glm::mat4> joints;};
    using Key=std::tuple<Object::Id,std::uint64_t,std::size_t>;
    std::map<Key,Record> previous_,next_;
    std::map<Key,int> stable_;int nextStable_=1;
    std::vector<glm::vec4> data_;int surfaceCount_=1;
    GpuBuffer buffer_;GLuint texture_=0;
};
}
