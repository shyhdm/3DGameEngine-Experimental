#pragma once
#include "Scene/Object.h"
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
    std::string name,modelName,templateId;
    ModelType model=ModelType::Box;
    BodyShape collision=BodyShape::Box;
    glm::vec3 color{1};
    glm::vec2 surface{.25f,32};
    MaterialSettings material;
    bool groundSlab=false,isStatic=false;
    float density=10;
    physx::PxU16 maxVertices=64;
    int order=0;
    std::shared_ptr<const ModelData> imported;
    Object instantiate(PhysicsWorld& world,glm::vec3 position,glm::vec3 scale) const {
        RigidBodyDesc desc;
        desc.shape=collision; desc.position=position; desc.size=scale;
        desc.density=density; desc.isStatic=isStatic; desc.collisionMaxVertices=maxVertices;
        if(groundSlab) {
            desc.isStatic=true; desc.position.y-=.5f; desc.size={scale.x,1,scale.z};
        }
        if(collision==BodyShape::ConvexMesh) {
            const auto data=imported?imported:std::make_shared<ModelData>(ModelBuilder::Create(model));
            desc.collisionVertices.reserve(data->vertices.size());
            for(const auto& vertex:data->vertices) desc.collisionVertices.push_back(vertex.position);
        }
        Object object(world,desc,model,color,name);
        object.meshRenderer->groundSlab=groundSlab; object.meshRenderer->importedModel=imported;
        object.meshRenderer->modelLabel=modelName; object.meshRenderer->surface=surface; object.meshRenderer->material=material;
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
    static Prefab prepare(Prefab draft) {
        if(draft.model==ModelType::Imported || draft.modelName!=Object::ModelName(draft.model)) {
            const char* names[]={"Cube","Plane","Sphere","Cylinder","Cone","Capsule","Torus"};
            bool primitive=false;
            for(int i=0;i<7;++i) if(draft.modelName==names[i]) {draft.model=static_cast<ModelType>(i);draft.imported.reset();primitive=true;break;}
            if(!primitive) {
                auto path=std::filesystem::u8path(draft.modelName);
                auto extension=path.extension().string();
                std::transform(extension.begin(),extension.end(),extension.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});
                if(extension!=".obj") throw std::runtime_error("Choose a built-in model or an OBJ path.");
                draft.imported=std::make_shared<ModelData>(ModelImporter::LoadObj(assets_/path));
                draft.model=ModelType::Imported;
            }
        }
        if(draft.model!=ModelType::Plane || draft.collision!=BodyShape::Box) draft.groundSlab=false;
        return draft;
    }
    static void load(const std::filesystem::path& path,const std::filesystem::path& assets) {
        auto materialPath=path.parent_path()/"Materials.lua";
        if(!std::filesystem::exists(materialPath)) materialPath=assets/"Scripts"/"Materials.lua";
        auto materials=MaterialLibrary::read(materialPath,assets);
        auto base=read(path,assets,materials);
        auto effective=merge(base,{});
        MaterialLibrary::replace(std::move(materials));
        defaults_=std::move(base); overrides_.clear(); entries()=std::move(effective);
        assets_=assets;
    }
    static void save(Prefab draft) {
        if(!defaults(draft.templateId)) throw std::runtime_error("The original prefab no longer exists.");
        auto candidate=overrides_;
        auto it=std::find_if(candidate.begin(),candidate.end(),[&](const Prefab& item){return item.templateId==draft.templateId;});
        if(it==candidate.end()) candidate.push_back(std::move(draft)); else *it=std::move(draft);
        // Validate in memory; saving never writes or replaces configuration files.
        auto verified=parse(serialize(candidate),assets_);
        auto effective=merge(defaults_,verified);
        overrides_=std::move(verified);entries()=std::move(effective);
    }
