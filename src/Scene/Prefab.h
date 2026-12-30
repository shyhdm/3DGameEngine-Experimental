#pragma once
#include "Physics/SoftBody/SoftMaterialPreset.h"
#include "Scene/Scene.h"
#include "Scene/Object.h"
#include "Rendering/Models/GlbImporter.h"
#include "Rendering/MaterialLibrary.h"
#include <lua.hpp>
#include <algorithm>
#include <fstream>
#include <iterator>
#include <map>
#include <cctype>
#include <iomanip>
#include <sstream>
#include <string_view>

namespace engine {
// Lua 配置与模型数据组成预制件；物理和绘制仍由引擎执行。
struct Prefab {
    friend class EditorState;
    std::string name,modelName,templateId,group;
    std::size_t groupId=0;
    ModelType model=ModelType::Box;
    BodyShape collision=BodyShape::Box;
    glm::vec3 color{1};
    glm::vec3 initialScale{1};
    glm::vec2 surface{.25f,32};
    MaterialSettings material;
    bool groundSlab=false,isStatic=false,disableMultiSelection=false;
    float density=PhysicsDefaults::density;
    physx::PxU16 maxVertices=64;
    std::shared_ptr<const ModelData> imported;
    PrefabPhysics physics;
    bool deformableSurface=false;
    float pressure=1.f,volumeConstraint=.85f,surfaceDamping=1.4f;
    float tension=.03f,gasDensity=1.204f,linearDamping=1.2f,collisionLoss=.8f,filmStiffness=1.2f;
    const ClothPreset* cloth=nullptr;
    ClothProperties fabric{};
    bool isSheet()const{return deformableSurface&&model==ModelType::Box;}
    const SoftMaterialPreset* softMaterial=nullptr;
    std::vector<PrefabPhysics> nodePhysics;
    std::vector<MaterialSlot> materialSlots;
    std::string parameterModel;
    void initializeParameters() {
        if(parameterModel!=modelName)physics.collision.mode=imported?CollisionMode::SingleConvex:CollisionMode::Primitive;
        if(imported)collision=RoadModel::read(imported.get())?BodyShape::Box:BodyShape::ConvexMesh;
        if(RoadModel::read(imported.get()))physics.collision.mode=CollisionMode::Primitive;
        if(!imported||imported->parts.empty()){nodePhysics.clear();materialSlots.clear();parameterModel=modelName;return;}
        if(parameterModel==modelName&&nodePhysics.size()==imported->nodes.size()&&materialSlots.size()==imported->parts.size())return;
        parameterModel=modelName;nodePhysics.clear();materialSlots.clear();
        for(const auto& node:imported->nodes) {
            auto p=physics;p.density=density;const auto hinge=PrefabAssembly::hingeDescription(node,glm::vec3(1));
            p.isStatic=isStatic&&!hinge&&PrefabAssembly::fixedParentName(node).empty();
            p.collision.mode=node.collisionHulls.empty()?CollisionMode::SingleConvex:CollisionMode::Authored;
            if(hinge){p.lowerDegrees=hinge->lowerDegrees;p.upperDegrees=hinge->upperDegrees;}
            if(RoadModel::read(imported.get()))p.collision.mode=CollisionMode::Primitive;
            nodePhysics.push_back(p);
        }
        for(const auto& part:imported->parts)materialSlots.push_back({part.material,part.color,surface});
    }
    void applyPhysics(Scene& scene,Object& object) const {
        if(deformableSurface){
            auto* world=scene.editorPhysicsWorld();
            if(!world||!world->UsesGpu())throw std::runtime_error("表面软体需要 GPU 物理");
            // Placement uses the primitive for picking and clearance only.
            auto pose=object.transform();
            object.body.reset();
            object.setTransform(pose);
            object.specialData["surfaceBody"]={{"sheet",isSheet()},{"static",isStatic},{"pressure",pressure},
                {"tension",tension},{"gasDensity",gasDensity},{"volume",volumeConstraint},{"damping",surfaceDamping},
                {"linearDamping",linearDamping},{"collisionLoss",collisionLoss},{"filmStiffness",filmStiffness}};
            if(cloth){
                auto& config=object.specialData["surfaceBody"];
                config["cloth"]=cloth->id;
                for(const auto& f:clothFields)config[f.key]=fabric.*f.member;
                config["sourcePrefab"]=templateId;
            }
            object.prepareSurface(*world);
            if(!object.surfaceBody)throw std::runtime_error(object.surfaceError);
            return;
        }
        bool any=physics.type()!=0;for(const auto& node:nodePhysics)any|=node.type()!=0;
        if(!any)return;
        if(object.assembly) {
            for(std::size_t i=0;i<object.assembly->parts().size();++i){const auto node=object.assembly->parts()[i].node;const int type=node<nodePhysics.size()?nodePhysics[node].type():physics.type();if(type)scene.choosePhysics(object,type,i);}
        } else {
            int type=nodePhysics.empty()?physics.type():nodePhysics.front().type();
            if(type)scene.choosePhysics(object,type);
            if(softMaterial&&object.softBody){
                softMaterial->apply(*object.softBody);
                object.softRestState=std::make_shared<SoftBody::Snapshot>(object.softBody->capture());
            }
        }
    }
    void setStatic(bool value) {
        if(groundSlab)return;initializeParameters();isStatic=value;physics.isStatic=value;
        for(auto& node:nodePhysics)node.isStatic=value;
    }
    // Shared source for physics, background cooking and the collision preview.
    void collisionInput(int node,std::vector<glm::vec3>& points,std::vector<std::uint32_t>& indices) const {
        glm::mat3 transform{1};ModelData primitive;const ModelData* data=imported.get();
        if(node>=0) {
            const auto& part=imported->nodes.at(static_cast<std::size_t>(node));data=part.mesh.get();
            if(!PrefabAssembly::hingeDescription(part,glm::vec3(1)))transform=glm::mat3(part.transform);
        } else if(!data) {
            primitive=ModelBuilder::Create(groundSlab||model==ModelType::Plane?ModelType::Box:model);
            if(!groundSlab&&model==ModelType::Plane)for(auto& vertex:primitive.vertices)vertex.position.y=vertex.position.y*.04f-.02f;
            data=&primitive;
        }
        if(RoadModel::read(imported.get()))data=imported->parts.front().mesh.get();
        points.clear();points.reserve(data->vertices.size());
        for(const auto& vertex:data->vertices)points.push_back(transform*vertex.position);
        indices=data->indices;
        if(indices.empty()){indices.resize(points.size());for(std::size_t i=0;i<indices.size();++i)indices[i]=static_cast<std::uint32_t>(i);}
    }
    void validateScale() const {
        for(int i=0;i<3;++i)if(!std::isfinite(initialScale[i])||initialScale[i]<.001f||initialScale[i]>10000.f)
            throw std::invalid_argument("Initial scale must be between 0.001 and 10000.");
    }
    Object instantiate(PhysicsWorld& world,glm::vec3 position,glm::vec3 scale) const {
        validateScale();scale*=initialScale;
        RigidBodyDesc desc;
        desc.shape=imported?BodyShape::ConvexMesh:collision; desc.position=position; desc.size=scale;
        // A nonuniform placement proxy cannot use PxSphereGeometry.
        if(deformableSurface&&!isSheet()&&(scale.x!=scale.y||scale.x!=scale.z))desc.shape=BodyShape::Box;
        desc.generation=physics.collision;desc.generation.maxVertices=maxVertices;
        desc.primitiveCollision=!imported;
        desc.density=density; desc.isStatic=isStatic; desc.collisionMaxVertices=maxVertices;
        if(groundSlab) {
            desc.isStatic=true;desc.collisionOffset={0,-.5f,0};desc.size={scale.x,PhysicsDefaults::groundThickness,scale.z};
        }
        const bool singleImported=imported&&!imported->parts.empty()&&imported->nodes.size()==1&&
            !PrefabAssembly::hingeDescription(imported->nodes.front(),scale)&&
            PrefabAssembly::fixedParentName(imported->nodes.front()).empty();
        const bool assembly=imported&&!imported->parts.empty()&&!singleImported;
        const auto& bodyPhysics=singleImported&&!nodePhysics.empty()?nodePhysics.front():physics;
        if(assembly) {
            desc=PrefabAssembly::rootDescription(std::move(desc));
        } else {
            collisionInput(-1,desc.collisionVertices,desc.collisionIndices);
            if(singleImported) {
                desc.generation=bodyPhysics.collision;
                desc.collisionMaxVertices=static_cast<physx::PxU16>(bodyPhysics.collision.maxVertices);
                desc.density=bodyPhysics.density;desc.isStatic=bodyPhysics.isStatic;
                const auto& node=imported->nodes.front();
                if(!node.collisionHulls.empty()) {
                    auto hulls=std::make_shared<ConvexDecomposition::Hulls>(node.collisionHulls);
                    for(auto& hull:*hulls)for(auto& point:hull)point=glm::vec3(node.transform*glm::vec4(point,1));
                    desc.authoredHulls=hulls;
                    if(desc.generation.mode==CollisionMode::Authored)desc.generatedHulls=std::move(hulls);
                }
            }
        }
        if(RoadModel::read(imported.get())){desc.shape=BodyShape::Box;desc.generation.mode=CollisionMode::Primitive;desc.primitiveCollision=false;}
        Object object(world,desc,model,color,name);
        object.meshRenderer->groundSlab=groundSlab; object.meshRenderer->importedModel=imported;
        object.setMultiSelectionDisabled(disableMultiSelection);
        object.meshRenderer->modelLabel=modelName; object.meshRenderer->surface=surface; object.meshRenderer->material=material;
        if(imported&&!imported->parts.empty()) {
            object.meshRenderer->materialSlots=materialSlots;
            if(materialSlots.empty())for(const auto& part:imported->parts)object.meshRenderer->materialSlots.push_back({part.material,part.color,surface});
        }
        object.meshRenderer->updateRoad(scale);
        if(!assembly)bodyPhysics.apply(*object.body);
        if(assembly)object.assembly=std::make_unique<PrefabAssembly>(world,*object.body,*imported,scale,density,nodePhysics);
        if(imported)for(const auto& source:imported->lights) {
            if(source.type!="point"&&source.type!="spot")continue;
            auto child=std::make_unique<Object>(source.name);child->transform_=Object::fromMatrix(source.transform);
            if(source.type=="spot") {child->spotLight=std::make_unique<SpotLight>();child->spotLight->innerDegrees=source.innerDegrees;child->spotLight->outerDegrees=source.outerDegrees;}
            else child->pointLight=std::make_unique<PointLight>();
            auto& light=child->spotLight?static_cast<PointLight&>(*child->spotLight):*child->pointLight;
            light.color=source.color;light.intensity=source.intensity;light.range=source.range;light.unlimitedRange=source.unlimitedRange;
            child->parentId_=object.id();object.pendingChildren_.push_back(std::move(child));
        }
        return object;
    }
    static const std::vector<Prefab>& all() { return entries(); }
    static const Prefab* find(std::string_view name) {
        for(const auto& entry:entries()) if(name==entry.name) return &entry;
        return nullptr;
    }
    // 先完整读取和校验，成功后才替换注册表，失败时保留原配置。
    static const std::filesystem::path& assetsDirectory() { return assets_; }
    static const Prefab* defaults(std::string_view id) {
        for(const auto& entry:defaults_) if(entry.templateId==id) return &entry;
        return nullptr;
    }
    // A local preset can be restored even after switching the instance to a public material.
    static const Prefab* localMaterial(std::string_view model,bool bubble=false){
        for(const auto& base:defaults_)
            if((base.material.diamond||(bubble&&base.material.useBubble()))&&base.modelName==model)return &base;
        return nullptr;
    }
    // Sheets share the same placement cube. Render identity must survive a physics preset change.
    const Prefab* surfaceMaterial()const {
        const auto* base=defaults(templateId);
        return base&&base->deformableSurface&&(base->cloth||base->material.useBubble())?base:nullptr;
    }
    static const Prefab* localMaterial(const Object& object){
        if(!object.meshRenderer)return nullptr;
        return localMaterial(*object.meshRenderer,object.hasSurface()?&object.specialData.at("surfaceBody"):nullptr);
    }
    static const Prefab* localMaterial(const MeshRenderer& mesh,const nlohmann::json* surface){
        if(surface&&surface->value("sheet",false)){
            const auto& config=*surface;
            if(config.contains("sourcePrefab")){
                auto* base=defaults(config.at("sourcePrefab").get_ref<const std::string&>());
                if(base&&base->cloth)return base;
            }
            // Legacy instances stored only a material id and a physics preset.
            const auto* preset=clothPreset(config.value("cloth",std::string{}));
            const Prefab* fallback=nullptr;
            for(const auto& base:defaults_)if(base.cloth){
                if(base.material.id==mesh.material.id)return &base;
                if(base.cloth==preset)fallback=&base;
            }
            return fallback;
        }
        return localMaterial(mesh.modelLabel,surface!=nullptr);
    }
    static Prefab prepare(Prefab draft,bool* reused=nullptr) {
        if(reused)*reused=false;
        if(draft.model==ModelType::Imported || draft.modelName!=Object::ModelName(draft.model)) {
            const char* names[]={"Cube","Plane","Sphere","Cylinder","Cone","Capsule","Torus","TriangularPrism"};
            bool primitive=false;
            for(int i=0;i<static_cast<int>(std::size(names));++i) if(draft.modelName==names[i]) {draft.model=static_cast<ModelType>(i);draft.imported.reset();primitive=true;break;}
            if(!primitive) {
                auto path=std::filesystem::u8path(draft.modelName);
                auto extension=path.extension().string();
                std::transform(extension.begin(),extension.end(),extension.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});
                if(extension!=".obj"&&extension!=".glb") throw std::runtime_error("Choose a built-in model, OBJ or GLB path.");
                draft.imported=loadModel(assets_/path,extension,reused);
                draft.model=ModelType::Imported;
            }
        }
        if(draft.model!=ModelType::Plane || draft.collision!=BodyShape::Box) draft.groundSlab=false;
        if(draft.groundSlab)draft.initialScale.y=1;
        draft.physics.collision.maxVertices=draft.maxVertices;
        draft.initializeParameters();draft.physics.validate();
        draft.validateScale();
        for(const auto& p:draft.nodePhysics)p.validate();
        return draft;
    }
    // Runtime saves belong to the application session, not a scene instance.
    static void ensureLoaded(const std::filesystem::path& path,const std::filesystem::path& assets) {
        const auto config=std::filesystem::weakly_canonical(path);
        const auto directory=std::filesystem::weakly_canonical(assets);
        if(config==loadedConfig_&&directory==loadedAssets_)return;
        load(path,assets);
    }
    static void load(const std::filesystem::path& path,const std::filesystem::path& assets) {
        const auto config=std::filesystem::weakly_canonical(path);
        const auto directory=std::filesystem::weakly_canonical(assets);
        auto materialPath=path.parent_path()/"Materials.lua";
        if(!std::filesystem::exists(materialPath)) materialPath=assets/"Scripts"/"Config"/"Materials.lua";
        auto materials=MaterialLibrary::read(materialPath,assets);
        auto base=read(path,assets,materials);
        auto effective=merge(base,{});
        MaterialLibrary::replace(std::move(materials));
        defaults_=std::move(base); overrides_.clear(); entries()=std::move(effective);
        assets_=assets;loadedConfig_=config;loadedAssets_=directory;
    }
    static const std::filesystem::path& configPath(){return loadedConfig_;}
    static const std::filesystem::path& assetsPath(){return loadedAssets_;}
    static void save(Prefab draft) {
        if(!defaults(draft.templateId)) throw std::runtime_error("The original prefab no longer exists.");
        auto candidate=overrides_;
        auto it=std::find_if(candidate.begin(),candidate.end(),[&](const Prefab& item){return item.templateId==draft.templateId;});
        if(it==candidate.end()) candidate.push_back(std::move(draft)); else *it=std::move(draft);
        // Validate in memory; saving never writes or replaces configuration files.
        auto verified=parse(serialize(candidate),assets_);
        for(auto& value:verified)for(const auto& source:candidate)if(value.templateId==source.templateId) {
            source.physics.validate();for(const auto& p:source.nodePhysics)p.validate();
            value.material=source.material;value.physics=source.physics;value.nodePhysics=source.nodePhysics;value.materialSlots=source.materialSlots;value.parameterModel=source.parameterModel;value.initializeParameters();
        }
        auto effective=merge(defaults_,verified);
        overrides_=std::move(verified);entries()=std::move(effective);
    }
private:
    // Registration and the preview resolve the same immutable geometry. Ownership
    // remains with the registry / live drafts, not with an unbounded path cache.
    static std::shared_ptr<const ModelData> loadModel(const std::filesystem::path& file,
                                                      const std::string& extension,bool* reused=nullptr){
        struct CachedModel {LiveFiles::Stamp stamp;std::weak_ptr<const ModelData> data;};
        static std::map<std::filesystem::path,CachedModel> models;
        const auto path=std::filesystem::absolute(file).lexically_normal();
        const auto stamp=LiveFiles::stamp(path);
        if(auto it=models.find(path);it!=models.end()&&stamp.exists&&it->second.stamp==stamp){
            if(auto data=it->second.data.lock()){
                if(reused)*reused=true;
                return data;
            }
        }
        auto data=std::make_shared<ModelData>(extension==".glb"?GlbImporter::Load(path):ModelImporter::LoadObj(path));
        std::erase_if(models,[](const auto& entry){return entry.second.data.expired();});
        models[path]={stamp,data};
        return data;
    }
    inline static std::vector<Prefab> defaults_,overrides_;
    inline static std::filesystem::path assets_,loadedConfig_,loadedAssets_;
    static std::vector<Prefab> merge(const std::vector<Prefab>& base,const std::vector<Prefab>& overrides) {
        auto result=base;
        for(const auto& changed:overrides) {
            auto it=std::find_if(result.begin(),result.end(),[&](const Prefab& p){return p.templateId==changed.templateId;});
            if(it!=result.end()) {
                const auto group=it->group;
                const auto groupId=it->groupId;
                *it=changed;it->group=group;it->groupId=groupId;
            }
        }
        for(std::size_t i=0;i<result.size();++i) for(std::size_t j=0;j<i;++j)
            if(result[i].name==result[j].name) throw std::runtime_error("Prefab names must be unique.");
        return result;
    }
    static std::string quote(const std::string& text) {
        std::string result="\"";
        for(unsigned char c:text) {
            if(c=='\\' || c=='\"') {result+='\\';result+=static_cast<char>(c);}
            else if(c<32 || c==127) {result+='\\';result+=char('0'+c/100);result+=char('0'+(c/10)%10);result+=char('0'+c%10);}
            else result+=static_cast<char>(c);
        }
        return result+'\"';
    }
    static std::string utf8Path(const std::filesystem::path& path) {
        const auto text=path.generic_u8string();return {reinterpret_cast<const char*>(text.data()),text.size()};
    }
    static std::string serialize(const std::vector<Prefab>& values) {
        const char* shapes[]={"Box","Sphere","Plane","Cylinder","Cone","Capsule","Torus","TriangularPrism","ConvexMesh"};
        std::ostringstream out;out.imbue(std::locale::classic());out<<std::setprecision(9)<<"-- Runtime prefab values.\nreturn {\n";
        for(const auto& p:values) {
            const auto shape=static_cast<std::size_t>(p.collision);
            if(shape>=std::size(shapes)) throw std::runtime_error("Invalid collision shape.");
            out<<"  { templateId="<<quote(p.templateId)<<", name="<<quote(p.name)<<", model="<<quote(p.modelName)<<", collision="<<quote(shapes[shape])
               <<(p.softMaterial?", softMaterial="+quote(p.softMaterial->name):"")
               <<", physicsType="<<quote(p.deformableSurface?"Surface":p.physics.soft?"Soft":p.physics.fracture?"Blast":"Rigid");
            if(p.cloth){
                out<<", cloth="<<quote(p.cloth->id);
                for(const auto& f:clothFields)out<<", "<<f.key<<"="<<p.fabric.*f.member;
            }
            if(p.deformableSurface)out<<", pressure="<<p.pressure<<", volumeConstraint="<<p.volumeConstraint
                <<", tension="<<p.tension<<", gasDensity="<<p.gasDensity
                <<", surfaceDamping="<<p.surfaceDamping<<", linearDamping="<<p.linearDamping
                <<", collisionLoss="<<p.collisionLoss<<", filmStiffness="<<p.filmStiffness;
            out<<", density="<<p.density<<", static="<<(p.isStatic?"true":"false")<<", groundSlab="<<(p.groundSlab?"true":"false")
               <<", disableMultiSelection="<<((p.groundSlab||p.disableMultiSelection)?"true":"false")<<", scale={"<<p.initialScale.x<<","<<p.initialScale.y<<","<<p.initialScale.z<<"}"
               <<", material="<<(p.material.id.starts_with("material.cloth.")?
                    "{id="+quote(p.material.id)+",name="+quote(p.material.name)+",shader="+quote(
                        p.material.localShaderName())+"}":
                    (p.material.diamond||p.material.useBubble())?
                    "{id="+quote(p.material.id)+",name="+quote(p.material.name)+",shader="+quote(p.material.useBubble()?"Bubble":"Diamond")+"}":
                    quote(p.material.id))
               <<", texture="<<quote(utf8Path(p.material.texture))<<", normalTexture="<<quote(utf8Path(p.material.normalTexture))
               <<", metallicTexture="<<quote(utf8Path(p.material.metallicTexture))<<", roughnessTexture="<<quote(utf8Path(p.material.roughnessTexture))
               <<", aoTexture="<<quote(utf8Path(p.material.aoTexture))<<", emissiveTexture="<<quote(utf8Path(p.material.emissiveTexture))
               <<", normalScale="<<p.material.normalScale<<", aoStrength="<<p.material.aoStrength<<", emissiveStrength="<<p.material.emissiveStrength
               <<", emissiveColor={"<<p.material.emissiveColor.x<<","<<p.material.emissiveColor.y<<","<<p.material.emissiveColor.z<<"}"
               <<", metallic="<<p.material.metallic<<", roughness="<<p.material.roughness<<", ambient="<<p.material.ambient<<", diffuse="<<p.material.diffuse
               <<", clearcoat="<<p.material.clearcoat<<", clearcoatRoughness="<<p.material.clearcoatRoughness
               <<", clearcoatNormalScale="<<p.material.clearcoatNormalScale
               <<", opacity="<<p.material.opacity
               <<", alphaCutoff="<<p.material.alphaCutoff
               <<", sheenRoughness="<<p.material.sheenRoughness
               <<", specularFactor="<<p.material.specularFactor
               <<", anisotropy="<<p.material.anisotropy
               <<", anisotropyRotation="<<p.material.anisotropyRotation
               <<", iridescence="<<p.material.iridescence
               <<", iridescenceIor="<<p.material.iridescenceIor
               <<", iridescenceThicknessMin="<<p.material.iridescenceThicknessMin
               <<", iridescenceThicknessMax="<<p.material.iridescenceThicknessMax
               <<", transmission="<<p.material.transmission
               <<", ior="<<p.material.ior
               <<", thickness="<<p.material.thickness
               <<", attenuationDistance="<<p.material.attenuationDistance
               <<", dispersion="<<p.material.dispersion
               <<", diffuseTransmission="<<p.material.diffuseTransmission
               <<", retroreflection="<<p.material.retroreflection
               <<", volumeScatter="<<p.material.volumeScatter<<", scatterAnisotropy="<<p.material.scatterAnisotropy
               <<", multiscatterColor={"<<p.material.multiscatterColor.x<<","<<p.material.multiscatterColor.y<<","<<p.material.multiscatterColor.z<<"}"
               <<", sheenColor={"<<p.material.sheenColor.x<<","<<p.material.sheenColor.y<<","<<p.material.sheenColor.z<<"}"
               <<", specularColor={"<<p.material.specularColor.x<<","<<p.material.specularColor.y<<","<<p.material.specularColor.z<<"}"
               <<", attenuationColor={"<<p.material.attenuationColor.x<<","<<p.material.attenuationColor.y<<","<<p.material.attenuationColor.z<<"}"
               <<", diffuseTransmissionColor={"<<p.material.diffuseTransmissionColor.x<<","<<p.material.diffuseTransmissionColor.y<<","<<p.material.diffuseTransmissionColor.z<<"}"
               <<", alphaMode="<<quote(p.material.alphaMode==1?"MASK":p.material.alphaMode==2?"BLEND":"OPAQUE")<<", unlit="<<(p.material.unlit?"true":"false")<<", doubleSided="<<(p.material.doubleSided?"true":"false")
               <<", groundRepeatMeters="<<p.material.groundRepeatMeters<<", tilingX="<<p.material.tiling.x<<", tilingY="<<p.material.tiling.y
               ;
            for(std::size_t slot=6;slot<materialMapCount;++slot)out<<", "<<materialMapNames[slot]<<"="<<quote(utf8Path(p.material.extraTextures[slot-6]));
            out<<", maxVertices="<<p.maxVertices<<", specular="<<p.surface.x<<", shininess="<<p.surface.y<<", color={"<<p.color.x<<","<<p.color.y<<","<<p.color.z<<"} },\n";
        }
        out<<"}\n";return out.str();
    }
    static std::vector<Prefab> read(const std::filesystem::path& path,const std::filesystem::path& assets,const std::vector<MaterialDefinition>& materials) {
        std::ifstream file(path,std::ios::binary);
        if(!file) throw std::runtime_error("Cannot open prefab configuration: "+path.string());
        const std::string source{std::istreambuf_iterator<char>(file),std::istreambuf_iterator<char>()};
        return parse(source,assets,materials);
    }
    static std::vector<Prefab> parse(const std::string& source,const std::filesystem::path& assets,const std::vector<MaterialDefinition>& materials=MaterialLibrary::all()) {
        std::unique_ptr<lua_State,decltype(&lua_close)> state(luaL_newstate(),lua_close);
        if(!state) throw std::runtime_error("Cannot create prefab Lua state.");
        auto* L=state.get(); luaL_openlibs(L);
        if(luaL_loadbuffer(L,source.data(),source.size(),"Prefabs.lua")!=LUA_OK || lua_pcall(L,0,1,0)!=LUA_OK) {
            const char* message=lua_tostring(L,-1);
            throw std::runtime_error(message?message:"Prefab Lua error.");
        }
        if(!lua_istable(L,-1)) throw std::runtime_error("Prefabs.lua must return a table.");
        std::vector<Prefab> loaded;
        std::size_t nextGroupId=0;
        const auto parseList=[&](auto&& self,const std::string& group,std::size_t groupId)->void {
        const auto count=lua_rawlen(L,-1);
        lua_pushnil(L);
        while(lua_next(L,-2)) {
            if(!lua_isinteger(L,-2)||lua_tointeger(L,-2)<1||static_cast<lua_Unsigned>(lua_tointeger(L,-2))>count)
                throw std::runtime_error("Prefabs.lua must return an ordered list.");
            lua_pop(L,1);
        }
        for(std::size_t index=1;index<=count;++index) {
            lua_rawgeti(L,-1,static_cast<lua_Integer>(index));
            if(!lua_istable(L,-1))throw std::runtime_error("Each prefab list entry must be a table.");
            lua_getfield(L,-1,"prefabs");
            if(!lua_isnil(L,-1)) {
                if(groupId!=0)throw std::runtime_error("Nested prefab groups are not supported.");
                if(!lua_istable(L,-1))throw std::runtime_error("Prefab group prefabs must be an ordered list.");
                lua_pop(L,1);
                const auto label=string(L,"group");
                if(label.find("##")!=std::string::npos)throw std::runtime_error("Invalid prefab group.");
                lua_getfield(L,-1,"prefabs");
                self(self,label,++nextGroupId);
                lua_pop(L,2);
                continue;
            }
            lua_pop(L,1);
            Prefab entry;entry.name=string(L,"name");entry.templateId=entry.name;
            entry.group=group;entry.groupId=groupId;
            lua_getfield(L,-1,"templateId");
            if(!lua_isnil(L,-1)) {
                if(lua_type(L,-1)!=LUA_TSTRING)throw std::runtime_error("Prefab templateId must be a string.");
                std::size_t length=0;const auto* value=lua_tolstring(L,-1,&length);entry.templateId.assign(value,length);
            }
            lua_pop(L,1);
            if(entry.name.find("##")!=std::string::npos)throw std::runtime_error("Invalid prefab name.");
            if(entry.templateId.empty()||entry.templateId.find('\0')!=std::string::npos||entry.templateId.find("##")!=std::string::npos)
                throw std::runtime_error("Invalid prefab templateId.");
            if(std::any_of(loaded.begin(),loaded.end(),[&](const Prefab& value){return value.templateId==entry.templateId;}))
                throw std::runtime_error("Duplicate prefab templateId: "+entry.templateId);
            try {
                entry.modelName=string(L,"model");
                const auto shape=string(L,"collision");
                const char* names[]={"Cube","Plane","Sphere","Cylinder","Cone","Capsule","Torus","TriangularPrism"};
                bool primitive=false;
                for(int i=0;i<static_cast<int>(std::size(names));++i) if(entry.modelName==names[i]) {entry.model=static_cast<ModelType>(i);primitive=true;break;}
                if(!primitive) {
                    auto modelPath=std::filesystem::u8path(entry.modelName);
                    auto extension=modelPath.extension().string();
                    std::transform(extension.begin(),extension.end(),extension.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});
                    if(extension!=".obj"&&extension!=".glb") throw std::runtime_error("Model must be a built-in shape, OBJ or GLB file.");
                    entry.imported=loadModel(assets/modelPath,extension); entry.model=ModelType::Imported;
                }
                const std::pair<const char*,BodyShape> shapes[]={{"Box",BodyShape::Box},{"Plane",BodyShape::Plane},{"Sphere",BodyShape::Sphere},
                    {"Cylinder",BodyShape::Cylinder},{"Cone",BodyShape::Cone},{"Capsule",BodyShape::Capsule},{"Torus",BodyShape::Torus},{"TriangularPrism",BodyShape::TriangularPrism},{"ConvexMesh",BodyShape::ConvexMesh}};
                bool known=false;
                for(const auto& [label,type]:shapes) if(shape==label) {entry.collision=type;known=true;break;}
                if(!known) throw std::runtime_error("Unknown collision shape: "+shape);
                entry.density=number(L,"density",PhysicsDefaults::density,.0001f,1e6f);
                lua_getfield(L,-1,"scale");
                if(!lua_isnil(L,-1)) {
                    if(!lua_istable(L,-1)||lua_rawlen(L,-1)!=3)throw std::runtime_error("scale requires three numbers.");
                    for(int i=0;i<3;++i) {
                        lua_rawgeti(L,-1,i+1);
                        if(lua_type(L,-1)!=LUA_TNUMBER)throw std::runtime_error("Invalid scale component.");
                        entry.initialScale[i]=static_cast<float>(lua_tonumber(L,-1));lua_pop(L,1);
                    }
                }
                lua_pop(L,1);entry.validateScale();

                const float limit=number(L,"maxVertices",64,4,255);
                if(std::floor(limit)!=limit) throw std::runtime_error("maxVertices must be an integer.");
                entry.maxVertices=static_cast<physx::PxU16>(limit);
                entry.isStatic=boolean(L,"static",false);
                lua_getfield(L,-1,"physicsType");
                if(!lua_isnil(L,-1)) {
                    const std::string type=lua_type(L,-1)==LUA_TSTRING?lua_tostring(L,-1):"";
                    if(type!="Rigid"&&type!="Soft"&&type!="Blast"&&type!="Surface")throw std::runtime_error("Expected Rigid, Soft, Blast or Surface.");
                    entry.physics.setType(type=="Soft"?1:type=="Blast"?2:0);
                    entry.deformableSurface=type=="Surface";
                }
                lua_pop(L,1);
                lua_getfield(L,-1,"softMaterial");
                if(!lua_isnil(L,-1)){
                    if(lua_type(L,-1)!=LUA_TSTRING)throw std::runtime_error("softMaterial requires a preset name.");
                    const std::string name=lua_tostring(L,-1);
                    for(const auto& preset:softMaterialPresets)if(name==preset.name)entry.softMaterial=&preset;
                    if(!entry.softMaterial)throw std::runtime_error("Unknown soft material: "+name);
                }
                lua_pop(L,1);
                entry.disableMultiSelection=boolean(L,"disableMultiSelection",false);
                entry.groundSlab=boolean(L,"groundSlab",boolean(L,"checkerGround",false));
                if(entry.deformableSurface){
                    if(entry.groundSlab||entry.softMaterial||
                       !(entry.isSheet()?entry.collision==BodyShape::Box:
                         entry.model==ModelType::Sphere&&entry.collision==BodyShape::Sphere))
                        throw std::runtime_error("Surface requires a sphere or thin box.");
                    entry.gasDensity=number(L,"gasDensity",1.204f,.01f,5.f);
                    entry.tension=number(L,"tension",.03f,.005f,.09f);
                    entry.pressure=number(L,"pressure",1,0,6);
                    entry.volumeConstraint=number(L,"volumeConstraint",.85f,0,1);
                    entry.surfaceDamping=number(L,"surfaceDamping",1.4f,0,8);
                    entry.linearDamping=number(L,"linearDamping",entry.isSheet()?.45f:1.2f,0,8);
                    entry.collisionLoss=number(L,"collisionLoss",entry.isSheet()?0.f:.8f,0,1);
                    entry.filmStiffness=number(L,"filmStiffness",entry.isSheet()?180.f:1.2f,.05f,500);
                    lua_getfield(L,-1,"cloth");
                    if(!lua_isnil(L,-1)){
                        if(!entry.isSheet()||lua_type(L,-1)!=LUA_TSTRING||!(entry.cloth=clothPreset(lua_tostring(L,-1))))
                            throw std::runtime_error("Invalid cloth preset");
                        lua_pop(L,1);
                        entry.filmStiffness=number(L,"filmStiffness",entry.cloth->young,.05f,500);
                        entry.linearDamping=number(L,"linearDamping",entry.cloth->linear,0,8);
                        entry.surfaceDamping=number(L,"surfaceDamping",entry.cloth->damping,0,8);
                        entry.collisionLoss=number(L,"collisionLoss",entry.cloth->loss,0,1);
                        for(const auto& f:clothFields)
                            entry.fabric.*f.member=number(L,f.key,entry.cloth->properties.*f.member,f.lo,f.hi);
                    }else lua_pop(L,1);
                    if(entry.isSheet()&&!entry.cloth)entry.initialScale.z=.012f;
                }
                if(entry.groundSlab && (entry.model!=ModelType::Plane || entry.collision!=BodyShape::Box))
                    throw std::runtime_error("groundSlab requires Plane model and Box collision.");
                std::string materialName=entry.groundSlab?"material.checkerboard":"material.standard";
                lua_getfield(L,-1,"material");
                if(lua_istable(L,-1)){
                    auto local=MaterialLibrary::readDefinition(L,assets,materials);
                    entry.material=std::move(local.settings);entry.color=local.color;entry.surface=local.surface;
                }else{
                    if(!lua_isnil(L,-1)){
                        if(lua_type(L,-1)!=LUA_TSTRING)throw std::runtime_error("Expected a material id or local definition.");
                        std::size_t length=0;const char* text=lua_tolstring(L,-1,&length);materialName.assign(text,length);
                    }
                    const auto* definition=MaterialLibrary::find(materialName,materials);
                    if(!definition)throw std::runtime_error("Unknown material id: "+materialName);
                    entry.material=definition->settings;entry.color=definition->color;entry.surface=definition->surface;
                }
                lua_pop(L,1);
                MaterialLibrary::readSettings(L,assets,entry.material);
                entry.material.ambient=number(L,"ambient",entry.material.ambient,0,2);
                entry.material.diffuse=number(L,"diffuse",entry.material.diffuse,0,2);
                const float repeat=number(L,"groundRepeatMeters",-1.f,0,10000);
                if(repeat>=0)entry.material.groundRepeatMeters=repeat;
                // Old prefab exports wrote absolute repeat counts, including both axes.
                const float divisor=entry.groundSlab&&repeat<0&&entry.material.groundRepeatMeters>0?
                    200.f/entry.material.groundRepeatMeters:1.f;
                auto& scale=entry.material.tiling;
                scale={number(L,"tilingX",scale.x*divisor,.000001f,10000)/divisor,
                       number(L,"tilingY",scale.y*divisor,.000001f,10000)/divisor};
                entry.surface={number(L,"specular",entry.surface.x,0,1),number(L,"shininess",entry.surface.y,1,1024)};
                lua_getfield(L,-1,"color");
                if(!lua_isnil(L,-1)) {
                    if(!lua_istable(L,-1) || lua_rawlen(L,-1)!=3) throw std::runtime_error("color requires three numbers.");
                    for(int i=0;i<3;++i) {
                        lua_rawgeti(L,-1,i+1);
                        if(lua_type(L,-1)!=LUA_TNUMBER) throw std::runtime_error("Invalid color component.");
                        const auto value=lua_tonumber(L,-1);
                        if(!std::isfinite(value) || value<0 || value>1) throw std::runtime_error("Color must be between zero and one.");
                        entry.color[i]=static_cast<float>(value); lua_pop(L,1);
                    }
                }
                lua_pop(L,1);
            } catch(const std::exception& e) { throw std::runtime_error("Prefab "+entry.name+": "+e.what()); }
            entry.initializeParameters();
            loaded.push_back(std::move(entry)); lua_pop(L,1);
        }
        };
        parseList(parseList,{},0);
        return loaded;
    }
