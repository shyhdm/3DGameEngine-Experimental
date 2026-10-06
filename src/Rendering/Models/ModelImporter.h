#pragma once
#include "Rendering/Mesh.h"
#include "Animation/AnimationData.h"
#include "Rendering/Material.h"
#include <nlohmann/json.hpp>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <locale>
#include <charconv>
#include <string>
#include <algorithm>
#include <cmath>

namespace engine {
struct ModelData;
struct ImportedMaterialVariant {std::string name;MaterialSettings material;glm::vec3 color{1};};
struct ImportedPart {
    std::shared_ptr<const ModelData> mesh;
    MaterialSettings material;
    glm::vec3 color{1};
    glm::mat4 transform{1};
    std::size_t node=0,sourceNode=0;int skin=-1;
    std::vector<ImportedMaterialVariant> variants;
};
struct ImportedNode {
    // Each authored proxy is an independent convex part, in this node's local space.
    std::vector<std::vector<glm::vec3>> collisionHulls;
    std::string name;
    std::shared_ptr<ModelData> mesh;
    glm::mat4 transform{1};
    nlohmann::json extras=nlohmann::json::object(); // Uninterpreted resource metadata.
};
struct ImportedLight {
    std::string name,type;
    glm::mat4 transform{1};
    glm::vec3 color{1};
    float intensity=1,range=0,innerDegrees=0,outerDegrees=45;
    bool unlimitedRange=true;
};
struct ModelData {
    std::shared_ptr<const AnimationData> animation;
    glm::mat4 animationTransform{1};
    std::vector<glm::mat4> jointPalette;std::uint64_t poseRevision=0;
    std::vector<ImportedPart> parts;
    std::vector<ImportedNode> nodes;
    std::vector<ImportedLight> lights;
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
};
class ModelImporter final {
public:
    // OBJ 网格导入：位置、法线、UV、负索引；不导入材质和动画。
    static ModelData LoadObj(const std::filesystem::path& path) {
        std::ifstream file(path);
        if(!file) throw std::runtime_error("Cannot open OBJ: "+path.string());
        std::vector<glm::vec3> positions,normals;
        std::vector<glm::vec2> uvs;
        ModelData result;
        std::string line; std::size_t number=0;
        while(std::getline(file,line)) {
            ++number;
            try {
                std::istringstream row(line); row.imbue(std::locale::classic());
                std::string kind; row>>kind;
                if(kind=="v" || kind=="vn") {
                    glm::vec3 value;
                    if(!(row>>value.x>>value.y>>value.z) || !finite(value)) throw std::runtime_error("Invalid vector");
                    if(kind=="v") positions.push_back(value);
                    else {
                        if(glm::dot(value,value)<1e-12f) throw std::runtime_error("Zero normal");
                        normals.push_back(glm::normalize(value));
                    }
                } else if(kind=="vt") {
                    glm::vec2 value{0};
                    if(!(row>>value.x>>value.y) || !std::isfinite(value.x) || !std::isfinite(value.y)) throw std::runtime_error("Invalid UV");
                    uvs.push_back(value);
                } else if(kind=="f") {
                    std::vector<Vertex> face; std::vector<bool> hasNormal;
                    std::string token;
                    while(row>>token && token[0]!='#') {
                        const auto first=token.find('/'),second=first==std::string::npos?first:token.find('/',first+1);
                        Vertex vertex;
                        vertex.position=positions.at(index(token.substr(0,first),positions.size()));
                        if(first!=std::string::npos) {
                            const auto uv=token.substr(first+1,second==std::string::npos?second:second-first-1);
                            if(!uv.empty()) vertex.texCoord=uvs.at(index(uv,uvs.size()));
                        }
                        const bool has=second!=std::string::npos && second+1<token.size();
                        if(has) vertex.normal=normals.at(index(token.substr(second+1),normals.size()));
                        face.push_back(vertex); hasNormal.push_back(has);
                    }
                    if(face.size()<3) throw std::runtime_error("Face needs three vertices");
                    // 耳切法支持凹多边形，不能简单用三角扇填满凹陷。
                    glm::vec3 normal{0};
                    for(std::size_t i=0;i<face.size();++i) normal+=glm::cross(face[i].position,face[(i+1)%face.size()].position);
                    if(glm::dot(normal,normal)<1e-12f) throw std::runtime_error("Degenerate face");
                    normal=glm::normalize(normal);
                    for(std::size_t i=0;i<face.size();++i) if(!hasNormal[i]) face[i].normal=normal;
                    std::vector<std::size_t> remaining;
                    for(std::size_t i=0;i<face.size();++i) remaining.push_back(i);
                    const auto base=result.vertices.size();
                    if(base+face.size()>std::numeric_limits<std::uint32_t>::max()) throw std::runtime_error("OBJ too large");
                    const auto emit=[&](std::size_t a,std::size_t b,std::size_t c) {
                        for(auto i:{a,b,c}) result.indices.push_back(static_cast<std::uint32_t>(base+i));
                    };
                    while(remaining.size()>3) {
                        bool clipped=false;
                        for(std::size_t i=0;i<remaining.size();++i) {
                            const auto a=remaining[(i+remaining.size()-1)%remaining.size()],b=remaining[i],c=remaining[(i+1)%remaining.size()];
                            const auto p=face[a].position,q=face[b].position,r=face[c].position;
                            if(glm::dot(glm::cross(q-p,r-q),normal)<=1e-10f) continue;
                            bool contains=false;
                            for(auto j:remaining) {
                                if(j==a || j==b || j==c) continue;
                                const auto v=face[j].position;
                                if(glm::dot(glm::cross(q-p,v-p),normal)>=-1e-10f &&
                                   glm::dot(glm::cross(r-q,v-q),normal)>=-1e-10f &&
                                   glm::dot(glm::cross(p-r,v-r),normal)>=-1e-10f) { contains=true; break; }
                            }
                            if(contains) continue;
                            emit(a,b,c); remaining.erase(remaining.begin()+i); clipped=true; break;
                        }
                        if(!clipped) throw std::runtime_error("Cannot triangulate face");
                    }
                    emit(remaining[0],remaining[1],remaining[2]);
                    result.vertices.insert(result.vertices.end(),face.begin(),face.end());
                }
            } catch(const std::exception& e) {
                throw std::runtime_error(path.string()+":"+std::to_string(number)+": "+e.what());
            }
        }
        if(file.bad()) throw std::runtime_error("Cannot read OBJ: "+path.string());
        if(result.indices.empty()) throw std::runtime_error("OBJ has no faces: "+path.string());
        return result;
    }
private:
    static bool finite(glm::vec3 value) { return std::isfinite(value.x)&&std::isfinite(value.y)&&std::isfinite(value.z); }
    static std::size_t index(const std::string& text,std::size_t count) {
        int value=0;
        const auto parsed=std::from_chars(text.data(),text.data()+text.size(),value);
        if(parsed.ec!=std::errc{} || parsed.ptr!=text.data()+text.size() || !value) throw std::runtime_error("Invalid OBJ index");
        const auto resolved=value>0?static_cast<std::int64_t>(value)-1:static_cast<std::int64_t>(count)+value;
        if(resolved<0 || static_cast<std::uint64_t>(resolved)>=count) throw std::runtime_error("OBJ index out of range");
        return static_cast<std::size_t>(resolved);
    }
};
} // namespace engine
