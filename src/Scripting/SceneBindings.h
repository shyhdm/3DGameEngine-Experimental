#pragma once
#include "Scene/Scene.h"
#include "Physics/Particle/ParticleManager.h"
#include "Scene/Prefab.h"
#include "Scripting/LuaPaths.h"
#include "Editor/SceneDataFiles.h"
#include "Rendering/TerrainSurfaceLibrary.h"
#include <nlohmann/json.hpp>
#include <fstream>
#include "Tools/Input.h"
#include <lua.hpp>
#include <limits>
namespace engine {
// Lua 只操作场景接口和组件；GPU、物理及资源所有权仍由 C++ 管理。
class SceneBindings final {
public:
    explicit SceneBindings(Scene& scene):scene_(scene){}
    void setInput(const Input& input,bool mouseBlocked,bool keyboardBlocked){input_=&input;mouseBlocked_=mouseBlocked;keyboardBlocked_=keyboardBlocked;}
    void setScriptPath(const std::filesystem::path& path){assets_=LuaPaths::scripts(path).parent_path();sceneData_=SceneDataFiles::folder(path);}
    void clearInput() noexcept { input_=nullptr; }
    void registerAll(lua_State* L){
        lua_newtable(L);
        bind(L,"data_file",guarded<dataFile>);
        bind(L,"spawn",guarded<spawn,true>);
        bind(L,"spawn_particles",guarded<spawnParticles>);
        bind(L,"spawn_soft",guarded<spawnSoft,true>);
        bind(L,"convert_to_soft",guarded<convertToSoft,true>);
        bind(L,"set_terrain",guarded<setTerrain,true>);
        bind(L,"set_pom_shadows",guarded<setPomShadows,true>);
        bind(L,"set_terrain_size",guarded<setTerrainSize,true>);
        bind(L,"read_terrain",guarded<readTerrain>);
        bind(L,"load_terrain_world",guarded<loadTerrainWorld,true>);
        bind(L,"terrain_streaming",guarded<terrainStreaming>);
        bind(L,"terrain_height",guarded<terrainHeight>);
        bind(L,"prefabs",guarded<prefabs>);
        bind(L,"destroy",guarded<destroy,true>);
        bind(L,"remove_point_lights",guarded<removePointLights,true>);
        bind(L,"position",guarded<position>);
        bind(L,"set_velocity",guarded<velocity,true>);
        bind(L,"find",guarded<find>);
        bind(L,"camera",guarded<camera>);
        bind(L,"light",guarded<light>);
        bind(L,"create_camera",guarded<createCamera,true>);
        bind(L,"create_box_collider",guarded<createBoxCollider,true>);
        bind(L,"create_light",guarded<createLight,true>);
        bind(L,"create_point_light",guarded<createPointLight,true>);
        bind(L,"create_spot_light",guarded<createSpotLight,true>);
        bind(L,"create_player",guarded<createPlayer,true>);
        bind(L,"set_active_camera",guarded<activeCamera,true>);
        bind(L,"set_active_light",guarded<activeLight,true>);
        bind(L,"set_position",guarded<setPosition,true>);
        bind(L,"set_rotation",guarded<setRotation,true>);
        bind(L,"set_scale",guarded<setScale,true>);
        bind(L,"set_name",guarded<setName,true>);
        bind(L,"set_instance_id",guarded<setInstanceId,true>);
        bind(L,"set_static",guarded<setStatic,true>);
        bind(L,"set_multi_selection_disabled",guarded<setMultiSelectionDisabled,true>);
        bind(L,"forward",guarded<forward>);
        bind(L,"set_mass",guarded<mass,true>);
        bind(L,"set_physics",guarded<setPhysics,true>);
        bind(L,"set_material",guarded<material,true>);
        bind(L,"set_camera",guarded<setCamera,true>);
        bind(L,"set_light",guarded<setLight,true>);
        lua_setglobal(L,"scene");
        lua_newtable(L);
        bind(L,"enabled",guarded<inputEnabled>);bind(L,"mouse_down",guarded<mouseDown>);
        bind(L,"key_down",guarded<keyDown>);bind(L,"time",guarded<time>);
        lua_setglobal(L,"input");
    }
private:
    std::filesystem::path assets_=Prefab::assetsDirectory(),sceneData_;
    Scene& scene_;const Input* input_=nullptr;bool mouseBlocked_=true,keyboardBlocked_=true;
    void bind(lua_State* L,const char* name,lua_CFunction fn){
        lua_pushlightuserdata(L,this);lua_pushstring(L,name);lua_pushcclosure(L,fn,2);lua_setfield(L,-2,name);
    }
    static Scene& scene(lua_State* L) { return static_cast<SceneBindings*>(lua_touserdata(L,lua_upvalueindex(1)))->scene_; }
    static Object::Id id(lua_State* L) { return static_cast<Object::Id>(luaL_checkinteger(L,1)); }
    static glm::vec3 vector(lua_State* L,int first) {
        return {static_cast<float>(luaL_checknumber(L,first)),static_cast<float>(luaL_checknumber(L,first+1)),static_cast<float>(luaL_checknumber(L,first+2))};
    }
    // No C++ exception may cross the Lua C boundary; errors return nil/false + message.
    static int dataFile(lua_State* L){
        const auto relative=LuaPaths::path(luaL_checkstring(L,1));
        if(relative.empty()||relative.is_absolute()||relative.has_root_name())throw std::runtime_error("Scene data path must be relative.");
        auto* self=static_cast<SceneBindings*>(lua_touserdata(L,lua_upvalueindex(1)));const auto path=self->sceneData_/relative;
        SceneDataFiles::check(path,self->sceneData_);const auto text=LuaPaths::utf8(path);lua_pushlstring(L,text.data(),text.size());return 1;
    }
    static int setInstanceId(lua_State* L){
        const auto objectId=id(L);const std::string key=luaL_checkstring(L,2);if(key.empty()||key.size()>256)throw std::runtime_error("Instance ID must contain 1..256 UTF-8 bytes.");
        auto* object=scene(L).findObject(objectId);if(!object)throw std::runtime_error("Unknown scene object.");const auto persistent="authored:"+key;
        for(const auto& other:scene(L).objects())if(other.get()!=object&&other->persistentId==persistent)throw std::runtime_error("Duplicate scene instance ID.");object->persistentId=persistent;lua_pushboolean(L,true);return 1;
    }
    static int setPomShadows(lua_State* L) {
        luaL_checktype(L,1,LUA_TBOOLEAN);scene(L).setTerrainPomShadowsDefault(lua_toboolean(L,1)!=0);
        lua_pushboolean(L,true);return 1;
    }
    // scene.spawn_particles("water", radius, {{x,y,z,vx,vy,vz}, ...}, optionalSourceId)
    // A flat tuple is a single seed. No table or object is added to the hierarchy.
    static int spawnParticles(lua_State* L){
        auto* physics=scene(L).editorPhysicsWorld();
        if(!physics||!physics->UsesGpu())throw std::runtime_error("Particle emission requires GPU physics");
        const std::string_view id=luaL_checkstring(L,1);
        const particles::MaterialType* type=nullptr;
        for(auto& m:particles::materials)if(id==m.id)type=&m;
        if(!type)throw std::invalid_argument("Unknown particle species");
        const float radius=float(luaL_checknumber(L,2));
        luaL_checktype(L,3,LUA_TTABLE);
        const auto owner=luaL_optinteger(L,4,0);
        if(owner<0)throw std::invalid_argument("Invalid particle source");
        auto& manager=particles::ParticleManager::get(*physics);
        lua_rawgeti(L,3,1);bool batch=lua_istable(L,-1);lua_pop(L,1);
        const auto count=std::min<size_t>(manager.remaining(),batch?lua_rawlen(L,3):1);
        std::vector<particles::Seed> seeds;seeds.reserve(count);
        for(size_t i=0;i<count;i++){
            if(batch)lua_rawgeti(L,3,i+1);else lua_pushvalue(L,3);
            if(!lua_istable(L,-1))throw std::invalid_argument("Expected particle tuple");
            auto len=lua_rawlen(L,-1);
            if(len!=3&&len!=6)throw std::invalid_argument("Expected x,y,z and optional vx,vy,vz");
            float v[6]{};
            for(int j=0;j<int(len);j++){
                lua_rawgeti(L,-1,j+1);
                if(!lua_isnumber(L,-1))throw std::invalid_argument("Expected numeric particle coordinate");
                v[j]=float(lua_tonumber(L,-1));lua_pop(L,1);
            }
            lua_pop(L,1);
            seeds.push_back({{v[0],v[1],v[2]},{v[3],v[4],v[5]}});
        }
        lua_pushinteger(L,manager.append(type->species,radius,seeds,owner));return 1;
    }
    static int spawn(lua_State* L) {
        const char* name=luaL_checkstring(L,1);
        const auto p=vector(L,2);
        const float size=static_cast<float>(luaL_optnumber(L,5,1));
        try {
            bool collision=lua_isnoneornil(L,6)||lua_toboolean(L,6);
            if(lua_istable(L,6)){lua_getfield(L,6,"collision");collision=lua_isnil(L,-1)||lua_toboolean(L,-1);lua_pop(L,1);}
            if(auto* item=scene(L).spawnPrefab(name,p,size,collision)) {
                try {
                    if(lua_istable(L,6)) {
                        lua_getfield(L,6,"terrain");
                        if(lua_istable(L,-1))configureTerrain(L,*item,lua_gettop(L));
                        else if(lua_isboolean(L,-1)){if(lua_toboolean(L,-1))configureTerrain(L,*item,6);}
                        else if(!lua_isnil(L,-1))throw std::invalid_argument("terrain must be boolean or a table.");
                        lua_pop(L,1);
                    } else if(!lua_isnoneornil(L,7))configureTerrain(L,*item,7);
                }catch(...){scene(L).destroyObject(item->id());throw;}
                lua_pushinteger(L,static_cast<lua_Integer>(item->id()));return 1;
            }
            lua_pushnil(L); lua_pushliteral(L,"Unknown prefab or unsupported scene.");
        } catch(const std::exception& e) { lua_pushnil(L); lua_pushstring(L,e.what()); }
        return 2;
    }
    static void configureTerrain(lua_State* L,Object& item,int table) {
        if(!item.meshRenderer||!item.meshRenderer->groundSlab||!item.body)throw std::invalid_argument("Terrain requires a Ground prefab.");
        table=lua_absindex(L,table);auto& mesh=*item.meshRenderer;
        if(lua_istable(L,table)) {
            lua_getfield(L,table,"world");if(!lua_isnil(L,-1)) {
                if(lua_type(L,-1)!=LUA_TSTRING)throw std::invalid_argument("Terrain world must be a file path.");
                const auto path=std::filesystem::u8path(lua_tostring(L,-1));lua_pop(L,1);const auto* bindings=static_cast<SceneBindings*>(lua_touserdata(L,lua_upvalueindex(1)));
                scene(L).loadTerrainWorld(path.is_absolute()?path:bindings->assets_/path,item.id());return;
            }lua_pop(L,1);
        }
        const bool managed=scene(L).terrainWorldSize(item.id()).x>0;
        bool samples=false,requestedResolution=false;
        bool enabled=true,lod=!mesh.terrainEnabled||mesh.terrainLodEnabled;int resolution=mesh.terrain?mesh.terrain->resolution:129;
        float height=0;bool setHeight=false;
        if(lua_isboolean(L,table))enabled=lua_toboolean(L,table)!=0;
        else if(lua_istable(L,table)) {
            lua_getfield(L,table,"resolution");requestedResolution=!lua_isnil(L,-1);lua_pop(L,1);
            lua_getfield(L,table,"lod");if(!lua_isnil(L,-1)){if(!lua_isboolean(L,-1))throw std::invalid_argument("lod must be boolean.");lod=lua_toboolean(L,-1)!=0;}lua_pop(L,1);
            lua_getfield(L,table,"enabled");if(!lua_isnil(L,-1)){if(!lua_isboolean(L,-1))throw std::invalid_argument("enabled must be boolean.");enabled=lua_toboolean(L,-1)!=0;}lua_pop(L,1);
            const float requested=numberField(L,"resolution",float(resolution),TerrainMinimumResolution,TerrainMaximumResolution,table);
            if(std::floor(requested)!=requested)throw std::invalid_argument("Terrain resolution must be an integer.");resolution=int(requested);
            lua_getfield(L,table,"height");setHeight=!lua_isnil(L,-1);lua_pop(L,1);
            height=numberField(L,"height",0,-10000,10000,table);
        }else throw std::invalid_argument("Terrain options must be boolean or a table.");
        std::shared_ptr<const TerrainData> data=mesh.terrain;
        if(!data||setHeight||data->resolution!=resolution) {
            auto next=std::make_shared<TerrainData>(data?data->resampled(resolution):TerrainData(resolution));
            if(setHeight)std::fill(next->heights.begin(),next->heights.end(),height/item.transform().scale.y);data=std::move(next);
        }
        if(lua_istable(L,table)) {
            lua_getfield(L,table,"heights");
            if(!lua_isnil(L,-1)) {
                samples=true;
                if(!lua_istable(L,-1)||lua_rawlen(L,-1)!=std::size_t(resolution)*resolution)throw std::invalid_argument("Terrain heights must contain resolution squared numbers.");
                if(setHeight)throw std::invalid_argument("Use either height or heights for terrain.");
                auto next=std::make_shared<TerrainData>(*data);
                for(std::size_t i=0;i<next->heights.size();++i) {
                    lua_rawgeti(L,-1,static_cast<lua_Integer>(i+1));
                    if(lua_type(L,-1)!=LUA_TNUMBER)throw std::invalid_argument("Terrain heights must be numbers.");
                    const auto height=lua_tonumber(L,-1);lua_pop(L,1);
                    const auto localHeight=height/item.transform().scale.y;
                    if(!std::isfinite(height)||std::abs(height)>10000||!std::isfinite(localHeight)||std::abs(localHeight)>10000)throw std::invalid_argument("Terrain height is out of range.");
                    next->heights[i]=static_cast<float>(localHeight);
                }
                data=std::move(next);
            }
            lua_pop(L,1);
            lua_getfield(L,table,"colors");
            if(!lua_isnil(L,-1)) {
                samples=true;
                if(!lua_istable(L,-1)||lua_rawlen(L,-1)!=data->colors.size())throw std::invalid_argument("Invalid terrain color count.");
                auto next=std::make_shared<TerrainData>(*data);
                for(std::size_t i=0;i<next->colors.size();++i) {
                    lua_rawgeti(L,-1,static_cast<lua_Integer>(i+1));
                    if(!lua_istable(L,-1)||lua_rawlen(L,-1)!=3)throw std::invalid_argument("Invalid terrain color.");
                    for(int channel=0;channel<3;++channel) {
                        lua_rawgeti(L,-1,channel+1);
                        if(lua_type(L,-1)!=LUA_TNUMBER)throw std::invalid_argument("Terrain colors must be numbers.");
                        const auto value=lua_tonumber(L,-1);lua_pop(L,1);
                        if(!std::isfinite(value)||value<0||value>1)throw std::invalid_argument("Terrain color is out of range.");
                        next->colors[i][channel]=static_cast<float>(value);
                    }
                    lua_pop(L,1);
                }
                data=std::move(next);
            }
            lua_pop(L,1);
            lua_getfield(L,table,"texture");
            if(!lua_isnil(L,-1)) {
                if(lua_type(L,-1)!=LUA_TSTRING||managed)throw std::invalid_argument("Texture ID requires a single terrain, not a streamed world.");
                const std::string texture=lua_tostring(L,-1);
                auto& library=TerrainSurfaceLibrary::instance();const auto* bindings=static_cast<SceneBindings*>(lua_touserdata(L,lua_upvalueindex(1)));
                library.initialize(bindings->assets_);if(!library.error.empty())throw std::runtime_error(library.error);
                const auto found=std::find_if(library.surfaces.begin(),library.surfaces.end(),[&](const auto& surface){return surface.id==texture;});
                if(found==library.surfaces.end())throw std::invalid_argument("Unknown terrain texture ID.");
                const int layer=int(found-library.surfaces.begin());
                const auto tile=numberField(L,"tile_meters",found->tileMeters,.1f,1000.f,table),height=numberField(L,"height_meters",found->heightMeters,0.f,2.f,table);
                const auto roughnessScale=numberField(L,"roughness_scale",found->roughnessScale,0.f,2.f,table),roughnessOffset=numberField(L,"roughness_offset",found->roughnessOffset,-1.f,1.f,table),normalStrength=numberField(L,"normal_strength",found->normalStrength,0.f,4.f,table);
                bool pom=found->pom;lua_getfield(L,table,"pom");if(!lua_isnil(L,-1)){if(!lua_isboolean(L,-1))throw std::invalid_argument("pom must be boolean.");pom=lua_toboolean(L,-1)!=0;}lua_pop(L,1);
                auto next=std::make_shared<TerrainData>(*data);TerrainData::SurfaceWeights weights{};weights[layer]=1;
                std::fill(next->surfaces.begin(),next->surfaces.end(),weights);next->surfaceMask=std::uint16_t(1u<<layer);data=std::move(next);samples=true;
                found->tileMeters=tile;found->heightMeters=height;found->pom=pom;found->roughnessScale=roughnessScale;found->roughnessOffset=roughnessOffset;found->normalStrength=normalStrength;library.request(layer);
            }
            lua_pop(L,1);
        }

        if(managed&&!samples&&!setHeight)scene(L).configureTerrain(item,mesh.terrain,enabled);
        else scene(L).configureTerrain(item,std::move(data),enabled);
        if(enabled&&requestedResolution&&scene(L).terrainWorldSize(item.id()).x>0)scene(L).setTerrainResolution(item.id(),resolution);
        mesh.terrainLodEnabled=lod;
    }
    static int setTerrain(lua_State* L){auto& item=object(L);configureTerrain(L,item,2);return success(L);}
    static int setTerrainSize(lua_State* L){const auto owner=id(L);const glm::vec2 size{float(luaL_checknumber(L,2)),float(luaL_checknumber(L,3))};scene(L).resizeTerrainWorld(owner,size);return success(L);}
    static int loadTerrainWorld(lua_State* L) {
        const auto file=std::filesystem::u8path(luaL_checkstring(L,1));
        const auto* bindings=static_cast<SceneBindings*>(lua_touserdata(L,lua_upvalueindex(1)));
        scene(L).loadTerrainWorld(file.is_absolute()?file:bindings->assets_/file);return success(L);
    }
    static int terrainStreaming(lua_State* L) {
        const auto stats=scene(L).terrainStreamingStatistics();lua_createtable(L,0,4);
        lua_pushinteger(L,static_cast<lua_Integer>(stats.tiles));lua_setfield(L,-2,"tiles");lua_pushinteger(L,static_cast<lua_Integer>(stats.detailed));lua_setfield(L,-2,"detailed");
        lua_pushinteger(L,static_cast<lua_Integer>(stats.pending));lua_setfield(L,-2,"pending");lua_pushlstring(L,stats.error.data(),stats.error.size());lua_setfield(L,-2,"error");return 1;
    }
    static int readTerrain(lua_State* L) {
        const auto file=std::filesystem::u8path(luaL_checkstring(L,1));
        const auto* bindings=static_cast<SceneBindings*>(lua_touserdata(L,lua_upvalueindex(1)));
        const auto path=file.is_absolute()?file:bindings->assets_/file;
        if(std::filesystem::file_size(path)>128*1024*1024)throw std::invalid_argument("Terrain JSON is too large.");
        std::ifstream input(path,std::ios::binary);if(!input)throw std::runtime_error("Cannot open terrain JSON.");
        const auto data=nlohmann::json::parse(input);
        if(!data.is_object()||data.at("version")!=1)throw std::invalid_argument("Unsupported terrain JSON version.");
        const auto& size=data.at("resolution");
        if(!size.is_number_integer()||size<TerrainMinimumResolution||size>TerrainMaximumResolution)throw std::invalid_argument("Invalid terrain JSON resolution.");
        const int resolution=size.get<int>();const auto count=std::size_t(resolution)*resolution;
        const auto& heights=data.at("heights");
        if(!heights.is_array()||heights.size()!=count)throw std::invalid_argument("Invalid terrain JSON height count.");
        if(data.contains("enabled")&&!data.at("enabled").is_boolean())throw std::invalid_argument("Invalid terrain JSON enabled state.");
        if(data.contains("lod")&&!data.at("lod").is_boolean())throw std::invalid_argument("Invalid terrain JSON LOD state.");
        lua_createtable(L,0,5);lua_pushboolean(L,data.value("lod",true));lua_setfield(L,-2,"lod");lua_pushinteger(L,resolution);lua_setfield(L,-2,"resolution");
        lua_pushboolean(L,data.value("enabled",true));lua_setfield(L,-2,"enabled");
        lua_createtable(L,static_cast<int>(count),0);
        for(std::size_t i=0;i<count;++i) {
            if(!heights[i].is_number())throw std::invalid_argument("Terrain heights must be numbers.");
            const auto height=heights[i].get<double>();
            if(!std::isfinite(height)||std::abs(height)>10000)throw std::invalid_argument("Terrain height is out of range.");
            lua_pushnumber(L,height);lua_rawseti(L,-2,static_cast<lua_Integer>(i+1));
        }
        lua_setfield(L,-2,"heights");
        if(data.contains("colors")) {
            const auto& colors=data.at("colors");
            if(!colors.is_array()||colors.size()!=count)throw std::invalid_argument("Invalid terrain JSON color count.");
            lua_createtable(L,static_cast<int>(count),0);
            for(std::size_t i=0;i<count;++i) {
                const auto& color=colors[i];if(!color.is_array()||color.size()!=3)throw std::invalid_argument("Invalid terrain color.");
                lua_createtable(L,3,0);
                for(int channel=0;channel<3;++channel) {
                    if(!color[channel].is_number())throw std::invalid_argument("Terrain colors must be numbers.");
                    const auto value=color[channel].get<double>();
                    if(!std::isfinite(value)||value<0||value>1)throw std::invalid_argument("Terrain color is out of range.");
                    lua_pushnumber(L,value);lua_rawseti(L,-2,channel+1);
                }
                lua_rawseti(L,-2,static_cast<lua_Integer>(i+1));
            }
            lua_setfield(L,-2,"colors");
        }
        return 1;
    }

