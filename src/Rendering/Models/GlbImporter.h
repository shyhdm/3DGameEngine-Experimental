#pragma once
#include "Rendering/Models/ModelImporter.h"
#include <nlohmann/json.hpp>
#include <cstring>
#include <functional>
#include <glm/gtc/quaternion.hpp>

namespace engine {
// GLB meshes, PBR materials, skeletal skins and node animation clips.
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
        const char* type=components==16?"MAT4":components==4?"VEC4":components==3?"VEC3":components==2?"VEC2":"SCALAR";
        const int component=a.at("componentType"),size=component==5126?4:component==5123?2:component==5121?1:0;
        if(!size||a.at("type")!=type||a.contains("sparse"))throw std::runtime_error("GLB: unsupported vertex accessor.");
        auto data=view(a.at("bufferView"));const auto& v=document_.at("bufferViews").at(a.at("bufferView").get<std::size_t>());
        auto count=a.at("count").get<std::size_t>(),offset=a.value("byteOffset",std::size_t{0}),stride=v.value("byteStride",std::size_t(components*size));
        if(count>10000000||stride<std::size_t(components*size))throw std::runtime_error("GLB: invalid vertex count/stride.");
        std::vector<float> result(count*components);
        for(std::size_t i=0;i<count;++i){if(offset>data.size()||std::size_t(components*size)>data.size()-offset)throw std::runtime_error("GLB: vertex accessor out of range.");
            if(component==5126)std::memcpy(result.data()+i*components,data.data()+offset,components*4);
            else for(int c=0;c<components;++c){std::uint32_t value=0;std::memcpy(&value,data.data()+offset+c*size,size);result[i*components+c]=float(value)/(a.value("normalized",false)?(component==5123?65535.f:255.f):1.f);}
            offset+=stride;}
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
    std::shared_ptr<const AnimationData> readAnimations() const {
        auto result=std::make_shared<AnimationData>();const auto& nodes=document_.at("nodes");result->nodes.resize(nodes.size());
        for(std::size_t i=0;i<nodes.size();++i){const auto& source=nodes[i];auto& target=result->nodes[i];
            const auto t=source.value("translation",std::vector<float>{0,0,0}),q=source.value("rotation",std::vector<float>{0,0,0,1}),s=source.value("scale",std::vector<float>{1,1,1});
            if(t.size()!=3||q.size()!=4||s.size()!=3)throw std::runtime_error("GLB: invalid animation transform.");
            target.translation={t[0],t[1],t[2]};target.rotation=glm::quat(q[3],q[0],q[1],q[2]);target.scale={s[0],s[1],s[2]};
            if(glm::dot(target.rotation,target.rotation)<1e-12f)throw std::runtime_error("GLB: zero quaternion.");target.rotation=glm::normalize(target.rotation);
            if(source.contains("matrix")){auto values=source.at("matrix").get<std::vector<float>>();if(values.size()!=16)throw std::runtime_error("GLB: invalid matrix.");std::memcpy(&target.rest[0][0],values.data(),64);target.matrix=true;}
            for(const auto& child:source.value("children",Json::array())){auto id=child.get<std::size_t>();if(id>=nodes.size()||result->nodes[id].parent>=0)throw std::runtime_error("GLB: invalid animation hierarchy.");result->nodes[id].parent=static_cast<int>(i);}
        }
        for(std::size_t i=0;i<nodes.size();++i){std::size_t steps=0;for(int n=static_cast<int>(i);n>=0;n=result->nodes[n].parent)if(++steps>nodes.size())throw std::runtime_error("GLB: cyclic animation hierarchy.");}
        for(const auto& source:document_.value("skins",Json::array())){AnimationSkin skin;skin.joints=source.at("joints").get<std::vector<std::size_t>>();if(skin.joints.empty())throw std::runtime_error("GLB: empty skin.");
            for(auto id:skin.joints)if(id>=nodes.size())throw std::runtime_error("GLB: skin joint out of range.");skin.inverseBind.resize(skin.joints.size(),glm::mat4(1));
            if(source.contains("inverseBindMatrices")){auto values=floats(source.at("inverseBindMatrices"),16);if(values.size()!=skin.joints.size()*16)throw std::runtime_error("GLB: inverse bind count mismatch.");for(std::size_t i=0;i<skin.joints.size();++i)std::memcpy(&skin.inverseBind[i][0][0],values.data()+i*16,64);}
            result->skins.push_back(std::move(skin));
        }
        for(const auto& source:document_.value("animations",Json::array())){AnimationClip clip;clip.name=source.value("name","Animation "+std::to_string(result->clips.size()+1));std::set<std::pair<std::size_t,int>> targets;
            for(const auto& channel:source.at("channels")){const auto& target=channel.at("target");if(!target.contains("node"))continue;const auto path=target.at("path").get<std::string>();if(path=="weights")continue;
                AnimationTrack track;track.node=target.at("node");if(track.node>=nodes.size()||result->nodes[track.node].matrix)throw std::runtime_error("GLB: invalid animated node.");int components=3;
                if(path=="translation")track.path=AnimationTrack::Path::Translation;else if(path=="scale")track.path=AnimationTrack::Path::Scale;else if(path=="rotation"){track.path=AnimationTrack::Path::Rotation;components=4;}else throw std::runtime_error("GLB: unknown animation target.");
                if(!targets.emplace(track.node,int(track.path)).second)throw std::runtime_error("GLB: duplicate animation channel.");
                const auto& sampler=source.at("samplers").at(channel.at("sampler").get<std::size_t>());track.interpolation=sampler.value("interpolation","LINEAR");if(track.interpolation!="LINEAR"&&track.interpolation!="STEP"&&track.interpolation!="CUBICSPLINE")throw std::runtime_error("GLB: unsupported interpolation.");
                track.times=floats(sampler.at("input"),1);if(track.times.empty()||track.times.front()<0||std::adjacent_find(track.times.begin(),track.times.end(),std::greater_equal<float>())!=track.times.end())throw std::runtime_error("GLB: invalid animation times.");
                const auto values=floats(sampler.at("output"),components);if(values.size()!=track.times.size()*components*(track.interpolation=="CUBICSPLINE"?3:1))throw std::runtime_error("GLB: animation output count mismatch.");
                for(std::size_t i=0;i<values.size();i+=components){glm::vec4 value{0};for(int c=0;c<components;++c)value[c]=values[i+c];if(components==4&&(track.interpolation!="CUBICSPLINE"||i/components%3==1)&&glm::dot(value,value)<1e-12f)throw std::runtime_error("GLB: zero animation quaternion.");track.values.push_back(value);}
                clip.duration=std::max(clip.duration,track.times.back());clip.tracks.push_back(std::move(track));
            }
            if(!clip.tracks.empty())result->clips.push_back(std::move(clip));
        }
        if(result->skins.empty()&&result->clips.empty())return {};
        if(result->clips.empty())result->clips.push_back({"默认姿态",0,{}});
        return result;
    }

