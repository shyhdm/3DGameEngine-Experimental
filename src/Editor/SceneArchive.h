#pragma once
#include "Editor/SceneArchiveCodec.h"
#include "Rendering/TerrainSurfaceLibrary.h"
#include <set>
#include <chrono>

namespace engine {
// Edit-time signatures visit only small values and immutable resource identities.
// This avoids rebuilding a large JSON document while the viewport is running.
namespace document_detail {
class Signature final {
    std::uint64_t value_=1469598103934665603ull;
    void mix(std::uint64_t v){value_^=v;value_*=1099511628211ull;}
public:
    std::string result()const{return std::to_string(value_);}
    template<class T> void add(const T& value){
        if constexpr(std::is_arithmetic_v<T>)mix(std::hash<T>{}(value));
        else if constexpr(std::is_enum_v<T>)add(static_cast<std::underlying_type_t<T>>(value));
        else if constexpr(std::is_same_v<T,std::string>){mix(value.size());mix(std::hash<std::string>{}(value));}
        else if constexpr(std::is_same_v<T,std::filesystem::path>){const auto text=value.generic_u8string();mix(text.size());mix(std::hash<std::u8string>{}(text));}
        else if constexpr(Glm<T>::value){for(int i=0;i<Glm<T>::count;++i)add(value[i]);}
        else if constexpr(Shared<T>::value)add(reinterpret_cast<std::uintptr_t>(value.get()));
        else if constexpr(Optional<T>::value){add(bool(value));if(value)add(*value);}
        else if constexpr(requires{Fields<T>::visit(const_cast<T&>(value),[](const char*,auto&){});})Fields<T>::visit(const_cast<T&>(value),[&](const char*,auto& member){add(member);});
        else if constexpr(requires{value.first;value.second;}){add(value.first);add(value.second);}
        else if constexpr(requires{value.size();value.begin();}){add(value.size());for(const auto& member:value)add(member);}
        else static_assert(sizeof(T)==0,"Missing scene signature field");
    }
};
}
class SceneArchive final {
public:
    using Json=nlohmann::json;
    static void identify(Scene& scene){std::size_t index=0;for(const auto& object:scene.objects()){if(object->persistentId.empty()||object->persistentId.starts_with("instance:"))object->persistentId="script:"+std::to_string(index);++index;}}
    static void identifyNew(Scene& scene){
        static std::uint64_t serial=0;
        for(const auto& object:scene.objects())if(object->persistentId.empty())object->persistentId="instance:"+std::to_string(std::chrono::system_clock::now().time_since_epoch().count())+":"+std::to_string(++serial);
    }
    static Json surfaces(){Json values=Json::array();for(const auto& s:TerrainSurfaceLibrary::instance().surfaces)values.push_back({{"id",s.id},{"tile",s.tileMeters},{"height",s.heightMeters},{"roughnessScale",s.roughnessScale},{"roughnessOffset",s.roughnessOffset},{"normalStrength",s.normalStrength},{"pom",s.pom}});return values;}
    static void restoreSurfaces(const Json& values){for(const auto& v:values)for(auto& s:TerrainSurfaceLibrary::instance().surfaces)if(s.id==v.at("id").get<std::string>()){s.tileMeters=v.at("tile");s.heightMeters=v.at("height");s.roughnessScale=v.at("roughnessScale");s.roughnessOffset=v.at("roughnessOffset");s.normalStrength=v.at("normalStrength");s.pom=v.at("pom");}}
    static void resetSurfaceDefaults(){static const auto defaults=surfaces();restoreSurfaces(defaults);}
    static Json capture(Scene& scene){
        identifyNew(scene);SceneArchiveCodec codec(scene.editorPhysicsWorld());Json values=Json::array();std::size_t index=0;
        for(const auto& object:scene.objects())values.push_back(codec.encode(EditorState::object(*object,index++)));
        const auto selected=EditorState::selection(scene);const auto valid=[&](Object::Id id){return scene.findObject(id)?id:Object::Id(0);};return {{"version",1},{"objects",std::move(values)},{"activeCamera",selected.activeCamera},{"activeLight",selected.activeLight},{"defaults",{valid(selected.defaults.first),valid(selected.defaults.second)}},{"renderOverrides",scene.renderOverrides()},{"surfaces",surfaces()}};
    }
    static void restore(Scene& scene,const Json& document,const std::filesystem::path& directory={}){
        if(document.at("version")!=1||!document.at("objects").is_array())throw std::runtime_error("Unsupported scene instance format.");
        identify(scene);std::unordered_map<std::string,Object::Id> existing;
        for(const auto& o:scene.objects())if(!existing.emplace(o->persistentId,o->id()).second)throw std::runtime_error("Duplicate scene instance ID.");
        SceneArchiveCodec codec(scene.editorPhysicsWorld(),directory);std::vector<EditorState::ObjectData> objects;std::unordered_map<Object::Id,Object::Id> ids;std::set<std::string> keys;
        for(const auto& value:document.at("objects")){
            auto resolved=value;
            if(value.contains("terrainFile")){
                const auto relative=std::filesystem::u8path(value.at("terrainFile").get<std::string>());
                if(directory.empty()||relative.is_absolute()||relative.has_root_name())throw std::runtime_error("Invalid terrain instance file.");
                const auto file=directory/relative;SceneDataFiles::check(file,directory);
                const auto terrain=Json::parse(SceneDataFiles::read(file));
                if(terrain.at("version")!=1||terrain.at("instanceId")!=value.at("persistentId"))throw std::runtime_error("Terrain instance ID mismatch.");
                for(const char* field:{"terrain","terrainDefinition"})if(terrain.contains(field))resolved.at("mesh")[field]=terrain.at(field);
            }
            auto data=codec.decode<EditorState::ObjectData>(resolved);
            if(data.persistentId.empty()||!keys.insert(data.persistentId).second)throw std::runtime_error("Duplicate or missing saved instance ID.");
            Object::Id id;if(auto found=existing.find(data.persistentId);found!=existing.end())id=found->second;else{Object temporary;id=temporary.id();}
            if(!ids.emplace(data.id,id).second)throw std::runtime_error("Duplicate scene object reference.");objects.push_back(std::move(data));
        }
        const auto remap=[&](Object::Id id){if(!id)return Object::Id(0);auto it=ids.find(id);if(it==ids.end())throw std::runtime_error("Unresolved scene instance reference.");return it->second;};
        for(auto& data:objects){data.id=remap(data.id);data.parentId=remap(data.parentId);if(data.mesh)data.mesh->terrainOwner=remap(data.mesh->terrainOwner);}
        for(const auto& data:objects){std::set<Object::Id> ancestors;auto parent=data.parentId;while(parent){if(parent==data.id||!ancestors.insert(parent).second)throw std::runtime_error("Cyclic scene instance hierarchy.");auto found=std::find_if(objects.begin(),objects.end(),[&](const auto& entry){return entry.id==parent;});if(found==objects.end())throw std::runtime_error("Missing scene parent.");parent=found->parentId;}}
        // Validate references before replacing any object. Original Lua IDs remain valid for surviving instances.
        const auto camera=remap(document.at("activeCamera")),light=remap(document.at("activeLight"));const auto defaults=std::pair{remap(document.at("defaults").at(0)),remap(document.at("defaults").at(1))};
        std::vector<Object::Id> removed;for(const auto& o:scene.objects())if(!keys.contains(o->persistentId))removed.push_back(o->id());
        for(auto id:removed)scene.destroyObject(id);
        for(auto& data:objects)EditorState::restoreObject(scene,data.id,data);
        scene.restoreEditorDefaults(defaults);scene.setActiveCamera(camera);scene.setActiveLight(light);if(document.contains("renderOverrides"))scene.setRenderOverrides(document.at("renderOverrides"));
        else if(document.contains("settingsOverrides")){
            if(directory.empty()||document.at("settingsOverrides")!="settings-overrides.json")throw std::runtime_error("Invalid scene settings reference.");
            const auto file=directory/"settings-overrides.json";SceneDataFiles::check(file,directory);const auto settings=Json::parse(SceneDataFiles::read(file));
            if(settings.at("version")!=1)throw std::runtime_error("Unsupported scene settings version.");scene.setRenderOverrides(settings.at("render"));
        }else if(document.value("pomShadows",false))scene.setTerrainPomShadowsDefault(true);
        restoreSurfaces(document.at("surfaces"));
    }
    // No GPU readbacks or terrain-array traversal in the edit-time change detector.
    static std::string fingerprint(Scene& scene){
        identifyNew(scene);document_detail::Signature key;key.add(scene.objectCount());
        const auto soft=[&](const SoftBody& b){key.add(b.GetMass());key.add(b.IsStatic());key.add(b.GetBaseStiffness());key.add(b.GetPhysicalMaterial().getPoissons());key.add(b.GetActor().getLinearDamping());key.add(b.GetPhysicalMaterial().getDynamicFriction());key.add(b.GetPhysicalMaterial().getElasticityDamping());};
        for(const auto& ptr:scene.objects()){
            const auto& o=*ptr;key.add(o.persistentId);key.add(o.name);key.add(o.parentId());key.add(o.transform());key.add(o.multiSelectionDisabled());
            key.add(bool(o.camera));if(o.camera)key.add(*o.camera);key.add(bool(o.light));if(o.light)key.add(*o.light);key.add(bool(o.pointLight));if(o.pointLight)key.add(*o.pointLight);key.add(bool(o.spotLight));if(o.spotLight)key.add(*o.spotLight);
            key.add(bool(o.body));if(o.body){key.add(o.body->GetProperties());key.add(o.body->collisionSettings());}
            key.add(bool(o.meshRenderer));if(o.meshRenderer){const auto& m=*o.meshRenderer;key.add(m.model);key.add(m.modelLabel);key.add(m.color);key.add(m.surface);key.add(m.material);key.add(m.materialSlots);key.add(m.importedModel);key.add(m.animator);key.add(m.groundSlab);key.add(m.terrainEnabled);key.add(m.terrainLodEnabled);key.add(m.terrainLodStrength);key.add(m.terrainOwner);key.add(m.terrainDimensions);key.add(m.terrainDefinition);key.add(m.terrain&&!m.terrain->isGenerated()?reinterpret_cast<std::uintptr_t>(m.terrain.get()):std::uintptr_t(0));}
            key.add(bool(o.softBody));if(o.softBody)soft(*o.softBody);key.add(bool(o.assembly));
            if(o.assembly){key.add(o.assembly->parts().size());for(const auto& p:o.assembly->parts()){key.add(p.node);key.add(p.name);key.add(p.fixedParent);key.add(p.body->GetProperties());key.add(p.body->collisionSettings());key.add(p.meshTransform);key.add(p.restTransform);key.add(p.restRotation);key.add(p.hinge);key.add(p.restHinge);key.add(p.soft);if(p.softCache)soft(*p.softCache);if(p.joint){key.add(p.joint->lowerDegrees());key.add(p.joint->upperDegrees());}}}
        }
        for(const auto& s:TerrainSurfaceLibrary::instance().surfaces){key.add(s.id);key.add(s.tileMeters);key.add(s.heightMeters);key.add(s.roughnessScale);key.add(s.roughnessOffset);key.add(s.normalStrength);key.add(s.pom);}
        const auto selected=EditorState::selection(scene);key.add(selected.activeCamera);key.add(selected.activeLight);key.add(scene.renderOverrides().dump());return key.result();
    }
};
}
