#pragma once
#include "Editor/EditorState.h"
#include "Scene/TerrainDefinition.h"
#include "Editor/SceneDataFiles.h"
#include <unordered_map>
#include <typeindex>
#include <set>

namespace engine {
namespace document_detail {
template<class T> struct Fields;
template<> struct Fields<BatchGeneratorSettings> {template<class F> static void visit(BatchGeneratorSettings& v,F&& f){f("prefab",v.prefab);f("count",v.count);}};
template<> struct Fields<Transform> {template<class F> static void visit(Transform& v,F&& f){f("position",v.position);f("rotationDegrees",v.rotationDegrees);f("scale",v.scale);}};
template<> struct Fields<Vertex> {template<class F> static void visit(Vertex& v,F&& f){f("position",v.position);f("normal",v.normal);f("texCoord",v.texCoord);f("texCoord1",v.texCoord1);f("texCoord2",v.texCoord2);f("color",v.color);f("tangent",v.tangent);f("joints",v.joints);f("weights",v.weights);}};
template<> struct Fields<TextureRotationAnimation> {template<class F> static void visit(TextureRotationAnimation& v,F&& f){f("times",v.times);f("values",v.values);}};
template<> struct Fields<MaterialMapping> {template<class F> static void visit(MaterialMapping& v,F&& f){f("uv",v.uv);f("wrapS",v.wrapS);f("wrapT",v.wrapT);f("minFilter",v.minFilter);f("magFilter",v.magFilter);f("offset",v.offset);f("scale",v.scale);f("rotation",v.rotation);f("animation",v.animation);}};
template<> struct Fields<MaterialSettings> {template<class F> static void visit(MaterialSettings& v,F&& f){f("id",v.id);f("name",v.name);f("images",v.images);f("mappings",v.mappings);f("extraTextures",v.extraTextures);f("metallicChannel",v.metallicChannel);f("roughnessChannel",v.roughnessChannel);f("doubleSided",v.doubleSided);f("texture",v.texture);f("normalTexture",v.normalTexture);f("metallicTexture",v.metallicTexture);f("roughnessTexture",v.roughnessTexture);f("aoTexture",v.aoTexture);f("emissiveTexture",v.emissiveTexture);f("emissiveColor",v.emissiveColor);f("normalScale",v.normalScale);f("aoStrength",v.aoStrength);f("emissiveStrength",v.emissiveStrength);f("tiling",v.tiling);f("groundRepeatMeters",v.groundRepeatMeters);f("wettability",v.wettability);f("metallic",v.metallic);f("roughness",v.roughness);f("ambient",v.ambient);f("diffuse",v.diffuse);f("clearcoat",v.clearcoat);f("clearcoatRoughness",v.clearcoatRoughness);f("clearcoatNormalScale",v.clearcoatNormalScale);f("alphaMode",v.alphaMode);f("opacity",v.opacity);f("alphaCutoff",v.alphaCutoff);f("unlit",v.unlit);f("sheenColor",v.sheenColor);f("specularColor",v.specularColor);f("attenuationColor",v.attenuationColor);f("diffuseTransmissionColor",v.diffuseTransmissionColor);f("sheenRoughness",v.sheenRoughness);f("specularFactor",v.specularFactor);f("anisotropy",v.anisotropy);f("anisotropyRotation",v.anisotropyRotation);f("iridescence",v.iridescence);f("iridescenceIor",v.iridescenceIor);f("iridescenceThicknessMin",v.iridescenceThicknessMin);f("iridescenceThicknessMax",v.iridescenceThicknessMax);f("transmission",v.transmission);f("ior",v.ior);f("thickness",v.thickness);f("attenuationDistance",v.attenuationDistance);f("dispersion",v.dispersion);f("diffuseTransmission",v.diffuseTransmission);f("retroreflection",v.retroreflection);f("jelly",v.jelly);f("diamond",v.diamond);f("declaredEffects",v.declaredEffects);f("volumeScatter",v.volumeScatter);f("scatterAnisotropy",v.scatterAnisotropy);f("multiscatterColor",v.multiscatterColor);}};
template<> struct Fields<MaterialSlot> {template<class F> static void visit(MaterialSlot& v,F&& f){f("material",v.material);f("color",v.color);f("surface",v.surface);}};
template<> struct Fields<AnimationNode> {template<class F> static void visit(AnimationNode& v,F&& f){f("parent",v.parent);f("translation",v.translation);f("scale",v.scale);f("rotation",v.rotation);f("rest",v.rest);f("matrix",v.matrix);}};
template<> struct Fields<AnimationSkin> {template<class F> static void visit(AnimationSkin& v,F&& f){f("joints",v.joints);f("inverseBind",v.inverseBind);}};
template<> struct Fields<AnimationTrack> {template<class F> static void visit(AnimationTrack& v,F&& f){f("path",v.path);f("node",v.node);f("interpolation",v.interpolation);f("times",v.times);f("values",v.values);}};
template<> struct Fields<AnimationClip> {template<class F> static void visit(AnimationClip& v,F&& f){f("name",v.name);f("duration",v.duration);f("tracks",v.tracks);}};
template<> struct Fields<AnimationData> {template<class F> static void visit(AnimationData& v,F&& f){f("nodes",v.nodes);f("skins",v.skins);f("clips",v.clips);}};
template<> struct Fields<AnimatorSettings> {template<class F> static void visit(AnimatorSettings& v,F&& f){f("clip",v.clip);f("playing",v.playing);f("loop",v.loop);f("speed",v.speed);f("seek",v.seek);f("seekSerial",v.seekSerial);}};
template<> struct Fields<ImportedMaterialVariant> {template<class F> static void visit(ImportedMaterialVariant& v,F&& f){f("name",v.name);f("material",v.material);f("color",v.color);}};
template<> struct Fields<ImportedPart> {template<class F> static void visit(ImportedPart& v,F&& f){f("mesh",v.mesh);f("material",v.material);f("color",v.color);f("transform",v.transform);f("node",v.node);f("sourceNode",v.sourceNode);f("skin",v.skin);f("variants",v.variants);}};
template<> struct Fields<ImportedNode> {template<class F> static void visit(ImportedNode& v,F&& f){f("collisionHulls",v.collisionHulls);f("name",v.name);f("mesh",v.mesh);f("transform",v.transform);f("extras",v.extras);}};
template<> struct Fields<ImportedLight> {template<class F> static void visit(ImportedLight& v,F&& f){f("name",v.name);f("type",v.type);f("transform",v.transform);f("color",v.color);f("intensity",v.intensity);f("range",v.range);f("innerDegrees",v.innerDegrees);f("outerDegrees",v.outerDegrees);f("unlimitedRange",v.unlimitedRange);}};
template<> struct Fields<ModelData> {template<class F> static void visit(ModelData& v,F&& f){f("animation",v.animation);f("animationTransform",v.animationTransform);f("jointPalette",v.jointPalette);f("parts",v.parts);f("nodes",v.nodes);f("lights",v.lights);f("vertices",v.vertices);f("indices",v.indices);}};
template<> struct Fields<TerrainData> {template<class F> static void visit(TerrainData& v,F&& f){f("resolution",v.resolution);f("skirtDepth",v.skirtDepth);f("lodRangeScale",v.lodRangeScale);f("lodMorphStart",v.lodMorphStart);f("lodEdgeScale",v.lodEdgeScale);f("visibleBounds",v.visibleBounds);f("heights",v.heights);f("colors",v.colors);f("surfaces",v.surfaces);f("surfaceMask",v.surfaceMask);}};
template<> struct Fields<TerrainDefinition> {template<class F> static void visit(TerrainDefinition& v,F&& f){f("tileSize",v.tileSize);f("loadRadius",v.loadRadius);f("lodScale",v.lodScale);f("groundDepth",v.groundDepth);f("resolution",v.resolution);f("baseSurfaceLayer",v.baseSurfaceLayer);f("center",v.center);f("seedDimensions",v.seedDimensions);f("seed",v.seed);f("generator",v.generator);}};
template<> struct Fields<MeshRenderer> {template<class F> static void visit(MeshRenderer& v,F&& f){f("terrainDefinition",v.terrainDefinition);f("model",v.model);f("color",v.color);f("surface",v.surface);f("material",v.material);f("modelLabel",v.modelLabel);f("terrainSourceFile",v.terrainSourceFile);{auto source=v.roadSource?v.roadSource:v.importedModel;f("importedModel",source);if(source!=v.roadSource&&source!=v.importedModel){v.importedModel=std::move(source);v.roadSource.reset();v.roadDerived.reset();v.roadScale=glm::vec3(0);}}f("materialSlots",v.materialSlots);f("groundSlab",v.groundSlab);f("terrainEnabled",v.terrainEnabled);f("terrainLodEnabled",v.terrainLodEnabled);f("terrainLodStrength",v.terrainLodStrength);f("terrainOwner",v.terrainOwner);f("terrainDimensions",v.terrainDimensions);f("terrain",v.terrain);f("animator",v.animator);}};
template<> struct Fields<SceneCamera> {template<class F> static void visit(SceneCamera& v,F&& f){f("position",v.position);f("yaw",v.yaw);f("pitch",v.pitch);f("roll",v.roll);f("fieldOfView",v.fieldOfView);f("nearPlane",v.nearPlane);f("farPlane",v.farPlane);f("moveSpeed",v.moveSpeed);f("fastMultiplier",v.fastMultiplier);f("mouseSensitivity",v.mouseSensitivity);f("debugGrid",v.debugGrid);}};
template<> struct Fields<DirectionalLight> {template<class F> static void visit(DirectionalLight& v,F&& f){f("azimuth",v.azimuth);f("elevation",v.elevation);f("color",v.color);f("intensity",v.intensity);f("angularDiameter",v.angularDiameter);}};
template<> struct Fields<PointLight> {template<class F> static void visit(PointLight& v,F&& f){f("color",v.color);f("intensity",v.intensity);f("range",v.range);f("radius",v.radius);f("enabled",v.enabled);f("debugGrid",v.debugGrid);f("unlimitedRange",v.unlimitedRange);}};
template<> struct Fields<SpotLight> {template<class F> static void visit(SpotLight& v,F&& f){f("color",v.color);f("intensity",v.intensity);f("range",v.range);f("radius",v.radius);f("enabled",v.enabled);f("debugGrid",v.debugGrid);f("unlimitedRange",v.unlimitedRange);f("innerDegrees",v.innerDegrees);f("outerDegrees",v.outerDegrees);}};
template<> struct Fields<CollisionSettings> {template<class F> static void visit(CollisionSettings& v,F&& f){f("mode",v.mode);f("maxHulls",v.maxHulls);f("quality",v.quality);f("maxVertices",v.maxVertices);}};
template<> struct Fields<RigidBodyDesc> {template<class F> static void visit(RigidBodyDesc& v,F&& f){f("shape",v.shape);f("position",v.position);f("rotation",v.rotation);f("size",v.size);f("collisionOffset",v.collisionOffset);f("density",v.density);f("staticFriction",v.staticFriction);f("dynamicFriction",v.dynamicFriction);f("restitution",v.restitution);f("isStatic",v.isStatic);f("collisionVertices",v.collisionVertices);f("collisionIndices",v.collisionIndices);f("generation",v.generation);f("generatedHulls",v.generatedHulls);f("authoredHulls",v.authoredHulls);f("triangleCollision",v.triangleCollision);f("terrain",v.terrain);f("primitiveCollision",v.primitiveCollision);f("collisionFamily",v.collisionFamily);f("excludeFamilyContacts",v.excludeFamilyContacts);f("createCollisionShape",v.createCollisionShape);f("collisionMaxVertices",v.collisionMaxVertices);f("collisionGPUData",v.collisionGPUData);}};
template<> struct Fields<RigidBody::Properties> {template<class F> static void visit(RigidBody::Properties& v,F&& f){f("position",v.position);f("rotationDegrees",v.rotationDegrees);f("scale",v.scale);f("velocity",v.velocity);f("angularVelocity",v.angularVelocity);f("mass",v.mass);f("staticFriction",v.staticFriction);f("dynamicFriction",v.dynamicFriction);f("restitution",v.restitution);f("linearDamping",v.linearDamping);f("angularDamping",v.angularDamping);f("isStatic",v.isStatic);f("sleeping",v.sleeping);}};
template<> struct Fields<HingeFrame> {template<class F> static void visit(HingeFrame& v,F&& f){f("position",v.position);f("axis",v.axis);f("reference",v.reference);}};
template<> struct Fields<HingeJointDesc> {template<class F> static void visit(HingeJointDesc& v,F&& f){f("parent",v.parent);f("child",v.child);f("lowerDegrees",v.lowerDegrees);f("upperDegrees",v.upperDegrees);f("connectedCollision",v.connectedCollision);}};
template<> struct Fields<physx::PxVec3> {template<class F> static void visit(physx::PxVec3& v,F&& f){f("x",v.x);f("y",v.y);f("z",v.z);}};
template<> struct Fields<physx::PxVec4> {template<class F> static void visit(physx::PxVec4& v,F&& f){f("x",v.x);f("y",v.y);f("z",v.z);f("w",v.w);}};
template<> struct Fields<physx::PxQuat> {template<class F> static void visit(physx::PxQuat& v,F&& f){f("x",v.x);f("y",v.y);f("z",v.z);f("w",v.w);}};
template<> struct Fields<physx::PxTransform> {template<class F> static void visit(physx::PxTransform& v,F&& f){f("p",v.p);f("q",v.q);}};
template<> struct Fields<SoftBody::CenterAnchor> {template<class F> static void visit(SoftBody::CenterAnchor& v,F&& f){f("tetrahedron",v.tetrahedron);f("target",v.target);}};
template<> struct Fields<SoftBody::Snapshot> {template<class F> static void visit(SoftBody::Snapshot& v,F&& f){f("simulation",v.simulation);f("velocity",v.velocity);f("collision",v.collision);f("rest",v.rest);f("rotation",v.rotation);f("scale",v.scale);f("mass",v.mass);f("stiffness",v.stiffness);f("poisson",v.poisson);f("linearDamping",v.linearDamping);f("dynamicFriction",v.dynamicFriction);f("elasticityDamping",v.elasticityDamping);f("isStatic",v.isStatic);f("centerAnchors",v.centerAnchors);f("hingeFrames",v.hingeFrames);f("rigidCoords",v.rigidCoords);f("rigidFrames",v.rigidFrames);f("hingeLimits",v.hingeLimits);f("fitPose",v.fitPose);}};
template<> struct Fields<EditorState::Body> {template<class F> static void visit(EditorState::Body& v,F&& f){f("desc",v.desc);f("values",v.values);f("dynamicMemory",v.dynamicMemory);f("requested",v.requested);f("enabled",v.enabled);}};
template<> struct Fields<EditorState::Part> {template<class F> static void visit(EditorState::Part& v,F&& f){f("node",v.node);f("name",v.name);f("fixedParent",v.fixedParent);f("meshTransform",v.meshTransform);f("restTransform",v.restTransform);f("restRotation",v.restRotation);f("rigidBody",v.rigidBody);f("joint",v.joint);f("restHinge",v.restHinge);f("softCache",v.softCache);f("softRest",v.softRest);f("softState",v.softState);f("soft",v.soft);}};
template<> struct Fields<EditorState::Assembly> {template<class F> static void visit(EditorState::Assembly& v,F&& f){f("parts",v.parts);f("anchor",v.anchor);f("anchorState",v.anchorState);}};
template<> struct Fields<PlayerMotionState> {template<class F> static void visit(PlayerMotionState& v,F&& f){f("velocity",v.velocity);f("angularVelocity",v.angularVelocity);}};
template<> struct Fields<PlayerViewState> {template<class F> static void visit(PlayerViewState& v,F&& f){f("yaw",v.yaw);f("pitch",v.pitch);f("thirdPerson",v.thirdPerson);}};
template<> struct Fields<PlayerControllerSettings> {template<class F> static void visit(PlayerControllerSettings& v,F&& f){f("radius",v.radius);f("height",v.height);f("speed",v.speed);f("jumpHeight",v.jumpHeight);f("gravity",v.gravity);f("slopeLimit",v.slopeLimit);f("stepOffset",v.stepOffset);f("skinWidth",v.skinWidth);f("eyeHeight",v.eyeHeight);f("sensitivity",v.sensitivity);f("density",v.density);f("proxyScale",v.proxyScale);f("volumeGrowth",v.volumeGrowth);f("invisibleWallHeight",v.invisibleWallHeight);f("queryJumpHeight",v.queryJumpHeight);f("minMoveDistance",v.minMoveDistance);f("climbingMode",v.climbingMode);f("nonWalkableMode",v.nonWalkableMode);f("slopeLimitEnabled",v.slopeLimitEnabled);f("customGravityEnabled",v.customGravityEnabled);f("physicsMode",v.physicsMode);}};
template<> struct Fields<EditorState::ObjectData> {template<class F> static void visit(EditorState::ObjectData& v,F&& f){f("id",v.id);f("parentId",v.parentId);f("fixedBaseId",v.fixedBaseId);f("index",v.index);f("name",v.name);f("persistentId",v.persistentId);f("transform",v.transform);f("disableMultiSelection",v.disableMultiSelection);f("batchGenerator",v.batchGenerator);f("specialType",v.specialType);f("particleGenerator",v.particleGenerator);f("specialData",v.specialData);f("specialBox",v.specialBox);f("mesh",v.mesh);f("camera",v.camera);f("light",v.light);f("pointLight",v.pointLight);f("spotLight",v.spotLight);f("player",v.player);f("playerMotion",v.playerMotion);f("playerView",v.playerView);f("rigidBody",v.rigidBody);f("softBody",v.softBody);f("softSource",v.softSource);f("softSourceRenderer",v.softSourceRenderer);f("softSourceTransform",v.softSourceTransform);f("rigidSourceTransform",v.rigidSourceTransform);f("rigidParameters",v.rigidParameters);f("rigidCollision",v.rigidCollision);f("softRestState",v.softRestState);f("softSourceState",v.softSourceState);f("softState",v.softState);f("assembly",v.assembly);}};

template<class T> struct Shared:std::false_type{};
template<class T> struct Shared<std::shared_ptr<T>>:std::true_type {using Item=std::remove_const_t<T>;};
template<class T> struct Optional:std::false_type{};
template<class T> struct Optional<std::optional<T>>:std::true_type {using Item=T;};
template<class T> struct Samples:std::false_type{};
template<class T> struct Samples<TerrainSamples<T>>:std::true_type {using Item=T;};
template<class T> struct Glm:std::false_type{};
template<glm::length_t N,class T,glm::qualifier Q> struct Glm<glm::vec<N,T,Q>>:std::true_type{static constexpr int count=N;};
template<glm::length_t C,glm::length_t R,class T,glm::qualifier Q> struct Glm<glm::mat<C,R,T,Q>>:std::true_type{static constexpr int count=C;};
template<class T,glm::qualifier Q> struct Glm<glm::qua<T,Q>>:std::true_type{static constexpr int count=4;};
}
// Persistent values only. GPU objects, raw addresses, jobs and world ownership never enter the file.
class SceneArchiveCodec final {
public:
    using Json=nlohmann::json;
    explicit SceneArchiveCodec(PhysicsWorld* world=nullptr,std::filesystem::path directory={},const Json* tables=nullptr,bool tableEncoding=false):world_(world),tables_(tables),tableEncoding_(tableEncoding),directory_(std::move(directory)){}
    void setAssets(std::vector<Prefab> assets){assets_=std::move(assets);}
    void beginCapture(){for(const auto* pointer:volatileResources_)encoded_.erase(pointer);volatileResources_.clear();}
    void generatedTile(std::shared_ptr<const TerrainData> data,std::shared_ptr<const TerrainDefinition> definition,int x,int z){recipes_.insert_or_assign(data.get(),Recipe{std::move(definition),x,z});}
    void exportTables(Json& document){
        Json resources=Json::object(),materials=Json::object();
        const auto visit=[&](auto&& self,const Json& value)->void{
            if(value.is_object()){
                if(value.contains("ref")){const auto id=std::to_string(value.at("ref").get<std::size_t>());if(!resources.contains(id)){resources[id]=resources_.at(id);self(self,resources.at(id));}}
                if(value.contains("materialRef")){const auto id=std::to_string(value.at("materialRef").get<std::size_t>());if(!materials.contains(id)){materials[id]=materials_.at(id);self(self,materials.at(id));}}
            }
            if(value.is_object()||value.is_array())for(const auto& child:value)self(self,child);
        };
        visit(visit,document.at("objects"));document["version"]=2;document["resources"]=resources;document["materials"]=materials;
        resources_=std::move(resources);materials_=std::move(materials);
        std::erase_if(encoded_,[&](const auto& item){return !resources_.contains(std::to_string(item.second));});
        std::erase_if(owners_,[&](const auto& item){return !resources_.contains(std::to_string(item.first));});
        std::erase_if(recipes_,[&](const auto& item){return !encoded_.contains(item.first);});
        std::erase_if(terrainVersions_,[&](const auto& item){return !encoded_.contains(item.first);});
    }
    template<class T> Json encode(const T& value){Json j;transfer(const_cast<T&>(value),j,false);return j;}
    template<class T> T decode(const Json& input){T result{};auto j=input;transfer(result,j,true);return result;}
private:
    struct Recipe {std::shared_ptr<const TerrainDefinition> definition;int x,z;};
    std::optional<std::vector<Prefab>> assets_;
    PhysicsWorld* world_;
    const Json* tables_=nullptr;
    bool tableEncoding_=false;
    std::size_t nextResource_=0;
    std::set<const void*> volatileResources_;
    std::unordered_map<const void*,std::array<std::uint64_t,3>> terrainVersions_;
    Json resources_=Json::object(),materials_=Json::object();
    std::unordered_map<std::size_t,std::shared_ptr<const void>> owners_;
    std::unordered_map<const TerrainData*,Recipe> recipes_;
    std::filesystem::path directory_;
    std::vector<MaterialSettings> encodedMaterials_;
    std::unordered_map<std::size_t,MaterialSettings> decodedMaterials_;
    std::set<std::size_t> legacyMaterialRefs_;
    // Old archives can share a single glass resource between a gem and ordinary glass.
    // Upgrade only the mesh copy. An explicit false in new saves always wins.
    void migrateDiamond(MeshRenderer& mesh,const Json& encoded)const{
        auto& m=mesh.material;
        if(m.id!="material.glass.dispersive"||
           (mesh.modelLabel!="Models/BrilliantDiamond.obj"&&mesh.modelLabel!="Models/LowPolyDiamond.obj"))return;
        const bool legacy=encoded.contains("materialRef")?
            legacyMaterialRefs_.contains(encoded.at("materialRef").get<std::size_t>()):!encoded.contains("diamond");
        if(!legacy)return;
        m.id="material.diamond";
        m.name="钻石";
        m.diamond=true;
    }
    std::unordered_map<const void*,std::size_t> encoded_;
    std::unordered_map<std::size_t,std::pair<std::type_index,std::shared_ptr<void>>> decoded_;
    template<class T> void transfer(T& value,Json& j,bool read){
        using namespace document_detail;
        if constexpr(std::is_same_v<T,Json>){if(read)value=j;else j=value;}
        else if constexpr(std::is_same_v<T,std::filesystem::path>){if(read)value=std::filesystem::u8path(j.get<std::string>());else {const auto s=value.generic_u8string();j=std::string(reinterpret_cast<const char*>(s.data()),s.size());}}
        else if constexpr(std::is_arithmetic_v<T>||std::is_same_v<T,std::string>){if(read){value=j.get<T>();if constexpr(std::is_floating_point_v<T>)if(!std::isfinite(value))throw std::runtime_error("Non-finite saved scene property.");}else{if constexpr(std::is_floating_point_v<T>)if(!std::isfinite(value))throw std::runtime_error("Cannot save a non-finite scene property.");j=value;}}
        else if constexpr(std::is_enum_v<T>){int v=static_cast<int>(value);transfer(v,j,read);if(read)value=static_cast<T>(v);}
        else if constexpr(Glm<T>::value){if(!read)j=Json::array();else if(j.size()!=Glm<T>::count)throw std::runtime_error("Invalid scene vector.");for(int i=0;i<Glm<T>::count;++i){if(!read)j.push_back(nullptr);transfer(value[i],j.at(i),read);}}
        else if constexpr(std::is_same_v<T,MaterialSettings>){
            if(!read){
                const auto found=std::find(encodedMaterials_.begin(),encodedMaterials_.end(),value);
                const auto id=std::size_t(found-encodedMaterials_.begin())+1;j={{"materialRef",id}};
                if(found!=encodedMaterials_.end()){
                    if(!tableEncoding_||materials_.contains(std::to_string(id)))return;
                    j["value"]=Json::object();Fields<T>::visit(value,[&](const char* name,auto& member){transfer(member,j["value"][name],false);});materials_[std::to_string(id)]=std::move(j["value"]);j.erase("value");return;
                }
                encodedMaterials_.push_back(value);j["value"]=Json::object();
                Fields<T>::visit(value,[&](const char* name,auto& member){transfer(member,j["value"][name],false);});
                if(tableEncoding_){materials_[std::to_string(id)]=std::move(j["value"]);j.erase("value");}
            }else if(j.contains("materialRef")){
                const auto id=j.at("materialRef").get<std::size_t>();
                if(!j.contains("value")&&!decodedMaterials_.contains(id)&&tables_&&tables_->contains("materials"))j["value"]=tables_->at("materials").at(std::to_string(id));
                if(j.contains("value")){
                    if(!id||decodedMaterials_.contains(id))throw std::runtime_error("Duplicate scene material reference.");
                    if(!j.at("value").contains("diamond"))legacyMaterialRefs_.insert(id);
                    Fields<T>::visit(value,[&](const char* name,auto& member){if((std::string_view(name)=="jelly"||std::string_view(name)=="diamond"||std::string_view(name)=="declaredEffects"||std::string_view(name)=="groundRepeatMeters"||std::string_view(name)=="wettability")&&!j.at("value").contains(name))return;transfer(member,j.at("value").at(name),true);});decodedMaterials_.emplace(id,value);
                }else{const auto found=decodedMaterials_.find(id);if(found==decodedMaterials_.end())throw std::runtime_error("Missing scene material reference.");value=found->second;}
            }else Fields<T>::visit(value,[&](const char* name,auto& member){if((std::string_view(name)=="jelly"||std::string_view(name)=="diamond"||std::string_view(name)=="declaredEffects"||std::string_view(name)=="groundRepeatMeters"||std::string_view(name)=="wettability")&&!j.contains(name))return;transfer(member,j.at(name),true);}); // Legacy inline materials.
            if(read)value.migrateFabricShader();
        }
        else if constexpr(Optional<T>::value){if(read){if(j.is_null())value.reset();else{value.emplace();transfer(*value,j,true);}}else if(value)transfer(*value,j,false);else j=nullptr;}
        else if constexpr(Shared<T>::value){
            using Item=typename Shared<T>::Item;
            if(!read){
                if(!value){j=nullptr;return;}
                if(tableEncoding_){
                    if constexpr(std::is_same_v<Item,SoftBody>)volatileResources_.insert(value.get());
                    if constexpr(std::is_same_v<Item,TerrainData>){
                        const std::array<std::uint64_t,3> revision={value->heights.revision(),value->colors.revision(),value->surfaces.revision()};
                        if(const auto previous=terrainVersions_.find(value.get());previous!=terrainVersions_.end()&&previous->second!=revision)encoded_.erase(value.get());
                        terrainVersions_[value.get()]=revision;
                    }
                }
                const auto [it,added]=encoded_.try_emplace(value.get(),nextResource_+1);const auto id=it->second;j={{"ref",id}};if(!added)return;++nextResource_;
                const auto finish=[&]{if(tableEncoding_){resources_[std::to_string(id)]=j;owners_[id]=value;j={{"ref",id}};}};
                if constexpr(std::is_same_v<Item,ModelData>){for(const auto& prefab:(assets_?*assets_:Prefab::all()))if(prefab.imported.get()==value.get()){j["assetModel"]=prefab.templateId;finish();return;}}
                if constexpr(std::is_same_v<Item,std::vector<std::uint8_t>>){
                    for(const auto& prefab:(assets_?*assets_:Prefab::all())){
                        const auto match=[&](const MaterialSettings& material,int slot){for(std::size_t map=0;map<materialMapCount;++map)if(material.images[map].get()==value.get()){j["assetImage"]={prefab.templateId,slot,map};return true;}return false;};
                        if(match(prefab.material,-1)){finish();return;}for(std::size_t i=0;i<prefab.materialSlots.size();++i)if(match(prefab.materialSlots[i].material,int(i))){finish();return;}
                    }
                }
                if constexpr(std::is_same_v<Item,TerrainGenerator>){if(tableEncoding_&&!value->assetConfig_.is_null()){j["assetGenerator"]=value->assetConfig_;finish();return;}}
                if constexpr(std::is_same_v<Item,TerrainData>){
                    if(tableEncoding_)if(const auto recipe=recipes_.find(value.get());recipe!=recipes_.end()){
                        auto definition=recipe->second.definition;transfer(definition,j["generatedTerrain"]["definition"],false);
                        j["generatedTerrain"]["x"]=recipe->second.x;j["generatedTerrain"]["z"]=recipe->second.z;j["generatedTerrain"]["previewResolution"]=std::min(value->resolution,65);
                        Fields<TerrainData>::visit(const_cast<TerrainData&>(*value),[&](const char* name,auto& member){if(std::string_view(name)!="resolution"&&std::string_view(name)!="heights"&&std::string_view(name)!="colors"&&std::string_view(name)!="surfaces"&&std::string_view(name)!="surfaceMask")transfer(member,j["generatedTerrain"]["settings"][name],false);});
                        finish();return;
                    }
                }
                if constexpr(std::is_same_v<Item,SoftBody>){
                    auto& b=*value;auto state=b.capture();j["value"]={{"resolution",b.archiveResolution_},{"scale",b.archiveScale_}};
                    auto position=b.GetPosition();transfer(position,j["value"]["position"],false);transfer(b.type_,j["value"]["type"],false);transfer(b.imported_,j["value"]["model"],false);transfer(state,j["value"]["state"],false);
                }else transfer(const_cast<Item&>(*value),j["value"],false);
                finish();
            }else{
                if(j.is_null()){value.reset();return;}
                const auto id=j.at("ref").get<std::size_t>();
                if(auto it=decoded_.find(id);it!=decoded_.end()){if(it->second.first!=std::type_index(typeid(Item)))throw std::runtime_error("Invalid scene resource reference type.");value=std::static_pointer_cast<Item>(it->second.second);return;}
                if(tables_&&tables_->contains("resources")&&!j.contains("value")&&!j.contains("file")&&!j.contains("assetModel")&&!j.contains("assetImage"))j=tables_->at("resources").at(std::to_string(id));
                if constexpr(std::is_same_v<Item,TerrainGenerator>){if(j.contains("assetGenerator")){
                    if(directory_.empty())throw std::runtime_error("Terrain source assets need a scene directory.");
                    const auto assets=SceneDataFiles::assets(directory_);const auto relative=std::filesystem::u8path(j.at("assetGenerator").at("file").template get<std::string>());
                    if(relative.empty()||relative.is_absolute()||relative.has_root_name())throw std::runtime_error("Invalid terrain source asset.");
                    const auto resolved=std::filesystem::weakly_canonical(assets/relative).lexically_relative(std::filesystem::weakly_canonical(assets));
                    if(resolved.empty()||resolved.is_absolute()||*resolved.begin()=="..")throw std::runtime_error("Terrain source must stay within Assets.");
                    auto result=std::make_shared<TerrainGenerator>(j.at("assetGenerator"),assets);decoded_.emplace(id,std::make_pair(std::type_index(typeid(Item)),result));value=std::move(result);return;
                }}
                if constexpr(std::is_same_v<Item,TerrainData>){if(j.contains("generatedTerrain")){
                    auto& recipe=j.at("generatedTerrain");std::shared_ptr<const TerrainDefinition> definition;transfer(definition,recipe.at("definition"),true);
                    const int resolution=recipe.at("previewResolution");if(!definition||resolution<17||resolution>65)throw std::runtime_error("Invalid generated terrain recipe.");
                    auto result=definition->generate(recipe.at("x"),recipe.at("z"),resolution);
                    Fields<TerrainData>::visit(*result,[&](const char* name,auto& member){if(std::string_view(name)!="resolution"&&std::string_view(name)!="heights"&&std::string_view(name)!="colors"&&std::string_view(name)!="surfaces"&&std::string_view(name)!="surfaceMask")transfer(member,recipe.at("settings").at(name),true);});result->markGenerated();
                    decoded_.emplace(id,std::make_pair(std::type_index(typeid(Item)),result));value=std::move(result);return;
                }}
                if constexpr(std::is_same_v<Item,ModelData>){if(j.contains("assetModel")){for(const auto& prefab:Prefab::all())if(prefab.templateId==j.at("assetModel").get<std::string>()&&prefab.imported){auto result=std::const_pointer_cast<ModelData>(prefab.imported);decoded_.emplace(id,std::make_pair(std::type_index(typeid(Item)),result));value=result;return;}throw std::runtime_error("Saved scene model asset is missing.");}}
                if constexpr(std::is_same_v<Item,std::vector<std::uint8_t>>){if(j.contains("assetImage")){const auto& asset=j.at("assetImage");for(const auto& prefab:Prefab::all())if(prefab.templateId==asset.at(0).get<std::string>()){
                    const int slot=asset.at(1);const auto& material=slot<0?prefab.material:prefab.materialSlots.at(std::size_t(slot)).material;const auto image=material.images.at(asset.at(2).get<std::size_t>());if(!image)throw std::runtime_error("Saved image asset is missing.");auto result=std::const_pointer_cast<std::vector<std::uint8_t>>(image);decoded_.emplace(id,std::make_pair(std::type_index(typeid(Item)),result));value=result;return;
                }throw std::runtime_error("Saved image asset is missing.");}}
                if(j.contains("file")){
                    const auto file=directory_/std::filesystem::u8path(j.at("file").get<std::string>());SceneDataFiles::check(file,directory_);const auto bytes=SceneDataFiles::read(file);j["value"]=Json::from_cbor(bytes.begin(),bytes.end());
                }
                if(!j.contains("value"))throw std::runtime_error("Missing scene resource.");
                std::shared_ptr<Item> result;
                if constexpr(std::is_same_v<Item,SoftBody>){
                    if(!world_)throw std::runtime_error("Scene physics world unavailable.");auto& data=j.at("value");
                    glm::vec3 position;ModelType type;std::shared_ptr<const ModelData> model;SoftBody::Snapshot state;
                    transfer(position,data.at("position"),true);transfer(type,data.at("type"),true);transfer(model,data.at("model"),true);transfer(state,data.at("state"),true);
                    result=std::make_shared<SoftBody>(*world_,type,position,glm::vec3(0),data.at("scale").get<float>(),state.mass,data.at("resolution").get<unsigned>(),model);result->SetSceneEnabled(false);
                    const auto simulation=result->actor_->getSimulationMesh()->getNbVertices(),collision=result->actor_->getCollisionMesh()->getNbVertices();
                    if(state.simulation.size()!=simulation||state.velocity.size()!=simulation||state.collision.size()!=collision||state.rest.size()!=collision||state.rigidCoords.size()!=state.rigidFrames.size())throw std::runtime_error("Saved soft-body buffers do not match the cooked mesh.");
                    result->restore(state);result->SetSceneEnabled(false);
                }else{result=std::shared_ptr<Item>(new Item());decoded_.emplace(id,std::make_pair(std::type_index(typeid(Item)),result));transfer(*result,j.at("value"),true);}
                decoded_.insert_or_assign(id,std::make_pair(std::type_index(typeid(Item)),result));value=std::move(result);
            }
        }
        else if constexpr(Samples<T>::value){
            using Item=typename Samples<T>::Item;
            if(!read){j={{"size",value.size()},{"runs",Json::array()}};std::size_t i=0;const auto& source=std::as_const(value);
                while(i<source.size()){std::size_t end=i+1;while(end<source.size()&&source[end]==source[i])++end;j["runs"].push_back(Json::array({end-i,encode(source[i])}));i=end;}
            }else{const auto size=j.at("size").get<std::size_t>();if(size>TerrainMaximumSamples)throw std::runtime_error("Invalid terrain sample count.");T result;result.resize(size);std::size_t i=0;for(auto& run:j.at("runs")){const auto count=run.at(0).get<std::size_t>();if(count>size-i)throw std::runtime_error("Invalid terrain sample run.");Item item{};transfer(item,run.at(1),true);for(std::size_t end=i+count;i<end;++i)result[i]=item;}if(i!=size)throw std::runtime_error("Incomplete terrain samples.");value=std::move(result);}
        }
        else if constexpr(std::is_same_v<T,TerrainGenerator>){
            const auto field=[&](const char* name,auto& v){transfer(v,read?j.at(name):j[name],read);};
            field("mapResolution",value.mapResolution_);field("mapSize",value.mapSize_);field("mapHeights",value.mapHeights_);field("seed",value.seed_);field("spacing",value.spacing_);field("origin",value.origin_);
            if(!read){j["layers"]=Json::array();for(auto& layer:value.layers_)j["layers"].push_back({layer.wavelength,layer.amplitude});}
            else {value.layers_.clear();for(const auto& layer:j.at("layers"))value.layers_.push_back({layer.at(0).get<double>(),layer.at(1).get<double>()});}
        }
        else if constexpr(requires{value.first;value.second;}){if(!read)j=Json::array({nullptr,nullptr});transfer(value.first,j.at(0),read);transfer(value.second,j.at(1),read);}
        else if constexpr(requires{Fields<T>::visit(value,[](const char*,auto&){});}){
            if constexpr(std::is_same_v<T,EditorState::ObjectData>){if(read&&!j.contains("rigidCollision"))j["rigidCollision"]=nullptr;if(read&&!j.contains("specialType"))j["specialType"]="";if(read&&!j.contains("specialData"))j["specialData"]=Json::object();if(read&&!j.contains("specialBox"))j["specialBox"]=false;if(read&&!j.contains("batchGenerator"))j["batchGenerator"]=nullptr;if(read&&!j.contains("player"))j["player"]=nullptr;if(read&&!j.contains("playerMotion"))j["playerMotion"]=nullptr;if(read&&!j.contains("playerView"))j["playerView"]=nullptr;}
            if constexpr(std::is_same_v<T,EditorState::ObjectData>){
                if(read){
                    if(!j.contains("fixedBaseId"))j["fixedBaseId"]=0;
                    if(!j.contains("particleGenerator"))j["particleGenerator"]="";
                    auto& legacy=j["specialType"];
                    if(legacy=="particles.fluid"||legacy=="particles.solid"){
                        if(j["particleGenerator"]=="")j["particleGenerator"]=legacy;
                        legacy="";
                    }
                    if(legacy!=""&&j["particleGenerator"]!="")throw std::runtime_error("Conflicting object types");
                }
            }
            if constexpr(std::is_same_v<T,SceneCamera>){if(read&&!j.contains("roll"))j["roll"]=0.f;
                if(read&&!j.contains("debugGrid"))j["debugGrid"]=false;}
            if(!read)j=Json::object();Fields<T>::visit(value,[&](const char* name,auto& member){if constexpr(std::is_same_v<T,PlayerControllerSettings>){if(read&&!j.contains(name))return;}transfer(member,read?j.at(name):j[name],read);});
            if constexpr(std::is_same_v<T,EditorState::ObjectData>){
                if(!read&&!value.fixedBaseId)j.erase("fixedBaseId");
                if(!read&&value.particleGenerator.empty())j.erase("particleGenerator");
                if(!read&&!value.particleGenerator.empty())j.erase("specialType");
            }
            if constexpr(std::is_same_v<T,MeshRenderer>){if(read){
                migrateDiamond(value,j.at("material"));
                // Upgrade only this Ground copy, never a shared model material.
                if(value.groundSlab)value.material.migrateGroundTiling();
            }}
            if constexpr(std::is_same_v<T,TerrainData>){if(!read)j["generated"]=value.isGenerated();else {if(value.resolution<TerrainMinimumResolution||value.resolution>TerrainMaximumResolution||value.heights.size()!=std::size_t(value.resolution)*value.resolution||value.colors.size()!=value.heights.size()||value.surfaces.size()!=value.heights.size())throw std::runtime_error("Invalid saved terrain dimensions.");if(j.value("generated",false))value.markGenerated();}}
        }
        else if constexpr(requires{value.resize(std::size_t{});value.begin();}){
            if(!read){j=Json::array();for(auto& item:value){Json next;transfer(item,next,false);j.push_back(std::move(next));}}
            else{if(!j.is_array()||j.size()>64000000)throw std::runtime_error("Invalid scene array.");value.resize(j.size());for(std::size_t i=0;i<j.size();++i)transfer(value[i],j.at(i),true);}
        }
        else if constexpr(requires{std::tuple_size<T>::value;value.begin();}){
            if(!read)j=Json::array();else if(j.size()!=value.size())throw std::runtime_error("Invalid fixed scene array.");for(std::size_t i=0;i<value.size();++i){if(!read)j.push_back(nullptr);transfer(value[i],j.at(i),read);}
        }
        else static_assert(sizeof(T)==0,"Scene property has no durable codec");
    }
};
}