    static int terrainHeight(lua_State* L) {
        auto& item=object(L);if(!item.meshRenderer||!item.meshRenderer->terrainEnabled)throw std::invalid_argument("Object has no enabled terrain.");
        const float x=static_cast<float>(luaL_checknumber(L,2)),z=static_cast<float>(luaL_checknumber(L,3));
        if(!std::isfinite(x)||!std::isfinite(z)||x<0||x>1||z<0||z>1)throw std::invalid_argument("Terrain coordinates must be normalized between 0 and 1.");
        lua_pushnumber(L,scene(L).terrainHeight(item.id(),{x,z}));return 1;
    }
    static int convertToSoft(lua_State* L) {
        auto* item=scene(L).findObject(static_cast<Object::Id>(luaL_checkinteger(L,1)));
        if(!item)throw std::runtime_error("Unknown object to convert.");
        const auto resolution=luaL_optinteger(L,2,4);if(resolution<4||resolution>12)throw std::invalid_argument("Soft precision must be 4..12.");
        const auto ids=scene(L).convertToSoft(*item,static_cast<unsigned>(resolution));lua_createtable(L,static_cast<int>(ids.size()),0);
        for(std::size_t i=0;i<ids.size();++i){lua_pushinteger(L,static_cast<lua_Integer>(ids[i]));lua_rawseti(L,-2,static_cast<lua_Integer>(i+1));}return 1;
    }
    static int spawnSoft(lua_State* L) {
        const std::string_view name=luaL_checkstring(L,1);ModelType type=ModelType::Imported;
        for(int i=0;i<static_cast<int>(ModelType::Imported);++i)if(name==Object::ModelName(static_cast<ModelType>(i)))type=static_cast<ModelType>(i);
        if(type==ModelType::Imported)throw std::invalid_argument("Unknown soft-body primitive.");
        auto* object=scene(L).spawnSoftBody(type,vector(L,2),glm::vec3(0),static_cast<float>(luaL_optnumber(L,5,1)),static_cast<float>(luaL_optnumber(L,6,0)));
        if(!object)throw std::runtime_error("This scene cannot create soft bodies.");return identifier(L,object);
    }
    static void pushVector(lua_State* L,glm::vec3 value) {
        lua_createtable(L,3,0);
        for(int i=0;i<3;++i){lua_pushnumber(L,value[i]);lua_rawseti(L,-2,i+1);}
    }
    static int prefabs(lua_State* L) {
        const std::string_view prefix=luaL_optstring(L,1,"");
        lua_newtable(L);int index=0;
        for(const auto& prefab:Prefab::all()) {
            if(!std::string_view(prefab.modelName).starts_with(prefix))continue;
            ModelData primitive;const auto* model=prefab.imported.get();
            if(!model){primitive=ModelBuilder::Create(prefab.model);model=&primitive;}
            glm::vec3 low(std::numeric_limits<float>::max()),high(std::numeric_limits<float>::lowest());
            for(const auto& vertex:model->vertices) {
                const auto position=vertex.position*prefab.initialScale;
                low=glm::min(low,position);high=glm::max(high,position);
            }
            if(model->vertices.empty()){low=glm::vec3(0);high=glm::vec3(0);}
            lua_createtable(L,0,4);
            lua_pushlstring(L,prefab.name.data(),prefab.name.size());lua_setfield(L,-2,"name");
            lua_pushlstring(L,prefab.modelName.data(),prefab.modelName.size());lua_setfield(L,-2,"model");
            pushVector(L,low);lua_setfield(L,-2,"bounds_min");
            pushVector(L,high);lua_setfield(L,-2,"bounds_max");
            lua_rawseti(L,-2,++index);
        }
        return 1;
    }
    static int removePointLights(lua_State* L) {
        // Snapshot IDs before erasing objects so child removal cannot invalidate iteration.
        std::vector<Object::Id> lights;
        for(const auto& item:scene(L).objects())if(item->pointLight)lights.push_back(item->id());
        lua_Integer removed=0;
        for(auto value:lights)if(scene(L).destroyObject(value))++removed;
        lua_pushinteger(L,removed);return 1;
    }
    static int destroy(lua_State* L) {
        const auto value=id(L);
        try { lua_pushboolean(L,scene(L).destroyObject(value)); return 1; }
        catch(const std::exception& e) { lua_pushboolean(L,false); lua_pushstring(L,e.what()); return 2; }
    }
    static int position(lua_State* L) {
        auto* object=scene(L).findObject(id(L));
        if(!object) { lua_pushnil(L); return 1; }
        const auto p=object->transform().position;
        lua_pushnumber(L,p.x); lua_pushnumber(L,p.y); lua_pushnumber(L,p.z); return 3;
    }
    static int velocity(lua_State* L) {
        const auto value=id(L); const auto v=vector(L,2);
        auto* object=scene(L).findObject(value);
        if(object&&object->softBody){object->softBody->SetVelocity(v);return success(L);}
        if(!object || !object->body) { lua_pushboolean(L,false); lua_pushliteral(L,"Object is unavailable."); return 2; }
        try { object->body->SetVelocity(v); lua_pushboolean(L,true); return 1; }
        catch(const std::exception& e) { lua_pushboolean(L,false); lua_pushstring(L,e.what()); return 2; }
    }

