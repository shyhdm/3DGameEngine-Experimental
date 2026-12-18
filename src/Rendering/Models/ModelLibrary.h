#pragma once
#include "Rendering/Models/ModelImporter.h"
#include <memory>
#include <map>
#include <glm/glm.hpp>
#include <cmath>

namespace engine {


enum class ModelType { Box, Plane, Sphere, Cylinder, Cone, Capsule, Torus, TriangularPrism, Imported, Count };

class ModelBuilder
{
public:
    // 模型以原点为中心，Y 朝上。尺寸通过绘制时的 model 变换矩阵修改。
    static ModelData Create(ModelType type, unsigned int segments = 32, unsigned int rings = 16)
    {
        if (segments < 3 || segments > 256 || rings < 2 || rings > 256)
            throw std::invalid_argument("Model segments must be 3..256 and rings 2..256.");
        switch (type)
        {
        case ModelType::Box: return Box();
        case ModelType::Plane: return Plane();
        case ModelType::Sphere: return Sphere(segments, rings);
        case ModelType::Cylinder: return Lathe({ {0,-0.5f,0,-1}, {0.5f,-0.5f,0,-1}, {0.5f,-0.5f,1,0}, {0.5f,0.5f,1,0}, {0.5f,0.5f,0,1}, {0,0.5f,0,1} }, segments);
        case ModelType::Cone: return Lathe({ {0,-0.5f,0,-1}, {0.5f,-0.5f,0,-1}, {0.5f,-0.5f,0.89442719f,0.44721360f}, {0,0.5f,0.89442719f,0.44721360f} }, segments);
        case ModelType::Capsule: return Capsule(segments, rings);
        case ModelType::Torus: return Torus(segments, rings);
        case ModelType::TriangularPrism: return TriangularPrism();
        default: throw std::invalid_argument("Unknown model type.");
        }
    }

private:
    static constexpr float pi = 3.14159265358979323846f;
    struct Profile { float radius, y, normalRadius, normalY; };

    static void VertexAt(ModelData& data, glm::vec3 p, glm::vec3 n, float u, float v)
    {
        data.vertices.push_back({p,n,{u,v}});
    }

    static void Triangle(ModelData& data, unsigned int a, unsigned int b, unsigned int c)
    {
        data.indices.insert(data.indices.end(), { a,b,c });
    }

    static void Face(ModelData& data, glm::vec3 center, glm::vec3 u, glm::vec3 v, glm::vec3 normal)
    {
        unsigned int first = static_cast<unsigned int>(data.vertices.size());
        VertexAt(data, center - u - v, normal, 0, 0);
        VertexAt(data, center + u - v, normal, 1, 0);
        VertexAt(data, center + u + v, normal, 1, 1);
        VertexAt(data, center - u + v, normal, 0, 1);
        Triangle(data, first, first + 1, first + 2);
        Triangle(data, first, first + 2, first + 3);
    }

    static ModelData Box()
    {
        ModelData data;
        for (glm::vec3 normal : {glm::vec3(1, 0, 0), glm::vec3(-1, 0, 0), glm::vec3(0, 1, 0), glm::vec3(0, -1, 0), glm::vec3(0, 0, 1), glm::vec3(0, 0, -1)})
        {
            glm::vec3 u = std::abs(normal.y) > 0.5f ? glm::vec3(1, 0, 0) : glm::cross(glm::vec3(0, 1, 0), normal);
            Face(data, normal * 0.5f, u * 0.5f, glm::cross(normal, u) * 0.5f, normal);
        }
        return data;
    }

    // Equilateral triangular base in XZ, extruded along Y; default edge 1, height 1 (matching Cylinder).
    // Separate vertices per face keep the five faces flat for glass refraction.
    static ModelData TriangularPrism()
    {
        ModelData data;
        constexpr float baseDepth=.8660254037844386f; // sqrt(3)/2 for a unit edge.
        const glm::vec3 corners[]={{-.5f,0,-baseDepth*.5f},{0,0,baseDepth*.5f},{.5f,0,-baseDepth*.5f}};
        for (unsigned int i=0;i<3;++i) {
            const auto a=corners[i], b=corners[(i+1)%3];
            const glm::vec3 height{0,.5f,0};
            Face(data,(a+b)*.5f,(b-a)*.5f,height,glm::normalize(glm::cross(b-a,height)));
        }
        for (float y : {-.5f,.5f}) {
            const auto first=static_cast<unsigned int>(data.vertices.size());
            const glm::vec3 normal{0,y>0?1.f:-1.f,0};
            for (const auto& corner:corners)
                VertexAt(data,{corner.x,y,corner.z},normal,corner.x+.5f,corner.z/baseDepth+.5f);
            if (y>0) Triangle(data,first,first+1,first+2);
            else Triangle(data,first,first+2,first+1);
        }
        return data;
    }