private:
    static std::vector<Prefab>& entries() { static std::vector<Prefab> values; return values; }
    static std::string string(lua_State* L,const char* key) {
        lua_getfield(L,-1,key);
        if(lua_type(L,-1)!=LUA_TSTRING) throw std::runtime_error(std::string("Missing string: ")+key);
        std::size_t size=0;const char* value=lua_tolstring(L,-1,&size);
        std::string result(value,size);lua_pop(L,1);
        if(result.empty() || result.find('\0')!=std::string::npos) throw std::runtime_error(std::string("Invalid string: ")+key);
        return result;
    }
    static float number(lua_State* L,const char* key,float fallback,float low,float high) {
        lua_getfield(L,-1,key);
        if(lua_isnil(L,-1)){lua_pop(L,1);return fallback;}
        if(lua_type(L,-1)!=LUA_TNUMBER) throw std::runtime_error(std::string("Expected number: ")+key);
        const auto value=lua_tonumber(L,-1);lua_pop(L,1);
        if(!std::isfinite(value) || value<low || value>high) throw std::runtime_error(std::string("Out of range: ")+key);
        return static_cast<float>(value);
    }
    static bool boolean(lua_State* L,const char* key,bool fallback) {
        lua_getfield(L,-1,key);
        if(lua_isnil(L,-1)){lua_pop(L,1);return fallback;}
        if(!lua_isboolean(L,-1)) throw std::runtime_error(std::string("Expected boolean: ")+key);
        const bool result=lua_toboolean(L,-1)!=0;lua_pop(L,1);return result;
    }
};
} // namespace engine