    static SceneBindings& self(lua_State* L) { return *static_cast<SceneBindings*>(lua_touserdata(L,lua_upvalueindex(1))); }
    template<int(*Function)(lua_State*),bool RequireSuccess=false> static int guarded(lua_State* L) {
        int count=0;
        bool failed=false;
        try {
            count=Function(L);
            // 兼容旧接口的 nil/false + 错误消息返回形式。
            failed=count==2&&!lua_toboolean(L,-2)&&lua_type(L,-1)==LUA_TSTRING;
            if(!failed&&RequireSuccess&&count==1&&!lua_toboolean(L,-1)) {
                lua_pushliteral(L,"Operation failed: object or component is unavailable.");failed=true;
            }
        } catch(const std::exception& error) {
            lua_pushstring(L,error.what());failed=true;
        } catch(...) {
            lua_pushliteral(L,"Unknown C++ exception.");failed=true;
        }
        // 已离开 catch，C++ 临时对象已析构，再交给 Lua 的错误机制。
        if(failed)return luaL_error(L,"%s: %s",lua_tostring(L,lua_upvalueindex(2)),lua_tostring(L,-1));
        return count;
    }
    static Object& object(lua_State* L) {
        auto* value=scene(L).findObject(id(L));if(!value)throw std::runtime_error("Object is unavailable.");return *value;
    }
    static int success(lua_State* L){lua_pushboolean(L,true);return 1;}
    static int identifier(lua_State* L,const Object* value){if(value)lua_pushinteger(L,static_cast<lua_Integer>(value->id()));else lua_pushnil(L);return 1;}
    static int find(lua_State* L){
        const char* name=luaL_checkstring(L,1);
        for(const auto& value:scene(L).objects())if(value->name==name)return identifier(L,value.get());
        return identifier(L,nullptr);
    }
    static int camera(lua_State* L){
        auto* active=scene(L).camera();
        for(const auto& value:scene(L).objects())if(active&&value->camera.get()==active)return identifier(L,value.get());
        return identifier(L,nullptr);
    }
    static int light(lua_State* L){
        auto* active=scene(L).light();
        for(const auto& value:scene(L).objects())if(active&&value->light.get()==active)return identifier(L,value.get());
        return identifier(L,nullptr);
    }
    // Static physics-only boxes do not add visible geometry or ray occluders.
    static int createBoxCollider(lua_State* L){
        const char* name=luaL_checkstring(L,1);
        auto* world=scene(L).editorPhysicsWorld();
        if(!world)throw std::runtime_error("Scene has no physics world");
        RigidBodyDesc desc;desc.position=vector(L,2);desc.size=vector(L,5);
        if(!std::isfinite(desc.size.x)||!std::isfinite(desc.size.y)||!std::isfinite(desc.size.z)||
            glm::any(glm::lessThanEqual(desc.size,glm::vec3(0)))||glm::any(glm::greaterThan(desc.size,glm::vec3(1000))))
            throw std::invalid_argument("Collider size must be finite and between 0 and 1000");
        desc.shape=BodyShape::Box;desc.isStatic=true;desc.primitiveCollision=true;
        auto value=std::make_unique<Object>(name);
        value->body=std::make_unique<RigidBody>(*world,desc);
        return identifier(L,&scene(L).addObject(std::move(value)));
    }
    static int createCamera(lua_State* L){
        const char* name=luaL_optstring(L,1,"Camera");auto value=std::make_unique<Object>(name);
        value->camera=std::make_unique<SceneCamera>();return identifier(L,&scene(L).addObject(std::move(value)));
    }
    static int createLight(lua_State* L){
        const char* name=luaL_optstring(L,1,"Light");auto value=std::make_unique<Object>(name);
        value->light=std::make_unique<DirectionalLight>();return identifier(L,&scene(L).addObject(std::move(value)));
    }
    static int createPlayer(lua_State* L){return identifier(L,&scene(L).createPlayer(luaL_optstring(L,1,"玩家")));}
    static int createPointLight(lua_State* L){return identifier(L,&scene(L).createPointLight(luaL_optstring(L,1,"PointLight")));}
    static int createSpotLight(lua_State* L){return identifier(L,&scene(L).createSpotLight(luaL_optstring(L,1,"SpotLight")));}
    static int activeCamera(lua_State* L){lua_pushboolean(L,scene(L).setActiveCamera(id(L)));return 1;}
    static int activeLight(lua_State* L){lua_pushboolean(L,scene(L).setActiveLight(id(L)));return 1;}
    static int setPosition(lua_State* L){
        const auto value=id(L);const auto position=vector(L,2);
        auto* item=scene(L).findObject(value);if(!item)throw std::runtime_error("Object is unavailable.");
        auto transform=item->transform();transform.position=position;item->setTransform(transform);return success(L);
    }
    static int setRotation(lua_State* L){
        const auto value=id(L);const auto rotation=vector(L,2);
        auto* item=scene(L).findObject(value);if(!item)throw std::runtime_error("Object is unavailable.");
        auto transform=item->transform();transform.rotationDegrees=rotation;item->setTransform(transform);return success(L);
    }
    static int setScale(lua_State* L){
        const auto value=id(L);const auto scale=vector(L,2);
        for(int i=0;i<3;++i)if(!std::isfinite(scale[i])||scale[i]<.001f||scale[i]>1000.f)throw std::runtime_error("Scale must be between 0.001 and 1000.");
        auto* item=scene(L).findObject(value);if(!item)throw std::runtime_error("Object is unavailable.");
        if(item->meshRenderer&&item->meshRenderer->terrainOwner==item->id())scene(L).resizeTerrainWorld(item->id(),{scale.x,scale.z});
        else {auto transform=item->transform();transform.scale=scale;item->setTransform(transform);}return success(L);
    }
    static int setName(lua_State* L){
        const char* name=luaL_checkstring(L,2);object(L).name=name;return success(L);
    }
    static int setMultiSelectionDisabled(lua_State* L){
        luaL_checktype(L,2,LUA_TBOOLEAN);auto& item=object(L);
        const bool value=lua_toboolean(L,2)!=0;
        if(item.multiSelectionLocked()&&item.multiSelectionDisabled()!=value)throw std::runtime_error("Multi selection setting is locked.");
        item.setMultiSelectionDisabled(value);return success(L);
    }
    static int setStatic(lua_State* L){
        luaL_checktype(L,2,LUA_TBOOLEAN);auto& item=object(L);
        if(!item.body)throw std::runtime_error("Rigid body is unavailable.");
        const bool value=lua_toboolean(L,2)!=0;
        if(!value&&item.meshRenderer&&item.meshRenderer->groundSlab)throw std::invalid_argument("Ground must remain static.");
        if(item.assembly)item.assembly->setStatic(value);else item.body->SetStatic(value);
        return success(L);
    }
    static int forward(lua_State* L){
        const auto& item=object(L);glm::vec3 direction;
        if(item.camera)direction=item.camera->forward();
        else if(item.light)direction=item.light->direction();
        else direction=glm::normalize(glm::vec3(item.matrix()*glm::vec4(0,0,-1,0)));
        lua_pushnumber(L,direction.x);lua_pushnumber(L,direction.y);lua_pushnumber(L,direction.z);return 3;
    }
    static int mass(lua_State* L){
        const auto value=id(L);const float mass=static_cast<float>(luaL_checknumber(L,2));
        auto* item=scene(L).findObject(value);if(item&&item->softBody){item->softBody->SetMass(mass);return success(L);}
        if(!item||!item->body)throw std::runtime_error("Rigid body is unavailable.");
        item->body->SetMass(mass);return success(L);
    }
    static int setPhysics(lua_State* L){
        luaL_checktype(L,2,LUA_TTABLE);auto& item=object(L);
        if(item.softBody){
            item.softBody->SetMaterial(numberField(L,"stiffness",item.softBody->GetBaseStiffness(),.001f,10),numberField(L,"poisson_ratio",item.softBody->GetPhysicalMaterial().getPoissons(),0,.49f));return success(L);
        }
        if(!item.body)throw std::runtime_error("Rigid body is unavailable.");
        const auto current=item.body->GetProperties();
        const float stat=numberField(L,"static_friction",current.staticFriction,0,10);
        const float dyn=numberField(L,"dynamic_friction",current.dynamicFriction,0,10);
        const float bounce=numberField(L,"restitution",current.restitution,0,1);
        const float linear=numberField(L,"linear_damping",current.linearDamping,0,100);
        const float angular=numberField(L,"angular_damping",current.angularDamping,0,100);
        item.body->SetMaterial(stat,dyn,bounce);
        if(!current.isStatic)item.body->SetDamping(linear,angular);
        return success(L);
    }
    static int material(lua_State* L){
        const auto value=id(L);const char* name=luaL_checkstring(L,2);
        auto* item=scene(L).findObject(value);const auto* definition=MaterialLibrary::find(name);
        if(!item||!item->meshRenderer||!definition)throw std::runtime_error("Object mesh or material is unavailable.");
        if(!lua_isnoneornil(L,3))luaL_checktype(L,3,LUA_TTABLE);
        auto settings=definition->settings;auto color=definition->color;auto surface=definition->surface;
        if(!lua_isnoneornil(L,3)) {
            color=vectorField(L,"color",color,0,1,3);
            settings.tiling.x=numberField(L,"tilingX",settings.tiling.x,.001f,10000,3);
            settings.tiling.y=numberField(L,"tilingY",settings.tiling.y,.001f,10000,3);
            settings.metallic=numberField(L,"metallic",settings.metallic,0,1,3);
            settings.roughness=numberField(L,"roughness",settings.roughness,0,1,3);
            settings.ambient=numberField(L,"ambient",settings.ambient,0,2,3);
            settings.diffuse=numberField(L,"diffuse",settings.diffuse,0,2,3);
            settings.emissiveColor=vectorField(L,"emissiveColor",settings.emissiveColor,0,1,3);
            settings.emissiveStrength=numberField(L,"emissiveStrength",settings.emissiveStrength,0,1000,3);
            surface.x=numberField(L,"specular",surface.x,0,1,3);
            surface.y=numberField(L,"shininess",surface.y,1,1024,3);
        }
        auto& mesh=*item->meshRenderer;mesh.material=std::move(settings);mesh.color=color;mesh.surface=surface;
        return success(L);
    }
    static float numberField(lua_State* L,const char* key,float old,float low,float high,int table=2){
        lua_getfield(L,table,key);
        if(lua_isnil(L,-1)){lua_pop(L,1);return old;}
        if(lua_type(L,-1)!=LUA_TNUMBER)throw std::runtime_error(std::string("Expected number: ")+key);
        const auto value=lua_tonumber(L,-1);lua_pop(L,1);
        if(!std::isfinite(value)||value<low||value>high)throw std::runtime_error(std::string("Out of range: ")+key);
        return static_cast<float>(value);
    }
    static glm::vec3 vectorField(lua_State* L,const char* key,glm::vec3 old,float low=-1e8f,float high=1e8f,int table=2){
        lua_getfield(L,table,key);if(lua_isnil(L,-1)){lua_pop(L,1);return old;}
        if(!lua_istable(L,-1)||lua_rawlen(L,-1)!=3)throw std::runtime_error(std::string("Expected three numbers: ")+key);
        for(int i=0;i<3;++i){
            lua_rawgeti(L,-1,i+1);
            if(lua_type(L,-1)!=LUA_TNUMBER)throw std::runtime_error("Invalid vector component.");
            const auto value=lua_tonumber(L,-1);lua_pop(L,1);
            if(!std::isfinite(value)||value<low||value>high)throw std::runtime_error("Vector component out of range.");
            old[i]=static_cast<float>(value);
        }
        lua_pop(L,1);return old;
    }
    static int setCamera(lua_State* L){
        const auto idValue=id(L);luaL_checktype(L,2,LUA_TTABLE);
        auto* item=scene(L).findObject(idValue);if(!item||!item->camera)throw std::runtime_error("Camera is unavailable.");
        auto value=*item->camera;
        value.position=vectorField(L,"position",value.position);
        value.yaw=numberField(L,"yaw",value.yaw,-1e8f,1e8f);value.pitch=numberField(L,"pitch",value.pitch,-89,89);
        lua_getfield(L,2,"target");const bool hasTarget=!lua_isnil(L,-1);lua_pop(L,1);
        if(hasTarget)value.lookAt(vectorField(L,"target",value.position+value.forward()));
        value.fieldOfView=numberField(L,"fov",value.fieldOfView,1,120);
        value.nearPlane=numberField(L,"near",value.nearPlane,.0001f,1e7f);
        value.farPlane=numberField(L,"far",value.farPlane,.001f,1e8f);
        value.moveSpeed=numberField(L,"move_speed",value.moveSpeed,0,10000);
        if(value.farPlane<=value.nearPlane)throw std::runtime_error("far must be greater than near.");
        *item->camera=value;return success(L);
    }
    static int setLight(lua_State* L){
        const auto idValue=id(L);luaL_checktype(L,2,LUA_TTABLE);
        auto* item=scene(L).findObject(idValue);
        if(item&&(item->pointLight||item->spotLight)) {
            PointLight value=item->spotLight?static_cast<const PointLight&>(*item->spotLight):*item->pointLight;
            value.color=vectorField(L,"color",value.color,0,1);
            value.intensity=numberField(L,"intensity",value.intensity,0,1000);
            value.radius=numberField(L,"radius",value.radius,0,100);
            lua_getfield(L,2,"range");const bool hasRange=!lua_isnil(L,-1);lua_pop(L,1);
            value.range=numberField(L,"range",value.range,0,100000);if(hasRange)value.unlimitedRange=false;
            lua_getfield(L,2,"unlimited_range");if(!lua_isnil(L,-1)){if(!lua_isboolean(L,-1))throw std::runtime_error("Expected boolean: unlimited_range");value.unlimitedRange=lua_toboolean(L,-1)!=0;}lua_pop(L,1);
            lua_getfield(L,2,"enabled");if(!lua_isnil(L,-1)){if(!lua_isboolean(L,-1))throw std::runtime_error("Expected boolean: enabled");value.enabled=lua_toboolean(L,-1)!=0;}lua_pop(L,1);
            if(item->spotLight){auto spot=*item->spotLight;static_cast<PointLight&>(spot)=value;spot.innerDegrees=numberField(L,"inner_angle",spot.innerDegrees,0,89.9f);spot.outerDegrees=numberField(L,"outer_angle",spot.outerDegrees,.01f,89.9f);if(spot.innerDegrees>spot.outerDegrees)throw std::runtime_error("inner_angle must not exceed outer_angle.");*item->spotLight=spot;}
            else *item->pointLight=value;
            return success(L);
        }
        if(!item||!item->light)throw std::runtime_error("Light is unavailable.");
        auto value=*item->light;
        value.azimuth=numberField(L,"azimuth",value.azimuth,-std::numeric_limits<float>::max(),std::numeric_limits<float>::max());
        value.elevation=numberField(L,"elevation",value.elevation,-std::numeric_limits<float>::max(),std::numeric_limits<float>::max());
        value.color=vectorField(L,"color",value.color,0,1);
        value.intensity=numberField(L,"intensity",value.intensity,0,1000);
        value.angularDiameter=numberField(L,"angular_diameter",value.angularDiameter,0,20);*item->light=value;return success(L);
    }
    static int inputEnabled(lua_State* L){const auto& ctx=self(L);lua_pushboolean(L,ctx.input_&&ctx.input_->focused()&&!ctx.mouseBlocked_);return 1;}
    static int mouseDown(lua_State* L){
        const char* name=luaL_checkstring(L,1);int button;
        if(std::string_view(name)=="left")button=GLFW_MOUSE_BUTTON_LEFT;
        else if(std::string_view(name)=="middle")button=GLFW_MOUSE_BUTTON_MIDDLE;
        else if(std::string_view(name)=="right")button=GLFW_MOUSE_BUTTON_RIGHT;
        else throw std::runtime_error("Unknown mouse button.");
        const auto& ctx=self(L);lua_pushboolean(L,ctx.input_&&ctx.input_->focused()&&!ctx.mouseBlocked_&&ctx.input_->mouseDown(button));return 1;
    }
    static int keyDown(lua_State* L){
        const auto key=luaL_checkinteger(L,1);if(key<GLFW_KEY_SPACE||key>GLFW_KEY_LAST)throw std::runtime_error("Invalid GLFW key code.");
        const auto& ctx=self(L);lua_pushboolean(L,ctx.input_&&ctx.input_->focused()&&!ctx.keyboardBlocked_&&ctx.input_->keyDown(static_cast<int>(key)));return 1;
    }
    static int time(lua_State* L){lua_pushnumber(L,glfwGetTime());return 1;}

};
} // namespace engine