private:
    inline static std::vector<Prefab> defaults_,overrides_;
    inline static std::filesystem::path assets_;
    static std::vector<Prefab> merge(const std::vector<Prefab>& base,const std::vector<Prefab>& overrides) {
        auto result=base;
        for(const auto& changed:overrides) {
            auto it=std::find_if(result.begin(),result.end(),[&](const Prefab& p){return p.templateId==changed.templateId;});
            if(it!=result.end()) *it=changed;
        }
        for(std::size_t i=0;i<result.size();++i) for(std::size_t j=0;j<i;++j)
            if(result[i].name==result[j].name) throw std::runtime_error("Prefab names must be unique.");
        std::sort(result.begin(),result.end(),[](const Prefab& a,const Prefab& b){return a.order==b.order?a.name<b.name:a.order<b.order;});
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
    static std::string serialize(const std::vector<Prefab>& values) {
        const char* shapes[]={"Box","Sphere","Plane","Cylinder","Cone","Capsule","Torus","ConvexMesh"};
        std::ostringstream out;out.imbue(std::locale::classic());out<<std::setprecision(9)<<"-- Runtime prefab values.\nreturn {\n";
        for(const auto& p:values) {
            const auto shape=static_cast<std::size_t>(p.collision);
            if(shape>=std::size(shapes)) throw std::runtime_error("Invalid collision shape.");
            out<<"  ["<<quote(p.templateId)<<"] = { name="<<quote(p.name)<<", model="<<quote(p.modelName)<<", collision="<<quote(shapes[shape])
               <<", order="<<p.order<<", density="<<p.density<<", static="<<(p.isStatic?"true":"false")<<", groundSlab="<<(p.groundSlab?"true":"false")
               <<", material="<<quote(p.material.name)
               <<", metallic="<<p.material.metallic<<", roughness="<<p.material.roughness<<", ambient="<<p.material.ambient<<", diffuse="<<p.material.diffuse
               <<", tilingX="<<p.material.tiling.x<<", tilingY="<<p.material.tiling.y
               <<", maxVertices="<<p.maxVertices<<", specular="<<p.surface.x<<", shininess="<<p.surface.y<<", color={"<<p.color.x<<","<<p.color.y<<","<<p.color.z<<"} },\n";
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
        std::map<std::filesystem::path,std::shared_ptr<const ModelData>> models;
        lua_pushnil(L);
        while(lua_next(L,-2)) {
            if(lua_type(L,-2)!=LUA_TSTRING || !lua_istable(L,-1)) throw std::runtime_error("Prefab entries must be named tables.");
            Prefab entry; entry.name=lua_tostring(L,-2);entry.templateId=entry.name;
            lua_getfield(L,-1,"name");
            if(!lua_isnil(L,-1)) {
                if(lua_type(L,-1)!=LUA_TSTRING) throw std::runtime_error("Prefab name must be a string.");
                std::size_t length=0;const auto* value=lua_tolstring(L,-1,&length);entry.name.assign(value,length);
            }
            lua_pop(L,1);
            if(entry.name.empty() || entry.name.find('\0')!=std::string::npos || entry.name.find("##")!=std::string::npos) throw std::runtime_error("Invalid prefab name.");
            try {
                entry.modelName=string(L,"model");
                const auto shape=string(L,"collision");
                const char* names[]={"Cube","Plane","Sphere","Cylinder","Cone","Capsule","Torus"};
                bool primitive=false;
                for(int i=0;i<7;++i) if(entry.modelName==names[i]) {entry.model=static_cast<ModelType>(i);primitive=true;break;}
                if(!primitive) {
                    auto modelPath=std::filesystem::u8path(entry.modelName);
                    auto extension=modelPath.extension().string();
                    std::transform(extension.begin(),extension.end(),extension.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});
                    if(extension!=".obj") throw std::runtime_error("Model must be a built-in shape or OBJ file.");
                    modelPath=std::filesystem::absolute(assets/modelPath).lexically_normal();
                    auto& data=models[modelPath];
                    if(!data) data=std::make_shared<ModelData>(ModelImporter::LoadObj(modelPath));
                    entry.imported=data; entry.model=ModelType::Imported;
                }
                const std::pair<const char*,BodyShape> shapes[]={{"Box",BodyShape::Box},{"Plane",BodyShape::Plane},{"Sphere",BodyShape::Sphere},
                    {"Cylinder",BodyShape::Cylinder},{"Cone",BodyShape::Cone},{"Capsule",BodyShape::Capsule},{"Torus",BodyShape::Torus},{"ConvexMesh",BodyShape::ConvexMesh}};
                bool known=false;
                for(const auto& [label,type]:shapes) if(shape==label) {entry.collision=type;known=true;break;}
                if(!known) throw std::runtime_error("Unknown collision shape: "+shape);
                entry.density=number(L,"density",10,.0001f,1e6f);

                const float limit=number(L,"maxVertices",64,4,255);
                if(std::floor(limit)!=limit) throw std::runtime_error("maxVertices must be an integer.");
                entry.maxVertices=static_cast<physx::PxU16>(limit);
                entry.order=static_cast<int>(number(L,"order",0,-100000,100000));
                entry.isStatic=boolean(L,"static",false);
                entry.groundSlab=boolean(L,"groundSlab",boolean(L,"checkerGround",false));
                if(entry.groundSlab && (entry.model!=ModelType::Plane || entry.collision!=BodyShape::Box))
                    throw std::runtime_error("groundSlab requires Plane model and Box collision.");
                std::string materialName=entry.groundSlab?"Checkerboard":"Solid";
                lua_getfield(L,-1,"material");
                if(!lua_isnil(L,-1)) {
                    if(lua_type(L,-1)!=LUA_TSTRING) throw std::runtime_error("material must be a material name.");
                    std::size_t length=0;const char* text=lua_tolstring(L,-1,&length);materialName.assign(text,length);
                }
                lua_pop(L,1);
                const auto* definition=MaterialLibrary::find(materialName,materials);
                if(!definition) throw std::runtime_error("Unknown material: "+materialName);
                entry.material=definition->settings;entry.color=definition->color;entry.surface=definition->surface;
                entry.material.metallic=number(L,"metallic",entry.material.metallic,0,1);
                entry.material.roughness=number(L,"roughness",entry.material.roughness,.08f,1);
                entry.material.ambient=number(L,"ambient",entry.material.ambient,0,2);
                entry.material.diffuse=number(L,"diffuse",entry.material.diffuse,0,2);
                entry.material.tiling={number(L,"tilingX",entry.material.tiling.x,.001f,10000),number(L,"tilingY",entry.material.tiling.y,.001f,10000)};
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
            loaded.push_back(std::move(entry)); lua_pop(L,1);
        }
        std::sort(loaded.begin(),loaded.end(),[](const Prefab& a,const Prefab& b){return a.order==b.order?a.name<b.name:a.order<b.order;});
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
