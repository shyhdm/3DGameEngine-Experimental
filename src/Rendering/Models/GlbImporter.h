#pragma once
#include "Rendering/Models/ModelImporter.h"
#include <nlohmann/json.hpp>
#include <cstring>
#include <functional>
#include <glm/gtc/quaternion.hpp>

namespace engine {
// Static GLB 2.0 meshes, embedded PNG/JPEG textures and uninterpreted node metadata.
// Unsupported skins, compression and texture transforms are rejected rather than silently lost.
class GlbImporter final {
    using Json=nlohmann::json;
    Json document_;
    std::vector<std::uint8_t> bytes_;
    std::span<const std::uint8_t> binary_;
    std::vector<MaterialSettings> materials_;
    std::vector<glm::vec3> colors_;
    std::vector<std::shared_ptr<const std::vector<std::uint8_t>>> images_;
    static std::uint32_t word(const std::uint8_t* p){std::uint32_t v;std::memcpy(&v,p,4);return v;}
    static glm::vec3 srgb(glm::vec3 color) {
        for(int i=0;i<3;++i)color[i]=color[i]<=.0031308f?12.92f*color[i]:1.055f*std::pow(color[i],1.f/2.4f)-.055f;
        return color;
    }
    std::span<const std::uint8_t> view(std::size_t index) const {
        const auto& v=document_.at("bufferViews").at(index);
        if(v.value("buffer",0)!=0)throw std::runtime_error("GLB: external buffers unsupported.");
        auto offset=v.value("byteOffset",std::size_t{0}),length=v.at("byteLength").get<std::size_t>();
        if(offset>binary_.size()||length>binary_.size()-offset)throw std::runtime_error("GLB: buffer view out of range.");
        return binary_.subspan(offset,length);
    }
    std::vector<float> floats(std::size_t index,int components) const {
        const auto& a=document_.at("accessors").at(index);
        const char* types[]={"","SCALAR","VEC2","VEC3","VEC4"};
        if(a.at("componentType")!=5126||a.at("type")!=types[components]||a.contains("sparse"))throw std::runtime_error("GLB: unsupported vertex accessor.");
        auto data=view(a.at("bufferView"));const auto& v=document_.at("bufferViews").at(a.at("bufferView").get<std::size_t>());
        auto count=a.at("count").get<std::size_t>(),offset=a.value("byteOffset",std::size_t{0}),stride=v.value("byteStride",std::size_t(components*4));
        if(count>10000000||stride<std::size_t(components*4))throw std::runtime_error("GLB: invalid vertex count/stride.");
        std::vector<float> result(count*components);
        for(std::size_t i=0;i<count;++i){if(offset>data.size()||std::size_t(components*4)>data.size()-offset)throw std::runtime_error("GLB: vertex accessor out of range.");
            std::memcpy(result.data()+i*components,data.data()+offset,components*4);offset+=stride;}
        for(float x:result)if(!std::isfinite(x))throw std::runtime_error("GLB: non-finite vertex.");
        return result;
    }
    std::vector<std::uint32_t> indices(std::size_t index,std::size_t vertices) const {
        const auto& a=document_.at("accessors").at(index);
        int component=a.at("componentType"),size=component==5125?4:component==5123?2:component==5121?1:0;
        if(!size||a.at("type")!="SCALAR"||a.contains("sparse"))throw std::runtime_error("GLB: unsupported index accessor.");
        auto data=view(a.at("bufferView"));auto offset=a.value("byteOffset",std::size_t{0}),count=a.at("count").get<std::size_t>();
        if(count>30000000||count%3||offset>data.size()||count>(data.size()-offset)/size)throw std::runtime_error("GLB: invalid triangle indices.");
        std::vector<std::uint32_t> result(count);
        for(auto& value:result){value=0;std::memcpy(&value,data.data()+offset,size);offset+=size;if(value>=vertices)throw std::runtime_error("GLB: index out of range.");}
        return result;
    }
    void texture(const Json& info,MaterialSettings& material,int slot) {
        if(info.empty())return;
        if(info.value("texCoord",0)!=0||info.contains("extensions"))throw std::runtime_error("GLB: only untransformed TEXCOORD_0 is supported.");
        const auto& texture=document_.at("textures").at(info.at("index").get<std::size_t>());
        material.images.at(slot)=images_.at(texture.at("source").get<std::size_t>());
        if(texture.contains("sampler")) {
            const auto& sampler=document_.at("samplers").at(texture.at("sampler").get<std::size_t>());
            if(sampler.value("wrapS",10497)!=10497||sampler.value("wrapT",10497)!=10497)throw std::runtime_error("GLB: non-repeat sampler unsupported.");
        }
    }
    static void append(ModelData& target,const ModelData& source,const glm::mat4& matrix) {
        const auto base=static_cast<std::uint32_t>(target.vertices.size());
        const auto normal=glm::transpose(glm::inverse(glm::mat3(matrix)));
        for(auto v:source.vertices){v.position=glm::vec3(matrix*glm::vec4(v.position,1));v.normal=glm::normalize(normal*v.normal);target.vertices.push_back(v);}
        const bool mirror=glm::determinant(glm::mat3(matrix))<0;
        for(std::size_t i=0;i<source.indices.size();i+=3){target.indices.push_back(base+source.indices[i]);target.indices.push_back(base+source.indices[i+(mirror?2:1)]);target.indices.push_back(base+source.indices[i+(mirror?1:2)]);}
    }
public:
    static ModelData Load(const std::filesystem::path& path) {GlbImporter importer;return importer.load(path);}
private:
    ModelData load(const std::filesystem::path& path) {
        std::ifstream input(path,std::ios::binary);if(!input)throw std::runtime_error("Cannot open GLB: "+path.string());
        bytes_={std::istreambuf_iterator<char>(input),{}};
        if(bytes_.size()<20||bytes_.size()>512*1024*1024||word(bytes_.data())!=0x46546c67||word(bytes_.data()+4)!=2||word(bytes_.data()+8)!=bytes_.size())throw std::runtime_error("Invalid GLB 2.0 header.");
        std::size_t offset=12;
        while(offset+8<=bytes_.size()) {auto length=word(bytes_.data()+offset),type=word(bytes_.data()+offset+4);offset+=8;
            if(length>bytes_.size()-offset)throw std::runtime_error("Truncated GLB chunk.");
            if(type==0x4e4f534a)document_=Json::parse(bytes_.begin()+offset,bytes_.begin()+offset+length);
            else if(type==0x004e4942)binary_={bytes_.data()+offset,length};offset+=length;}
        if(binary_.empty()||document_.at("asset").at("version")!="2.0"||!document_.value("extensionsRequired",Json::array()).empty()||!document_.value("skins",Json::array()).empty())throw std::runtime_error("Unsupported GLB version, extension or skin.");
        for(const auto& image:document_.value("images",Json::array())) {
            if(!image.contains("bufferView")||(image.value("mimeType","")!="image/png"&&image.value("mimeType","")!="image/jpeg"))throw std::runtime_error("GLB requires embedded PNG/JPEG images.");
            auto data=view(image.at("bufferView"));images_.push_back(std::make_shared<const std::vector<std::uint8_t>>(data.begin(),data.end()));
        }
        for(const auto& source:document_.value("materials",Json::array())) {
            if(source.value("alphaMode","OPAQUE")!="OPAQUE")throw std::runtime_error("GLB transparent materials are not supported by this opaque renderer.");
            MaterialSettings m;
            const auto sourceId=std::filesystem::absolute(path).lexically_normal().generic_u8string();
            m.id="imported:"+std::string(reinterpret_cast<const char*>(sourceId.data()),sourceId.size())+"#"+std::to_string(materials_.size());
            m.name=source.value("name","GLB Material");m.doubleSided=source.value("doubleSided",false);
            const auto pbr=source.value("pbrMetallicRoughness",Json::object());auto color=pbr.value("baseColorFactor",std::vector<float>{1,1,1,1});
            if(color.size()!=4)throw std::runtime_error("GLB invalid base color.");colors_.push_back(srgb({color[0],color[1],color[2]}));
            m.metallic=pbr.value("metallicFactor",1.f);m.roughness=pbr.value("roughnessFactor",1.f);
            texture(pbr.value("baseColorTexture",Json::object()),m,0);
            texture(pbr.value("metallicRoughnessTexture",Json::object()),m,2);m.images[3]=m.images[2];m.metallicChannel=2;m.roughnessChannel=1;
            const auto normal=source.value("normalTexture",Json::object());texture(normal,m,1);m.normalScale=normal.value("scale",1.f);
            const auto ao=source.value("occlusionTexture",Json::object());texture(ao,m,4);m.aoStrength=ao.value("strength",1.f);
            texture(source.value("emissiveTexture",Json::object()),m,5);auto emission=source.value("emissiveFactor",std::vector<float>{0,0,0});
            if(emission.size()!=3)throw std::runtime_error("GLB invalid emission.");m.emissiveColor=srgb({emission[0],emission[1],emission[2]});m.emissiveStrength=1;materials_.push_back(m);
        }
        ModelData result;std::vector<bool> visiting(document_.at("nodes").size());
        std::function<void(std::size_t,glm::mat4,int,bool)> visit=[&](std::size_t id,glm::mat4 parent,int owner,bool collisionParent){
            if(id>=visiting.size()||visiting[id])throw std::runtime_error("GLB cyclic/duplicate node.");visiting[id]=true;
            const auto& node=document_.at("nodes").at(id);glm::mat4 local{1};
            if(node.contains("matrix")){auto v=node.at("matrix").get<std::vector<float>>();if(v.size()!=16)throw std::runtime_error("Invalid GLB matrix.");std::memcpy(&local[0][0],v.data(),64);}
            else {auto t=node.value("translation",std::vector<float>{0,0,0}),q=node.value("rotation",std::vector<float>{0,0,0,1}),scale=node.value("scale",std::vector<float>{1,1,1});
                if(t.size()!=3||q.size()!=4||scale.size()!=3)throw std::runtime_error("Invalid GLB transform.");local=glm::translate(glm::mat4{1},glm::vec3(t[0],t[1],t[2]))*glm::mat4_cast(glm::quat(q[3],q[0],q[1],q[2]));local=glm::scale(local,glm::vec3(scale[0],scale[1],scale[2]));}
            const auto world=parent*local;if(std::abs(glm::determinant(glm::mat3(world)))<1e-8)throw std::runtime_error("Singular GLB node transform.");
            const bool proxy=collisionParent||node.value("name",std::string{}).starts_with("COL_");
            if(proxy&&node.contains("mesh")) {
                if(owner<0)throw std::runtime_error("GLB: COL_ proxy must be parented under its visible mesh node.");
                auto& target=result.nodes.at(static_cast<std::size_t>(owner));
                const auto relative=glm::inverse(target.transform)*world;
                std::vector<glm::vec3> points;
                for(const auto& primitive:document_.at("meshes").at(node.at("mesh").get<std::size_t>()).at("primitives")) {
                    if(primitive.value("mode",4)!=4||primitive.contains("extensions"))throw std::runtime_error("GLB: collision proxies require uncompressed triangles.");
                    auto positions=floats(primitive.at("attributes").at("POSITION"),3);
                    std::vector<std::uint32_t> used;
                    if(primitive.contains("indices"))used=indices(primitive.at("indices"),positions.size()/3);
                    else {if(positions.size()%9)throw std::runtime_error("GLB: invalid proxy triangles.");for(std::size_t i=0;i<positions.size()/3;++i)used.push_back(static_cast<std::uint32_t>(i));}
                    for(auto i:used)points.push_back(glm::vec3(relative*glm::vec4(positions[i*3],positions[i*3+1],positions[i*3+2],1)));
                }
                if(points.size()<4)throw std::runtime_error("GLB: collision proxy needs a solid convex mesh.");
                target.collisionHulls.push_back(std::move(points));
            } else if(!proxy&&node.contains("mesh")) {
                ImportedNode n;n.name=node.value("name","Node");n.transform=world;n.mesh=std::make_shared<ModelData>();
                n.extras=node.value("extras",Json::object());
                auto index=result.nodes.size();
                for(const auto& primitive:document_.at("meshes").at(node.at("mesh").get<std::size_t>()).at("primitives")) {
                    if(primitive.value("mode",4)!=4||primitive.contains("extensions"))throw std::runtime_error("GLB requires uncompressed triangles.");
                    const auto& attributes=primitive.at("attributes");auto positions=floats(attributes.at("POSITION"),3),normals=floats(attributes.at("NORMAL"),3),uvs=floats(attributes.at("TEXCOORD_0"),2);
                    if(normals.size()!=positions.size()||uvs.size()/2!=positions.size()/3)throw std::runtime_error("GLB vertex attribute count mismatch.");
                    auto mesh=std::make_shared<ModelData>();for(std::size_t i=0;i<positions.size()/3;++i)mesh->vertices.push_back({{positions[i*3],positions[i*3+1],positions[i*3+2]},{normals[i*3],normals[i*3+1],normals[i*3+2]},{uvs[i*2],uvs[i*2+1]}});
                    mesh->indices=indices(primitive.at("indices"),mesh->vertices.size());const auto material=primitive.at("material").get<std::size_t>();
                    result.parts.push_back({mesh,materials_.at(material),colors_.at(material),world,index});append(*n.mesh,*mesh,glm::mat4{1});append(result,*mesh,world);
                }
                owner=static_cast<int>(result.nodes.size());result.nodes.push_back(std::move(n));
            }
            for(auto child:node.value("children",Json::array()))visit(child.get<std::size_t>(),world,owner,proxy);
        };
        const auto& scene=document_.at("scenes").at(document_.value("scene",std::size_t{0}));for(auto node:scene.at("nodes"))visit(node.get<std::size_t>(),glm::mat4{1},-1,false);
        if(result.parts.empty())throw std::runtime_error("GLB has no meshes.");return result;
    }
};
} // namespace engine