    void texture(const Json& info,MaterialSettings& material,int slot) {
        if(info.empty())return;
        auto& mapping=material.mappings.at(slot);mapping.uv=info.value("texCoord",0);
        if(info.contains("extensions")) {
            for(auto it=info.at("extensions").begin();it!=info.at("extensions").end();++it)if(it.key()!="KHR_texture_transform")throw std::runtime_error("GLB: unsupported texture extension.");
            const auto transform=info.at("extensions").value("KHR_texture_transform",Json::object());
            const auto offset=transform.value("offset",std::vector<float>{0,0}),scale=transform.value("scale",std::vector<float>{1,1});
            if(offset.size()!=2||scale.size()!=2)throw std::runtime_error("GLB: invalid texture transform.");
            mapping.offset={offset[0],offset[1]};mapping.scale={scale[0],scale[1]};mapping.rotation=transform.value("rotation",0.f);mapping.uv=transform.value("texCoord",mapping.uv);
        }
        if(mapping.uv<0||mapping.uv>2)throw std::runtime_error("GLB: texture coordinates above TEXCOORD_2 are unsupported.");
        const auto& texture=document_.at("textures").at(info.at("index").get<std::size_t>());
        material.images.at(slot)=images_.at(texture.at("source").get<std::size_t>());
        if(texture.contains("sampler")) {
            const auto& sampler=document_.at("samplers").at(texture.at("sampler").get<std::size_t>());
            mapping.wrapS=sampler.value("wrapS",10497);mapping.wrapT=sampler.value("wrapT",10497);mapping.minFilter=sampler.value("minFilter",9987);mapping.magFilter=sampler.value("magFilter",9729);
            for(auto wrap:{mapping.wrapS,mapping.wrapT})if(wrap!=10497&&wrap!=33071&&wrap!=33648)throw std::runtime_error("GLB: invalid sampler addressing.");
        }
    }