    static ModelData Plane()
    {
        ModelData data;
        Face(data, glm::vec3(0), glm::vec3(0.5f, 0, 0), glm::vec3(0, 0, -0.5f), glm::vec3(0, 1, 0));
        return data;
    }

    // 将纵向轮廓绕 Y 轴旋转，缝合成网格。硬边用重复顶点保留独立法线。
    static ModelData Lathe(const std::vector<Profile>& profile, unsigned int segments)
    {
        ModelData data;
        unsigned int rows = static_cast<unsigned int>(profile.size()), stride = segments + 1;
        for (unsigned int i = 0; i < rows; ++i)
        {
            const auto& p = profile[i];
            for (unsigned int j = 0; j <= segments; ++j)
            {
                float u = static_cast<float>(j) / segments;
                float angle = j == segments ? 0.0f : 2 * pi * u;
                float c = std::cos(angle), s = std::sin(angle);
                VertexAt(data, { p.radius * c,p.y,p.radius * s }, { p.normalRadius * c,p.normalY,p.normalRadius * s }, u, static_cast<float>(i) / (rows - 1));
            }
        }
        for (unsigned int i = 0; i + 1 < rows; ++i)
        {
            if (profile[i].radius == profile[i + 1].radius && profile[i].y == profile[i + 1].y) continue;
            for (unsigned int j = 0; j < segments; ++j)
            {
                unsigned int a = i * stride + j, b = a + stride;
                if (profile[i + 1].radius > 0) Triangle(data, a, b, b + 1);
                if (profile[i].radius > 0) Triangle(data, a, b + 1, a + 1);
            }
        }
        return data;
    }

    static ModelData Sphere(unsigned int segments, unsigned int rings)
    {
        std::vector<Profile> profile;
        for (unsigned int i = 0; i <= rings; ++i)
        {
            float angle = -pi * 0.5f + pi * static_cast<float>(i) / rings;
            float c = (i == 0 || i == rings) ? 0.0f : std::cos(angle), s = std::sin(angle);
            profile.push_back({ 0.5f * c,0.5f * s,c,s });
        }
        return Lathe(profile, segments);
    }

    static ModelData Capsule(unsigned int segments, unsigned int rings)
    {
        std::vector<Profile> profile;
        for (unsigned int half = 0; half < 2; ++half)
            for (unsigned int i = 0; i <= rings; ++i)
            {
                float angle = (half == 0 ? -pi * 0.5f : 0.0f) + pi * 0.5f * static_cast<float>(i) / rings;
                float c = (half == 0 && i == 0) || (half == 1 && i == rings) ? 0.0f : std::cos(angle), s = std::sin(angle);
                profile.push_back({ 0.5f * c,(half == 0 ? -0.5f : 0.5f) + 0.5f * s,c,s });
            }
        return Lathe(profile, segments);
    }

