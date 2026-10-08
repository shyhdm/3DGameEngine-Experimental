#pragma once
#include "Rendering/SceneInstanceBatches.h"
#include <map>
#include <tuple>

namespace engine {
// Previous successful ray-input submission, rather than the previous UI frame.
// Five texels per visible surface: current-world -> previous-world plus validity
// and the previous guide ID. IDs are compact per frame and never guessed by position.
class RayMotionHistory final {
public:
    ~RayMotionHistory(){if(texture_)glDeleteTextures(1,&texture_);}
    void clear(){previous_.clear();next_.clear();stable_.clear();uniformColor_.clear();nextStable_=1;}
    void prepare(std::span<SceneMeshDraw> draws) {
        next_.clear();data_.assign(5,glm::vec4(0));
        for(auto& draw:draws) {
            const auto key=std::tuple{draw.object->id(),draw.mesh->geometryRevision(),draw.rayPart};
            const int id=static_cast<int>(data_.size()/5);draw.raySurfaceId=id;
            if(id>=16777216)throw std::runtime_error("Ray motion surface IDs exceed float precision");
            glm::mat4 delta{1};glm::vec4 metadata{0};
            if(const auto old=previous_.find(key);old!=previous_.end()&&!draw.mesh->skinned()&&
               old->second.pose==draw.mesh->poseRevision()&&old->second.settings.renderEquivalent(*draw.settings)&&
               old->second.color==draw.color&&old->second.surface==std::pair{draw.style.specularStrength,draw.style.shininess}&&
               std::abs(glm::determinant(draw.matrix))>1e-8f&&std::abs(glm::determinant(old->second.matrix))>1e-8f) {
                delta=old->second.matrix*glm::inverse(draw.matrix);metadata={1,float(old->second.id),0,0};
                for(const auto& mapping:draw.settings->mappings)if(mapping.animation)metadata.x=0;
            }
            // Stable cache identity survives visibility changes. Restrict this first
            // cache to untextured, uniform-color rigid diffuse receivers.
            auto [uniform,inserted]=uniformColor_.try_emplace(draw.mesh->geometryRevision(),true);
            if(inserted&&!draw.mesh->vertices().empty()){
                const auto first=draw.mesh->vertices().front().color;
                for(const auto& vertex:draw.mesh->vertices())if(vertex.color!=first){uniform->second=false;break;}
            }
            const auto& material=*draw.settings;
            bool textured=!material.texture.empty()||!material.normalTexture.empty()||!material.metallicTexture.empty()||!material.roughnessTexture.empty()||!material.aoTexture.empty()||!material.emissiveTexture.empty();
            for(const auto& image:material.images)textured|=bool(image);
            for(const auto& texture:material.extraTextures)textured|=!texture.empty();
            const bool cacheable=!textured&&uniform->second&&!draw.mesh->skinned()&&!draw.settings->advanced()&&
                draw.settings->texture.empty()&&!draw.settings->images[0]&&draw.settings->normalTexture.empty()&&!draw.settings->images[1]&&
                draw.settings->metallic<.95f&&!draw.settings->unlit;
            if(cacheable){
                auto found=stable_.find(key);
                if(found==stable_.end()&&nextStable_<1048576)found=stable_.emplace(key,nextStable_++).first;
                if(found!=stable_.end())metadata.z=float(found->second);
            }
            for(int column=0;column<4;++column)data_.push_back(delta[column]);data_.push_back(metadata);
            next_.insert_or_assign(key,Record{draw.matrix,*draw.settings,draw.color,
                {draw.style.specularStrength,draw.style.shininess},draw.mesh->poseRevision(),id});
        }
        GLint maximum=0;glGetIntegerv(0x8C2B,&maximum);
        if(data_.size()>static_cast<std::size_t>(maximum))throw std::runtime_error("Ray motion table exceeds texture buffer limit");
        buffer_.Upload(data_.data(),data_.size()*sizeof(glm::vec4));
        if(!texture_)glGenTextures(1,&texture_);
        GLint active=0,binding=0;glGetIntegerv(0x84E0,&active);gl::ActiveTexture(gl::Texture0+9);glGetIntegerv(0x8C2C,&binding);
        glBindTexture(0x8C2A,texture_);gl::TexBuffer(0x8C2A,0x8814,buffer_.id());glBindTexture(0x8C2A,binding);gl::ActiveTexture(active);
    }
    void commit(){previous_.swap(next_);next_.clear();}
    GLuint texture()const noexcept{return texture_;}
    int count()const noexcept{return static_cast<int>(data_.size()/5);}
private:
    struct Record {glm::mat4 matrix;MaterialSettings settings;glm::vec3 color;std::pair<std::optional<float>,std::optional<float>> surface;std::uint64_t pose;int id;};
    using Key=std::tuple<Object::Id,std::uint64_t,std::size_t>;
    std::map<Key,Record> previous_,next_;
    std::map<Key,int> stable_;std::map<std::uint64_t,bool> uniformColor_;int nextStable_=1;
    std::vector<glm::vec4> data_;
    GpuBuffer buffer_;GLuint texture_=0;
};
}