    static void append(ModelData& target,const ModelData& source,const glm::mat4& matrix) {
        const auto base=static_cast<std::uint32_t>(target.vertices.size());
        const auto normal=glm::transpose(glm::inverse(glm::mat3(matrix)));
        for(auto v:source.vertices){v.position=glm::vec3(matrix*glm::vec4(v.position,1));v.normal=glm::normalize(normal*v.normal);v.tangent=glm::vec4(glm::mat3(matrix)*glm::vec3(v.tangent),v.tangent.w*(glm::determinant(glm::mat3(matrix))<0?-1.f:1.f));target.vertices.push_back(v);}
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
        if(binary_.empty()||document_.at("asset").at("version")!="2.0")throw std::runtime_error("Unsupported GLB version, extension or skin.");
        const std::array<std::string_view,18> supported={"KHR_materials_volume_scatter","KHR_materials_clearcoat","KHR_materials_sheen","KHR_materials_specular","KHR_materials_anisotropy","KHR_materials_iridescence","KHR_materials_transmission","KHR_materials_volume","KHR_materials_ior","KHR_materials_dispersion","KHR_materials_diffuse_transmission","KHR_materials_emissive_strength","KHR_materials_retroreflection","KHR_materials_unlit","KHR_texture_transform","KHR_materials_variants","KHR_animation_pointer","KHR_lights_punctual"};
        for(const auto& required:document_.value("extensionsRequired",Json::array()))if(std::find(supported.begin(),supported.end(),required.get<std::string>())==supported.end())throw std::runtime_error("GLB: unsupported required extension: "+required.get<std::string>());
        for(const auto& image:document_.value("images",Json::array())) {
            if(!image.contains("bufferView")||(image.value("mimeType","")!="image/png"&&image.value("mimeType","")!="image/jpeg"))throw std::runtime_error("GLB requires embedded PNG/JPEG images.");
            auto data=view(image.at("bufferView"));images_.push_back(std::make_shared<const std::vector<std::uint8_t>>(data.begin(),data.end()));
        }
        for(const auto& source:document_.value("materials",Json::array())) {

            MaterialSettings m;
            m.ambient=1.f;
            const auto sourceId=std::filesystem::absolute(path).lexically_normal().generic_u8string();
            m.id="imported:"+std::string(reinterpret_cast<const char*>(sourceId.data()),sourceId.size())+"#"+std::to_string(materials_.size());
            if(source.contains("extras")&&source.at("extras").is_object()){
                const auto& extras=source.at("extras");
                m.jelly=extras.contains("engineShadingModel")&&extras.at("engineShadingModel")=="Jelly";
            }
            m.name=source.value("name","GLB Material");m.doubleSided=source.value("doubleSided",false);
            const auto alpha=source.value("alphaMode","OPAQUE");if(alpha!="OPAQUE"&&alpha!="MASK"&&alpha!="BLEND")throw std::runtime_error("GLB: invalid alpha mode.");
            m.alphaMode=alpha=="MASK"?1:alpha=="BLEND"?2:0;m.alphaCutoff=source.value("alphaCutoff",.5f);
            const auto pbr=source.value("pbrMetallicRoughness",Json::object());auto color=pbr.value("baseColorFactor",std::vector<float>{1,1,1,1});
            if(color.size()!=4)throw std::runtime_error("GLB invalid base color.");colors_.push_back(srgb({color[0],color[1],color[2]}));m.opacity=color[3];
            m.metallic=pbr.value("metallicFactor",1.f);m.roughness=pbr.value("roughnessFactor",1.f);
            texture(pbr.value("baseColorTexture",Json::object()),m,0);
            texture(pbr.value("metallicRoughnessTexture",Json::object()),m,2);m.images[3]=m.images[2];m.mappings[3]=m.mappings[2];m.metallicChannel=2;m.roughnessChannel=1;
            const auto normal=source.value("normalTexture",Json::object());texture(normal,m,1);m.normalScale=normal.value("scale",1.f);
            const auto ao=source.value("occlusionTexture",Json::object());texture(ao,m,4);m.aoStrength=ao.value("strength",1.f);
            texture(source.value("emissiveTexture",Json::object()),m,5);auto emission=source.value("emissiveFactor",std::vector<float>{0,0,0});
            if(emission.size()!=3)throw std::runtime_error("GLB invalid emission.");m.emissiveColor=srgb({emission[0],emission[1],emission[2]});m.emissiveStrength=1;
            const auto extensions=source.value("extensions",Json::object());
            const auto scalar=[&](const Json& e,const char* key,float fallback){const float value=e.value(key,fallback);if(!std::isfinite(value)||value<0)throw std::runtime_error(std::string("GLB: invalid material parameter ")+key);return value;};
            const auto colorValue=[&](const Json& e,const char* key,glm::vec3 fallback){auto v=e.value(key,std::vector<float>{fallback.x,fallback.y,fallback.z});if(v.size()!=3)throw std::runtime_error("GLB: invalid extension color.");for(float x:v)if(!std::isfinite(x)||x<0)throw std::runtime_error("GLB: invalid extension color.");return glm::vec3(v[0],v[1],v[2]);};
            auto e=extensions.value("KHR_materials_clearcoat",Json::object());m.clearcoat=scalar(e,"clearcoatFactor",0);m.clearcoatRoughness=scalar(e,"clearcoatRoughnessFactor",0);texture(e.value("clearcoatTexture",Json::object()),m,6);texture(e.value("clearcoatRoughnessTexture",Json::object()),m,7);texture(e.value("clearcoatNormalTexture",Json::object()),m,8);m.clearcoatNormalScale=e.value("clearcoatNormalTexture",Json::object()).value("scale",1.f);
            e=extensions.value("KHR_materials_sheen",Json::object());m.sheenColor=colorValue(e,"sheenColorFactor",glm::vec3(0));m.sheenRoughness=scalar(e,"sheenRoughnessFactor",0);texture(e.value("sheenColorTexture",Json::object()),m,9);texture(e.value("sheenRoughnessTexture",Json::object()),m,10);
            e=extensions.value("KHR_materials_specular",Json::object());m.specularFactor=scalar(e,"specularFactor",1);m.specularColor=colorValue(e,"specularColorFactor",glm::vec3(1));texture(e.value("specularTexture",Json::object()),m,11);texture(e.value("specularColorTexture",Json::object()),m,12);
            e=extensions.value("KHR_materials_anisotropy",Json::object());m.anisotropy=scalar(e,"anisotropyStrength",0);m.anisotropyRotation=e.value("anisotropyRotation",0.f);texture(e.value("anisotropyTexture",Json::object()),m,13);
            e=extensions.value("KHR_materials_iridescence",Json::object());m.iridescence=scalar(e,"iridescenceFactor",0);m.iridescenceIor=scalar(e,"iridescenceIor",1.3f);m.iridescenceThicknessMin=scalar(e,"iridescenceThicknessMinimum",100);m.iridescenceThicknessMax=scalar(e,"iridescenceThicknessMaximum",400);texture(e.value("iridescenceTexture",Json::object()),m,14);texture(e.value("iridescenceThicknessTexture",Json::object()),m,15);
            e=extensions.value("KHR_materials_transmission",Json::object());m.transmission=scalar(e,"transmissionFactor",0);texture(e.value("transmissionTexture",Json::object()),m,16);
            e=extensions.value("KHR_materials_volume",Json::object());m.thickness=scalar(e,"thicknessFactor",0);m.attenuationDistance=scalar(e,"attenuationDistance",0);m.attenuationColor=colorValue(e,"attenuationColor",glm::vec3(1));texture(e.value("thicknessTexture",Json::object()),m,17);
            if(extensions.contains("KHR_materials_volume_scatter")) {
                e=extensions.at("KHR_materials_volume_scatter");m.volumeScatter=1;
                m.multiscatterColor=colorValue(e,e.contains("multiscatterColor")?"multiscatterColor":"multiscatterColorFactor",glm::vec3(0));
                m.multiscatterColor=glm::clamp(m.multiscatterColor,glm::vec3(0),glm::vec3(1));
                m.scatterAnisotropy=e.value("scatterAnisotropy",0.f);
                if(!std::isfinite(m.scatterAnisotropy)||std::abs(m.scatterAnisotropy)>1)throw std::runtime_error("GLB: invalid scatter anisotropy.");
                m.scatterAnisotropy=std::clamp(m.scatterAnisotropy,-.9f,.9f);
            }
            m.ior=scalar(extensions.value("KHR_materials_ior",Json::object()),"ior",1.5f);m.dispersion=scalar(extensions.value("KHR_materials_dispersion",Json::object()),"dispersion",0);
            e=extensions.value("KHR_materials_diffuse_transmission",Json::object());m.diffuseTransmission=scalar(e,"diffuseTransmissionFactor",0);m.diffuseTransmissionColor=colorValue(e,"diffuseTransmissionColorFactor",glm::vec3(1));texture(e.value("diffuseTransmissionTexture",Json::object()),m,18);texture(e.value("diffuseTransmissionColorTexture",Json::object()),m,19);
            e=extensions.value("KHR_materials_retroreflection",Json::object());m.retroreflection=scalar(e,"retroreflectionFactor",0);texture(e.value("retroreflectionTexture",Json::object()),m,20);
            m.emissiveStrength=scalar(extensions.value("KHR_materials_emissive_strength",Json::object()),"emissiveStrength",1);m.unlit=extensions.contains("KHR_materials_unlit");
            materials_.push_back(std::move(m));
        }
        for(const auto& animation:document_.value("animations",Json::array()))for(const auto& channel:animation.value("channels",Json::array())) {
            const auto target=channel.value("target",Json::object());const auto extension=target.value("extensions",Json::object()).value("KHR_animation_pointer",Json::object());const auto pointer=extension.value("pointer",std::string{});
            if(!pointer.starts_with("/materials/")||!pointer.ends_with("/rotation"))continue;
            const auto separator=pointer.find('/',11);if(separator==std::string::npos)continue;const auto material=std::stoul(pointer.substr(11,separator-11));
            const int slot=pointer.find("/normalTexture/")!=std::string::npos?1:pointer.find("/thicknessTexture/")!=std::string::npos?17:-1;if(slot<0)continue;
            const auto& sampler=animation.at("samplers").at(channel.at("sampler").get<std::size_t>());if(sampler.value("interpolation","LINEAR")!="LINEAR")throw std::runtime_error("GLB: unsupported material animation interpolation.");
            auto track=std::make_shared<TextureRotationAnimation>();track->times=floats(sampler.at("input"),1);track->values=floats(sampler.at("output"),1);if(track->times.empty()||track->times.size()!=track->values.size()||!std::is_sorted(track->times.begin(),track->times.end()))throw std::runtime_error("GLB: invalid material animation.");materials_.at(material).mappings.at(slot).animation=std::move(track);
        }
        ModelData result;result.animation=readAnimations();std::vector<bool> visiting(document_.at("nodes").size());
        std::function<void(std::size_t,glm::mat4,int,bool)> visit=[&](std::size_t id,glm::mat4 parent,int owner,bool collisionParent){
            if(id>=visiting.size()||visiting[id])throw std::runtime_error("GLB cyclic/duplicate node.");visiting[id]=true;
            const auto& node=document_.at("nodes").at(id);glm::mat4 local{1};
            if(node.contains("matrix")){auto v=node.at("matrix").get<std::vector<float>>();if(v.size()!=16)throw std::runtime_error("Invalid GLB matrix.");std::memcpy(&local[0][0],v.data(),64);}
            else {auto t=node.value("translation",std::vector<float>{0,0,0}),q=node.value("rotation",std::vector<float>{0,0,0,1}),scale=node.value("scale",std::vector<float>{1,1,1});
                if(t.size()!=3||q.size()!=4||scale.size()!=3)throw std::runtime_error("Invalid GLB transform.");local=glm::translate(glm::mat4{1},glm::vec3(t[0],t[1],t[2]))*glm::mat4_cast(glm::quat(q[3],q[0],q[1],q[2]));local=glm::scale(local,glm::vec3(scale[0],scale[1],scale[2]));}
            const auto world=parent*local;
            auto basis=glm::mat3(world);
            for(int axis=0;axis<3;++axis) {
                const float length=glm::length(basis[axis]);
                if(!std::isfinite(length)||length<=0)throw std::runtime_error("Singular GLB node transform.");
                basis[axis]/=length;
            }
            if(std::abs(glm::determinant(basis))<1e-8)throw std::runtime_error("Singular GLB node transform.");
            const auto lightExtension=node.value("extensions",Json::object()).value("KHR_lights_punctual",Json::object());
            if(lightExtension.contains("light")) {
                const auto& source=document_.at("extensions").at("KHR_lights_punctual").at("lights").at(lightExtension.at("light").get<std::size_t>());
                ImportedLight light;light.type=source.at("type").get<std::string>();
                if(light.type!="point"&&light.type!="spot"&&light.type!="directional")throw std::runtime_error("GLB: invalid light type.");
                light.name=node.value("name",source.value("name",light.type=="point"?std::string("PointLight"):light.type=="spot"?std::string("SpotLight"):std::string("DirectionalLight")));
                light.transform=world;light.intensity=source.value("intensity",1.f);
                const auto color=source.value("color",std::vector<float>{1,1,1});
                if(color.size()!=3)throw std::runtime_error("GLB: invalid light color.");
                light.color={color[0],color[1],color[2]};light.unlimitedRange=!source.contains("range");light.range=source.value("range",10.f);
                const auto spot=source.value("spot",Json::object());light.innerDegrees=glm::degrees(spot.value("innerConeAngle",0.f));light.outerDegrees=glm::degrees(spot.value("outerConeAngle",glm::pi<float>()/4.f));
                if(!std::isfinite(light.intensity)||light.intensity<0||!std::isfinite(light.range)||light.range<=0||
                   !std::isfinite(light.innerDegrees)||!std::isfinite(light.outerDegrees)||light.innerDegrees<0||light.innerDegrees>=light.outerDegrees||light.outerDegrees>90||
                   !std::isfinite(light.color.x)||!std::isfinite(light.color.y)||!std::isfinite(light.color.z)||glm::any(glm::lessThan(light.color,glm::vec3(0))))throw std::runtime_error("GLB: invalid light parameters.");
                if(light.type!="directional")result.lights.push_back(std::move(light));
            }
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
                    if(primitive.value("mode",4)!=4)throw std::runtime_error("GLB requires triangles.");
                    if(primitive.contains("extensions"))for(auto it=primitive.at("extensions").begin();it!=primitive.at("extensions").end();++it)if(it.key()!="KHR_materials_variants")throw std::runtime_error("GLB requires uncompressed triangles.");
                    const auto& attributes=primitive.at("attributes");auto positions=floats(attributes.at("POSITION"),3);auto normals=attributes.contains("NORMAL")?floats(attributes.at("NORMAL"),3):std::vector<float>(positions.size(),0);
                    const auto count=positions.size()/3;
                    const auto optional=[&](const char* key,int components){auto v=attributes.contains(key)?floats(attributes.at(key),components):std::vector<float>(count*components,0);if(v.size()!=count*components)throw std::runtime_error("GLB vertex attribute count mismatch.");return v;};
                    auto uv=optional("TEXCOORD_0",2),uv1=optional("TEXCOORD_1",2),uv2=optional("TEXCOORD_2",2),tangent=optional("TANGENT",4);
                    std::vector<float> color;int colorComponents=4;if(attributes.contains("COLOR_0")){const auto& accessor=document_.at("accessors").at(attributes.at("COLOR_0").get<std::size_t>());colorComponents=accessor.at("type")=="VEC3"?3:4;color=floats(attributes.at("COLOR_0"),colorComponents);if(color.size()!=count*colorComponents)throw std::runtime_error("GLB vertex color count mismatch.");}
                    if(normals.size()!=positions.size())throw std::runtime_error("GLB normal count mismatch.");
                    if(attributes.contains("JOINTS_1")||attributes.contains("WEIGHTS_1"))throw std::runtime_error("GLB: more than four joint influences are not supported.");
                    const int skin=node.value("skin",-1);std::vector<float> joints,weights;
                    if(skin>=0){if(!result.animation||static_cast<std::size_t>(skin)>=result.animation->skins.size())throw std::runtime_error("GLB: invalid skin reference.");joints=floats(attributes.at("JOINTS_0"),4);weights=floats(attributes.at("WEIGHTS_0"),4);if(joints.size()!=count*4||weights.size()!=count*4)throw std::runtime_error("GLB: skin vertex count mismatch.");
                        for(std::size_t i=0;i<count;++i){float total=0;for(int j=0;j<4;++j){const auto id=joints[i*4+j];if(id<0||id!=std::floor(id)||id>=result.animation->skins[skin].joints.size()||weights[i*4+j]<0)throw std::runtime_error("GLB: invalid skin influence.");total+=weights[i*4+j];}if(total<=0)throw std::runtime_error("GLB: zero skin weight.");for(int j=0;j<4;++j)weights[i*4+j]/=total;}}
                    auto mesh=std::make_shared<ModelData>();for(std::size_t i=0;i<count;++i){Vertex v;v.position={positions[i*3],positions[i*3+1],positions[i*3+2]};v.normal={normals[i*3],normals[i*3+1],normals[i*3+2]};v.texCoord={uv[i*2],uv[i*2+1]};v.texCoord1={uv1[i*2],uv1[i*2+1]};v.texCoord2={uv2[i*2],uv2[i*2+1]};v.tangent={tangent[i*4],tangent[i*4+1],tangent[i*4+2],tangent[i*4+3]};if(!color.empty())v.color={color[i*colorComponents],color[i*colorComponents+1],color[i*colorComponents+2],colorComponents==4?color[i*colorComponents+3]:1.f};if(skin>=0){for(int j=0;j<4;++j){v.joints[j]=joints[i*4+j];v.weights[j]=weights[i*4+j];}}mesh->vertices.push_back(v);}
                    if(primitive.contains("indices"))mesh->indices=indices(primitive.at("indices"),mesh->vertices.size());else {if(count%3)throw std::runtime_error("GLB invalid triangle count.");for(std::size_t i=0;i<count;++i)mesh->indices.push_back(static_cast<std::uint32_t>(i));}
                    if(!attributes.contains("NORMAL")){for(std::size_t i=0;i<mesh->indices.size();i+=3){const auto a=mesh->indices[i],b=mesh->indices[i+1],c=mesh->indices[i+2];const auto normal=glm::cross(mesh->vertices[b].position-mesh->vertices[a].position,mesh->vertices[c].position-mesh->vertices[a].position);mesh->vertices[a].normal+=normal;mesh->vertices[b].normal+=normal;mesh->vertices[c].normal+=normal;}for(auto& v:mesh->vertices)v.normal=glm::dot(v.normal,v.normal)>1e-12f?glm::normalize(v.normal):glm::vec3(0,1,0);}
                    const auto material=primitive.at("material").get<std::size_t>();
                    result.parts.push_back({mesh,materials_.at(material),colors_.at(material),world,index});
                    result.parts.back().sourceNode=id;result.parts.back().skin=skin;
                    const auto variants=primitive.value("extensions",Json::object()).value("KHR_materials_variants",Json::object());
                    for(const auto& mapping:variants.value("mappings",Json::array()))for(const auto& variant:mapping.at("variants")){const auto name=document_.at("extensions").at("KHR_materials_variants").at("variants").at(variant.get<std::size_t>()).at("name").get<std::string>();const auto mat=mapping.at("material").get<std::size_t>();result.parts.back().variants.push_back({name,materials_.at(mat),colors_.at(mat)});}append(*n.mesh,*mesh,glm::mat4{1});append(result,*mesh,world);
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