    static ModelData Torus(unsigned int segments, unsigned int rings)
    {
        if (rings < 3) throw std::invalid_argument("Torus requires at least 3 tube rings.");
        ModelData data;
        for (unsigned int i = 0; i <= segments; ++i)
            for (unsigned int j = 0; j <= rings; ++j)
            {
                float u = static_cast<float>(i) / segments, v = static_cast<float>(j) / rings;
                float a = i == segments ? 0.0f : 2 * pi * u, b = j == rings ? 0.0f : 2 * pi * v;
                float c = std::cos(a), s = std::sin(a), cb = std::cos(b), sb = std::sin(b);
                VertexAt(data, { (0.65f + 0.2f * cb) * c,0.2f * sb,(0.65f + 0.2f * cb) * s }, { cb * c,sb,cb * s }, u, v);
            }
        for (unsigned int i = 0; i < segments; ++i)
            for (unsigned int j = 0; j < rings; ++j)
            {
                unsigned int a = i * (rings + 1) + j, b = a + rings + 1;
                Triangle(data, a, a + 1, b + 1);
                Triangle(data, a, b + 1, b);
            }
        return data;
    }
};

// GPU 模型缓存。首次 Get 时上传，之后共享；必须在 OpenGL 上下文存活时使用。
class ModelLibrary
{
public:
    ModelLibrary()=default;
    void clearImported(){imported_.clear();bytes_=0;}
    // Only preview libraries opt in. A generation pins every mesh referenced by
    // the active preview, including outstanding transparent and ray draw lists.
    void beginPreview(){
        ++generation_;
        prune(0);
    }
    std::uint64_t uploads()const{return uploads_;}
    std::uint64_t reuses()const{return reuses_;}
    ModelLibrary(const ModelLibrary&)=delete;
    ModelLibrary& operator=(const ModelLibrary&)=delete;
    ModelLibrary(ModelLibrary&&)=delete;
    ModelLibrary& operator=(ModelLibrary&&)=delete;
    const Mesh& Get(const std::shared_ptr<const ModelData>& data) {
        gl::requireContext();
        if(!data) throw std::invalid_argument("Missing imported model data.");
        if(context_ && context_!=glfwGetCurrentContext()) throw std::logic_error("Model library belongs to a different OpenGL context.");
        const std::weak_ptr<const ModelData> key=data;
        auto it=imported_.find(key);
        if(it==imported_.end()){
            const auto bytes=data->vertices.size()*sizeof(Vertex)+data->indices.size()*sizeof(std::uint32_t);
            prune(bytes);
            auto uploaded=std::make_unique<Mesh>(data->vertices,data->indices);
            it=imported_.emplace(key,Entry{std::move(uploaded),bytes,generation_}).first;
            bytes_+=bytes;++uploads_;
        }else if(generation_&&it->second.last!=generation_){
            ++reuses_;it->second.last=generation_;
        }
        auto& mesh=it->second.mesh;
        mesh->setJointPalette(data->jointPalette,data->poseRevision);
        context_=glfwGetCurrentContext();
        return *mesh;
    }
    const Mesh& Get(ModelType type)
    {
        gl::requireContext();
        if (context_ && context_!=glfwGetCurrentContext())
            throw std::logic_error("Model library belongs to a different OpenGL context.");
        std::size_t index = static_cast<std::size_t>(type);
        if (index >= models.size()) throw std::invalid_argument("Unknown model type.");
        if (!models[index])
        {
            ModelData data = ModelBuilder::Create(type);
            models[index] = std::make_unique<Mesh>(data.vertices, data.indices);++uploads_;
            context_=glfwGetCurrentContext();
        }else if(generation_)++reuses_;
        return *models[index];
    }

private:
    struct Entry {std::unique_ptr<Mesh> mesh;std::size_t bytes;std::uint64_t last;};
    std::size_t bytes_=0;
    std::uint64_t generation_=0,uploads_=0,reuses_=0;
    void prune(std::size_t incoming){
        for(auto i=imported_.begin();i!=imported_.end();){
            if(i->first.expired()){bytes_-=i->second.bytes;i=imported_.erase(i);}
            else ++i;
        }
        if(!generation_)return;
        constexpr std::size_t budget=256u*1024u*1024u;
        while(bytes_+incoming>budget||imported_.size()+(incoming!=0)>256){
            auto victim=imported_.end();
            for(auto i=imported_.begin();i!=imported_.end();++i)
                if(i->second.last!=generation_&&(victim==imported_.end()||i->second.last<victim->second.last))victim=i;
            if(victim==imported_.end())break;
            bytes_-=victim->second.bytes;
            imported_.erase(victim);
        }
    }
    std::map<std::weak_ptr<const ModelData>,Entry,std::owner_less<std::weak_ptr<const ModelData>>> imported_;
    GLFWwindow* context_=nullptr;
    std::array<std::unique_ptr<Mesh>, static_cast<std::size_t>(ModelType::Count)> models;
};

} // namespace engine
