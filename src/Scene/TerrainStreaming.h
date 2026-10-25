#pragma once
#include "Scene/Scene.h"
#include "Scene/TerrainDefinition.h"
#include "Rendering/TerrainSurfaceLibrary.h"
#include "Rendering/TerrainWorldLod.h"
#include <nlohmann/json.hpp>
#include <fstream>
#include <future>
#include <chrono>
#include <set>
#include <execution>
#include <limits>

namespace engine {
class TerrainStreaming final {
public:
    explicit TerrainStreaming(Scene& scene,const std::filesystem::path& path,Object* existing=nullptr):scene_(scene) {
        if(std::filesystem::file_size(path)>32*1024*1024)throw std::invalid_argument("Terrain world manifest is too large.");
        std::ifstream file(path);const auto manifest=nlohmann::json::parse(file);
        if(manifest.at("version")!=1||manifest.at("type")!="terrain_world")throw std::invalid_argument("Invalid terrain world manifest.");
        lodScale_=manifest.value("lod_scale",6.f);if(!std::isfinite(lodScale_)||lodScale_<4||lodScale_>32)throw std::invalid_argument("Invalid world LOD distance scale.");
        tileSize_=manifest.at("tile_size").get<float>();loadRadius_=manifest.value("load_radius",tileSize_*1.25f);
        if(!std::isfinite(tileSize_)||tileSize_<1||tileSize_>10000||!std::isfinite(loadRadius_)||loadRadius_<tileSize_*lodScale_*.25f||loadRadius_>tileSize_*4)throw std::invalid_argument("Invalid terrain streaming distances.");
        if(manifest.contains("generator")){generator_=std::make_shared<TerrainGenerator>(manifest.at("generator"),path.parent_path());if(generator_->resolution(tileSize_)<=65)throw std::invalid_argument("Generated world tiles require more than 65 samples per side.");}
        auto definition=std::make_shared<TerrainDefinition>();definition->tileSize=tileSize_;definition->loadRadius=loadRadius_;definition->lodScale=lodScale_;definition->generator=generator_;
        if(manifest.contains("base_texture")){
            if(!generator_||!manifest.at("base_texture").is_string())throw std::invalid_argument("Base texture requires a generated terrain world and a texture ID.");
            auto& library=TerrainSurfaceLibrary::instance();if(!library.error.empty())throw std::runtime_error(library.error);
            const auto id=manifest.at("base_texture").get<std::string>();const auto found=std::find_if(library.surfaces.begin(),library.surfaces.end(),[&](const auto& surface){return surface.id==id;});
            if(found==library.surfaces.end())throw std::invalid_argument("Unknown terrain base texture: "+id);
            definition->baseSurfaceLayer=int(found-library.surfaces.begin());library.request(definition->baseSurfaceLayer);
        }
        const auto& entries=manifest.at("tiles");if(!entries.is_array()||entries.empty()||entries.size()>4096)throw std::invalid_argument("Invalid terrain world tile count.");
        std::set<std::pair<int,int>> coordinates;
        for(const auto& entry:entries) {
            Tile tile;tile.x=entry.at("x").get<int>();tile.z=entry.at("z").get<int>();
            if(std::abs(double(tile.x))>1024||std::abs(double(tile.z))>1024||!coordinates.emplace(tile.x,tile.z).second)throw std::invalid_argument("Invalid terrain tile coordinate.");
            std::shared_ptr<TerrainData> preview;
            if(generator_)preview=definition->generate(tile.x,tile.z,65);
            else {
                tile.path=path.parent_path()/std::filesystem::u8path(entry.at("file").get<std::string>());
                if(!std::filesystem::is_regular_file(tile.path))throw std::invalid_argument("Missing terrain tile: "+tile.path.string());
                preview=decode(entry.at("preview"));
            }
            preview->lodRangeScale=lodScale_;tile.preview=std::move(preview);tile.expected=tile.preview;tiles_.push_back(std::move(tile));
        }
        int minX=1024,minZ=1024,maxX=-1024,maxZ=-1024;
        for(const auto& tile:tiles_){minX=std::min(minX,tile.x);minZ=std::min(minZ,tile.z);maxX=std::max(maxX,tile.x);maxZ=std::max(maxZ,tile.z);}
        definition->resolution=generator_?generator_->resolution(tileSize_):1025;definition->center={float(minX+maxX+1)*.5f,float(minZ+maxZ+1)*.5f};
        auto* root=existing?existing:scene_.spawnPrefab("Ground",{definition->center.x*tileSize_,0,definition->center.y*tileSize_},1,false);
        if(!root)throw std::runtime_error("Cannot create terrain root.");
        try{initialize(*root,definition,glm::vec2(maxX-minX+1,maxZ-minZ+1)*tileSize_);}catch(...){if(!existing)scene_.destroyObject(root->id());throw;}
        if(!existing)root->name="Terrain";
    }
    TerrainStreaming(Scene& scene,Object& root,std::shared_ptr<const TerrainData> data):scene_(scene) {
        const auto scale=root.body->GetProperties().scale;auto definition=std::make_shared<TerrainDefinition>();definition->groundDepth=scale.y;definition->seedDimensions={scale.x,scale.z};
        auto seed=std::make_shared<TerrainData>(*data);if(scale.y!=1)for(std::size_t i=0;i<seed->heights.size();++i)seed->heights[i]=std::as_const(data->heights)[i]*scale.y;definition->seed=seed;
        definition_=definition;tileSize_=definition->tileSize;gridCenter_=definition->center;
        const auto count=[&](float size){return std::max(1,int(std::ceil((size/tileSize_-1)*.5f))*2+1);};const int width=count(scale.x),depth=count(scale.z);
        if(std::int64_t(width)*depth>4096)throw std::invalid_argument("Terrain exceeds the tile capacity.");
        for(int z=(1-depth)/2;z<=(depth-1)/2;++z)for(int x=(1-width)/2;x<=(width-1)/2;++x){Tile tile;tile.x=x;tile.z=z;tile.preview=definition->generate(x,z,65);tile.expected=tile.preview;tiles_.push_back(std::move(tile));}
        initialize(root,definition,{scale.x,scale.z});
    }
    TerrainStreaming(Scene& scene,Object& root,std::shared_ptr<const TerrainDefinition> definition):scene_(scene),rootId_(root.id()){
        definition_=std::move(definition);tileSize_=definition_->tileSize;loadRadius_=definition_->loadRadius;lodScale_=definition_->lodScale;gridCenter_=definition_->center;generator_=definition_->generator;rootMatrix_=root.matrix();
        const auto inverse=glm::inverse(worldTransform());
        for(const auto& object:scene_.objects())if(object->id()!=rootId_&&object->meshRenderer&&object->meshRenderer->terrainOwner==rootId_){
            auto& mesh=*object->meshRenderer;if(!mesh.terrain)throw std::runtime_error("Saved terrain tile has no samples.");
            const auto center=glm::vec3(inverse*object->matrix()*glm::vec4(0,0,0,1));Tile tile;tile.id=object->id();tile.x=int(std::round(center.x/tileSize_-.5f));tile.z=int(std::round(center.z/tileSize_-.5f));tile.preview=mesh.terrain;tile.expected=mesh.terrain;tile.path=mesh.terrainSourceFile;tile.matrix=object->matrix();tile.surface=mesh.surface;tile.color=mesh.color;tile.material=mesh.material;tiles_.push_back(std::move(tile));
        }
        applyDefinition(definition_);synchronize();
    }
    Object::Id owner()const{return rootId_;}
    bool active()const {const auto* root=scene_.findObject(rootId_);return root&&root->meshRenderer&&root->meshRenderer->terrainEnabled&&root->meshRenderer->terrainOwner==rootId_;}
    TerrainWorldLod* world(){return active()?world_.get():nullptr;}
    int resolution()const{return definition_?definition_->resolution:1025;}
    void setResolution(int value,const std::function<void(Object&)>& capture={}) {
        if(value<TerrainMinimumResolution||value>TerrainMaximumResolution)throw std::invalid_argument("Invalid terrain resolution.");if(value==resolution())return;
        auto definition=std::make_shared<TerrainDefinition>(*definition_);definition->resolution=value;
        std::vector<std::pair<Object*,std::shared_ptr<TerrainData>>> edits;
        for(const auto& tile:tiles_)if(auto* object=scene_.findObject(tile.id)){
            const auto& before=object->meshRenderer->terrain;const bool generated=before->isGenerated()&&(definition->generator||definition->seed);
            // Keep distant previews cheap, but apply the requested resolution to
            // a small one-tile terrain and to every already detailed tile now.
            const int samples=generated&&tiles_.size()>1&&before==tile.preview?std::min(value,before->resolution):value;
            edits.emplace_back(object,generated?definition->generate(tile.x,tile.z,samples):std::make_shared<TerrainData>(before->resampled(value)));
        }
        for(auto& [object,data]:edits){if(capture)capture(*object);data->visibleBounds=object->meshRenderer->terrain->visibleBounds;object->setTerrain(std::move(data),true);}
        auto* root=scene_.findObject(rootId_);if(capture)capture(*root);root->meshRenderer->terrainDefinition=definition;synchronize();
    }
    void assign(std::shared_ptr<const TerrainData> data) {
        auto definition=std::make_shared<TerrainDefinition>(*definition_);definition->generator.reset();definition->baseSurfaceLayer=-1;definition->seed=std::move(data);definition->seedDimensions=size(rootId_);
        std::vector<std::pair<Object*,std::shared_ptr<TerrainData>>> edits;
        for(const auto& tile:tiles_)if(auto* object=scene_.findObject(tile.id))edits.emplace_back(object,definition->generate(tile.x,tile.z,std::min(resolution(),object->meshRenderer->terrain->resolution)));
        for(auto& [object,data]:edits){data->visibleBounds=object->meshRenderer->terrain->visibleBounds;object->setTerrain(std::move(data),true);}
        auto& mesh=*scene_.findObject(rootId_)->meshRenderer;mesh.terrain=definition->seed;mesh.terrainDefinition=definition;synchronize();
    }
    void enabled(bool value) {
        auto* root=scene_.findObject(rootId_);if(!root)return;
        if(value){root->body->SetTerrainRootGeometry();if(!active())root->meshRenderer->terrainLodEnabled=true;root->meshRenderer->terrainOwner=rootId_;root->meshRenderer->terrainEnabled=true;}
        else {const auto dimensions=size(rootId_);root->body->SetTerrainGeometry(nullptr,{dimensions.x,definition_->groundDepth,dimensions.y});root->meshRenderer->terrainOwner=0;root->meshRenderer->terrainEnabled=false;}
        synchronize();
    }
    float height(glm::vec2 uv)const {
        const auto p=gridCenter_*tileSize_+(uv-.5f)*size(rootId_);float result=0;
        const int x=std::clamp(int(std::floor(p.x/tileSize_)),region_.x,region_.z),z=std::clamp(int(std::floor(p.y/tileSize_)),region_.y,region_.w);
        if(const auto index=tileIndex(x,z);index<tiles_.size())if(const auto* object=scene_.findObject(tiles_[index].id)){const auto& data=*object->meshRenderer->terrain;return data.isGenerated()&&(definition_->seed||generator_)?definition_->sample(p.x,p.y).first:data.sample(p.x/tileSize_-x-.5f,p.y/tileSize_-z-.5f);}
        return result;
    }
    bool sample(Object::Id id,glm::vec2 point,float& height)const {
        if(id!=rootId_)return false;
        const auto transform=worldTransform();const auto local=glm::vec3(inverseWorldTransform(transform)*glm::vec4(point.x,transform[3].y,point.y,1));point={local.x,local.z};
        const auto extent=size(rootId_)*.5f;if(glm::any(glm::greaterThan(glm::abs(point-gridCenter_*tileSize_),extent)))return false;
        const int x=std::clamp(int(std::floor(point.x/tileSize_)),region_.x,region_.z),z=std::clamp(int(std::floor(point.y/tileSize_)),region_.y,region_.w);
        if(const auto index=tileIndex(x,z);index<tiles_.size())if(auto* object=scene_.findObject(tiles_[index].id)) {
            const auto& data=object->meshRenderer->terrain;
            height=(generator_||definition_->seed)&&data->isGenerated()?definition_->sample(point.x,point.y).first:data->sample(point.x/tileSize_-x-.5f,point.y/tileSize_-z-.5f);height=(transform*glm::vec4(point.x,height,point.y,1)).y;return true;
        }
        return false;
    }
    void reset(Object::Id id,const std::function<void(Object&)>& capture) {
        if(id!=rootId_)throw std::invalid_argument("Unknown terrain world.");
        for(const auto& tile:tiles_)if(auto* object=scene_.findObject(tile.id)){capture(*object);auto data=std::make_shared<TerrainData>(std::min(65,resolution()));data->lodRangeScale=lodScale_;object->setTerrain(std::move(data),true);}
        synchronize();
    }
    void brush(Object::Id id,std::span<const glm::vec3> points,const TerrainBrush& brush,float dt,bool invert,const std::function<void(Object&)>& capture) {
        if(id!=rootId_||points.empty()||!std::isfinite(brush.radius)||brush.radius<=0)return;
        if(const auto* root=scene_.findObject(rootId_);root&&(root->matrix()!=rootMatrix_||root->meshRenderer->terrainDefinition!=definition_||scene_.objectRevision()!=synchronizedRevision_))synchronize();
        const auto inverse=inverseWorldTransform(worldTransform());std::map<std::size_t,std::size_t> candidates;std::vector<std::vector<std::size_t>> affected(points.size());
        for(std::size_t pointIndex=0;pointIndex<points.size();++pointIndex){const auto& point=points[pointIndex];const auto local=glm::vec3(inverse*glm::vec4(point,1));if(!std::isfinite(local.x)||!std::isfinite(local.y)||!std::isfinite(local.z))continue;
            const auto limit=[&](double value,int low,int high){return int(std::clamp(std::floor(value/tileSize_),double(low),double(high)));};
            const int x0=limit(double(local.x)-brush.radius,region_.x,region_.z),x1=limit(double(local.x)+brush.radius,region_.x,region_.z);
            const int z0=limit(double(local.z)-brush.radius,region_.y,region_.w),z1=limit(double(local.z)+brush.radius,region_.y,region_.w);
            for(int z=z0;z<=z1;++z)for(int x=x0;x<=x1;++x){const auto delta=glm::max(glm::abs(glm::vec2(local.x,local.z)-glm::vec2(x+.5f,z+.5f)*tileSize_)-tileSize_*.5f,glm::vec2(0));if(glm::dot(delta,delta)<brush.radius*brush.radius)if(const auto index=tileIndex(x,z);index<tiles_.size()){candidates.try_emplace(index,std::numeric_limits<std::size_t>::max());affected[pointIndex].push_back(index);}}
        }
        struct Edit {Tile* tile;Object* object;std::shared_ptr<TerrainData> data;glm::mat4 inverse;glm::vec3 scale;};std::vector<Edit> edits;
        edits.reserve(candidates.size());
        for(auto& [index,editIndex]:candidates){auto& tile=tiles_[index];auto* object=scene_.findObject(tile.id);if(!object)continue;
            const int resolution=this->resolution();
            if(object->meshRenderer->terrain->resolution<resolution) {
                const bool pristine=object->meshRenderer->terrain->isGenerated()||object->meshRenderer->terrain==tile.preview;
                auto detailed=pristine?((generator_||definition_->seed)?definition_->generate(tile.x,tile.z,resolution):read(tile.path)):std::make_shared<TerrainData>(object->meshRenderer->terrain->resampled(resolution));
                if(detailed->resolution!=resolution)detailed=std::make_shared<TerrainData>(detailed->resampled(resolution));
                detailed->visibleBounds=object->meshRenderer->terrain->visibleBounds;
                detailed->lodRangeScale=lodScale_;object->setTerrain(detailed,true);if(pristine)tile.expected=detailed;
            }
            capture(*object);editIndex=edits.size();edits.push_back({&tile,object,std::make_shared<TerrainData>(*object->meshRenderer->terrain),glm::inverse(object->terrainMatrix()),object->transform().scale});
        }
        for(std::size_t pointIndex=0;pointIndex<points.size();++pointIndex) {
            const auto& point=points[pointIndex];auto& relevant=affected[pointIndex];
            if(!std::isfinite(point.x)||!std::isfinite(point.y)||!std::isfinite(point.z))continue;
            for(auto& index:relevant)index=candidates.at(index);std::erase_if(relevant,[&](auto index){return index>=edits.size();});std::sort(relevant.begin(),relevant.end());
            for(auto index:relevant){auto& edit=edits[index];const auto local=glm::vec3(edit.inverse*glm::vec4(point,1));auto localBrush=brush;localBrush.targetHeight=((edit.inverse*glm::vec4(point.x,brush.targetHeight,point.z,1)).y-.5f)*edit.scale.y;edit.data->brush(local,edit.scale,localBrush,dt/points.size(),invert);}
            if(relevant.size()<2)continue;
            std::map<std::tuple<int,int,int>,std::tuple<float,glm::vec3,TerrainData::SurfaceWeights>> edges;
            for(auto index:relevant){auto& edit=edits[index];const int n=edit.data->resolution;
                const auto local=glm::vec3(edit.inverse*glm::vec4(point,1));const auto scale=edit.scale;
                const auto low=glm::clamp(glm::ivec2(glm::floor((glm::vec2(local.x,local.z)-glm::vec2(brush.radius)/glm::vec2(scale.x,scale.z)+.5f)*float(n-1))),glm::ivec2(0),glm::ivec2(n-1));
                const auto high=glm::clamp(glm::ivec2(glm::ceil((glm::vec2(local.x,local.z)+glm::vec2(brush.radius)/glm::vec2(scale.x,scale.z)+.5f)*float(n-1))),glm::ivec2(0),glm::ivec2(n-1));
                const auto share=[&](int x,int z){const auto i=edit.data->index(x,z);const auto& data=std::as_const(*edit.data);const auto key=std::tuple(edit.tile->x*(n-1)+x,edit.tile->z*(n-1)+z,n);const auto [entry,inserted]=edges.emplace(key,std::tuple(data.heights[i],data.colors[i],data.surfaces[i]));if(!inserted){if(data.heights[i]!=std::get<0>(entry->second))edit.data->heights[i]=std::get<0>(entry->second);if(data.colors[i]!=std::get<1>(entry->second))edit.data->colors[i]=std::get<1>(entry->second);if(data.surfaces[i]!=std::get<2>(entry->second))edit.data->surfaces[i]=std::get<2>(entry->second);}};
                for(int i=low.x;i<=high.x;++i){if(low.y==0)share(i,0);if(high.y==n-1)share(i,n-1);}
                for(int i=std::max(1,low.y);i<=std::min(n-2,high.y);++i){if(low.x==0)share(0,i);if(high.x==n-1)share(n-1,i);}
            }
        }
        for(auto& edit:edits){const auto& before=*edit.object->meshRenderer->terrain;if(!edit.data->heights.sharesStorage(before.heights)||!edit.data->colors.sharesStorage(before.colors)||!edit.data->surfaces.sharesStorage(before.surfaces)){if(edit.data->heights.sharesStorage(before.heights))edit.object->meshRenderer->terrain=std::move(edit.data);else edit.object->setTerrain(std::move(edit.data),true);}}
        std::vector<TerrainWorldLod::Update> updates;updates.reserve(edits.size());for(const auto& edit:edits)updates.push_back({edit.tile->x,edit.tile->z,edit.tile->id,edit.object->meshRenderer->terrain,edit.tile->preview});
        if(!world_->updateSources(updates))synchronize();
    }
    glm::vec2 size(Object::Id id)const {
        if(const auto* root=scene_.findObject(rootId_);root&&id==rootId_)return root->meshRenderer->terrainDimensions;
        bool found=id==rootId_&&scene_.findObject(rootId_);int minX=1025,minZ=1025,maxX=-1025,maxZ=-1025;
        for(const auto& tile:tiles_)if(scene_.findObject(tile.id)){found|=tile.id==id;minX=std::min(minX,tile.x);minZ=std::min(minZ,tile.z);maxX=std::max(maxX,tile.x);maxZ=std::max(maxZ,tile.z);}
        return found?glm::vec2(maxX-minX+1,maxZ-minZ+1)*tileSize_:glm::vec2(0);
    }
    void beginResize(){resizeDeferred_=true;}
    void finishResize() {
        if(!resizeDeferred_)return;
        for(const auto& tile:tiles_)if(auto* object=scene_.findObject(tile.id)) {
            if(object->meshRenderer->terrainResizeHidden)scene_.destroyObject(tile.id);
            else if(resizeDirty_.contains(tile.id))object->syncTerrainCollision();
        }
        resizeDirty_.clear();resizeDeferred_=false;synchronized_=false;synchronize();
    }
    void resize(Object::Id id,glm::vec2 dimensions,const std::function<void(Object&)>& capture={}) {
        if(const auto* root=scene_.findObject(rootId_);root&&(root->matrix()!=rootMatrix_||root->meshRenderer->terrainDefinition!=definition_||scene_.objectRevision()!=synchronizedRevision_))synchronize();
        if(!generator_&&!definition_->seed)throw std::logic_error("文件地形暂不支持自动生成扩展区域。");
        for(int axis=0;axis<2;++axis)if(!std::isfinite(dimensions[axis])||dimensions[axis]<=0||dimensions[axis]>tileSize_*4096)throw std::invalid_argument("地形尺寸无效。");
        const auto count=[&](float dimension,float center){const int parity=int(std::round(center*2))&1;return std::max(parity?1:2,int(std::ceil((dimension/tileSize_-parity)*.5f))*2+parity);};
        const int width=count(dimensions.x,gridCenter_.x),depth=count(dimensions.y,gridCenter_.y);
        if(std::int64_t(width)*depth>4096)throw std::invalid_argument("地形范围最多支持 4096 个数据块。");
        const bool found=id==rootId_&&scene_.findObject(rootId_);
        const int minX=int(std::round(gridCenter_.x-width*.5f)),minZ=int(std::round(gridCenter_.y-depth*.5f));
        const int maxX=minX+width-1,maxZ=minZ+depth-1;
        if(!found)throw std::invalid_argument("Terrain region no longer exists.");
        if(minX < -1024||minZ < -1024||maxX>1024||maxZ>1024)throw std::invalid_argument("地形范围超出坐标限制。");
        if(region_==glm::ivec4(minX,minZ,maxX,maxZ)) {auto* root=scene_.findObject(rootId_);if(capture)capture(*root);root->meshRenderer->terrainDimensions=dimensions;synchronize(capture);return;}
        std::set<std::pair<int,int>> occupied;
        for(const auto& tile:tiles_)if(scene_.findObject(tile.id))occupied.emplace(tile.x,tile.z);
        std::vector<Tile> created;
        const auto inverse=glm::inverse(worldTransform());std::vector<glm::vec2> physicalPositions;
        for(const auto& object:scene_.objects())if((object->body&&!object->body->GetProperties().isStatic)||object->softBody){const auto p=glm::vec3(inverse*glm::vec4(object->transform().position,1));physicalPositions.emplace_back(p.x,p.z);}
        for(int z=minZ;z<=maxZ;++z)for(int x=minX;x<=maxX;++x)if(!occupied.contains({x,z})){Tile tile;tile.x=x;tile.z=z;created.push_back(std::move(tile));}
        const auto prepare=[&](Tile& tile){const auto center=glm::vec2(tile.x+.5f,tile.z+.5f)*tileSize_;bool nearPhysics=false;for(const auto& p:physicalPositions)nearPhysics|=glm::length(glm::max(glm::abs(p-center)-tileSize_*.5f,glm::vec2(0)))<128;auto preview=definition_->generate(tile.x,tile.z,std::min(resolution(),nearPhysics?65:17));preview->lodRangeScale=lodScale_;tile.preview=std::move(preview);tile.expected=tile.preview;};
        if(created.size()>=8)std::for_each(std::execution::par,created.begin(),created.end(),prepare);else std::for_each(created.begin(),created.end(),prepare);
        tiles_.reserve(tiles_.size()+created.size());
        try {
            for(auto& added:created) {
                auto* object=scene_.spawnPrefab("Ground",{(added.x+.5f)*tileSize_,0,(added.z+.5f)*tileSize_},tileSize_,false);
                if(!object)throw std::runtime_error("Ground prefab is required for terrain streaming.");
                added.id=object->id();object->name="Terrain "+std::to_string(added.x)+", "+std::to_string(added.z);
                setResizeTerrain(*object,added.preview);object->meshRenderer->terrainOwner=rootId_;const auto& rootMesh=*scene_.findObject(rootId_)->meshRenderer;object->meshRenderer->material=rootMesh.material;object->meshRenderer->color=rootMesh.color;object->meshRenderer->surface=rootMesh.surface;
                added.matrix=worldTransform()*object->matrix();object->setTransform(Object::fromMatrix(added.matrix));added.matrix=object->matrix();added.material=object->meshRenderer->material;added.surface=object->meshRenderer->surface;added.color=object->meshRenderer->color;
            }
        }catch(...){for(const auto& tile:created)if(tile.id)scene_.destroyObject(tile.id);throw;}
        for(const auto& tile:tiles_)if(tile.x<minX||tile.x>maxX||tile.z<minZ||tile.z>maxZ)if(auto* object=scene_.findObject(tile.id)){if(capture)capture(*object);if(resizeDeferred_)object->meshRenderer->terrainResizeHidden=true;else scene_.destroyObject(tile.id);}
        for(auto& tile:created){if(tile.preview->resolution<std::min(65,resolution()))previewQueue_[tile.id]={tile.x,tile.z};tiles_.push_back(std::move(tile));}
        auto* root=scene_.findObject(rootId_);if(capture)capture(*root);root->meshRenderer->terrainDimensions=dimensions;
        synchronize(capture);
        updatePreviews();
    }
    void synchronize(const std::function<void(Object&)>& capture={}) {
        if(!world_)return;
        const auto* root=scene_.findObject(rootId_);
        if(!active()){synchronized_=false;for(const auto& tile:tiles_)if(auto* object=scene_.findObject(tile.id))object->setSceneEnabled(false);return;}
        synchronizePhysicsMaterial();
        const auto& rootMesh=*root->meshRenderer;
        if(synchronized_&&synchronizedRevision_==scene_.objectRevision()&&root->matrix()==rootMatrix_&&rootMesh.terrainDefinition==definition_&&rootMesh.terrainDimensions==synchronizedDimensions_&&rootMesh.material==synchronizedMaterial_&&rootMesh.color==synchronizedColor_&&rootMesh.surface==synchronizedSurface_&&rootMesh.terrainLodEnabled==synchronizedLod_&&rootMesh.terrainLodStrength==synchronizedStrength_){
            bool unchanged=true;
            for(const auto& tile:tiles_){const auto* object=scene_.findObject(tile.id);if(!object)continue;const auto& mesh=*object->meshRenderer;
                if(mesh.terrain!=tile.synchronizedData||object->body->poseRevision()!=tile.synchronizedPose||!object->body->GetActor()->getScene()||mesh.material!=rootMesh.material||mesh.color!=rootMesh.color||mesh.surface!=rootMesh.surface||mesh.terrainLodEnabled!=rootMesh.terrainLodEnabled||mesh.terrainLodStrength!=rootMesh.terrainLodStrength){unchanged=false;break;}
            }
            if(unchanged)return;
        }
        if(root->meshRenderer->terrainDefinition!=definition_)applyDefinition(root->meshRenderer->terrainDefinition);
        for(const auto& tile:tiles_)if(auto* object=scene_.findObject(tile.id))object->setSceneEnabled(true);
        if(root&&root->matrix()!=rootMatrix_){const auto delta=root->matrix()*glm::inverse(rootMatrix_);for(auto& tile:tiles_)if(auto* object=scene_.findObject(tile.id)){tile.matrix=delta*tile.matrix;object->setTransform(Object::fromMatrix(tile.matrix));tile.matrix=object->matrix();}rootMatrix_=root->matrix();}
        world_->setTransform(worldTransform());
        world_->setStrength(root->meshRenderer->terrainLodStrength);
        const auto half=size(rootId_)*.5f;const auto low=gridCenter_*tileSize_-half,high=gridCenter_*tileSize_+half;
        world_->setBounds({low,high});
        struct ClipUpdate {std::shared_ptr<TerrainData> data;std::vector<physx::PxHeightFieldSample> samples;float step=0,offset=0;};
        std::vector<ClipUpdate> clips;std::unordered_map<Object::Id,std::size_t> clipIndices;
        for(const auto& tile:tiles_) {
            auto* object=scene_.findObject(tile.id);if(!object)continue;
            const bool hidden=(tile.x+1)*tileSize_<=low.x||tile.x*tileSize_>=high.x||(tile.z+1)*tileSize_<=low.y||tile.z*tileSize_>=high.y;
            object->meshRenderer->terrainResizeHidden=hidden;
            if(hidden)continue;
            const auto& before=object->meshRenderer->terrain;const auto center=glm::vec2(tile.x+.5f,tile.z+.5f)*tileSize_;
            const glm::vec4 clip{glm::max((low-center)/tileSize_,glm::vec2(-.5f)),glm::min((high-center)/tileSize_,glm::vec2(.5f))};
            if(before->visibleBounds==clip)continue;
            ClipUpdate update;update.data=std::make_shared<TerrainData>(*before);update.data->visibleBounds=clip;
            const auto* actor=object->body->GetActor();physx::PxShape* shape=nullptr;
            if(!resizeDeferred_&&actor->getNbShapes()==1&&actor->getShapes(&shape,1)&&shape->getGeometry().getType()==physx::PxGeometryType::eHEIGHTFIELD) {
                const auto& geometry=static_cast<const physx::PxHeightFieldGeometry&>(shape->getGeometry());
                if(geometry.heightField->getNbRows()==physx::PxU32(before->resolution)&&geometry.heightField->getNbColumns()==physx::PxU32(before->resolution)) {
                    const float scale=object->body->GetProperties().scale.y;update.step=geometry.heightScale/scale;update.offset=shape->getLocalPose().p.y/scale-.5f-object->body->GetCollisionOffset().y;
                }
            }
            clipIndices.emplace(tile.id,clips.size());clips.push_back(std::move(update));
        }
        const auto prepare=[](ClipUpdate& update){if(update.data->visibleBounds==glm::vec4(-.5f,-.5f,.5f,.5f)&&update.step>0&&!HeightFieldCollision::resample(*update.data,update.step,update.offset,update.samples))update.samples.clear();};
        if(!resizeDeferred_){if(clips.size()>=8)std::for_each(std::execution::par,clips.begin(),clips.end(),prepare);else std::for_each(clips.begin(),clips.end(),prepare);}
        std::vector<TerrainWorldLod::Source> sources;bool compatible=true;
        region_={1025,1025,-1025,-1025};
        for(auto& tile:tiles_) {
            auto* object=scene_.findObject(tile.id);
            if(!object||object->meshRenderer->terrainResizeHidden)continue;
            region_.x=std::min(region_.x,tile.x);region_.y=std::min(region_.y,tile.z);region_.z=std::max(region_.z,tile.x);region_.w=std::max(region_.w,tile.z);
            if(object->meshRenderer->terrain->isGenerated()&&object->meshRenderer->terrain!=tile.expected){tile.expected=object->meshRenderer->terrain;if(tile.expected->resolution<=65)tile.preview=tile.expected;}
            const auto center=glm::vec2(tile.x+.5f,tile.z+.5f)*tileSize_;
            const glm::vec4 clip{glm::max((low-center)/tileSize_,glm::vec2(-.5f)),glm::min((high-center)/tileSize_,glm::vec2(.5f))};
            if(object->meshRenderer->terrain->visibleBounds!=clip) {
                if(capture)capture(*object);
                const auto before=object->meshRenderer->terrain;auto& update=clips[clipIndices.at(tile.id)];const auto& data=update.data;
                setResizeTerrain(*object,data,update.samples);
                if(tile.preview==before)tile.preview=data;
                if(tile.expected==before)tile.expected=data;
            }
            if(tile.preview->visibleBounds!=clip){auto data=std::make_shared<TerrainData>(*tile.preview);data->visibleBounds=clip;if(tile.expected==tile.preview)tile.expected=data;tile.preview=std::move(data);}
            if(root&&root->meshRenderer&&tile.id!=rootId_){auto& mesh=*object->meshRenderer;const auto& source=*root->meshRenderer;if(mesh.material!=source.material)mesh.material=source.material;mesh.color=source.color;mesh.surface=source.surface;mesh.terrainLodEnabled=source.terrainLodEnabled;mesh.terrainLodStrength=source.terrainLodStrength;}
            const bool active=object&&object->meshRenderer&&object->meshRenderer->terrainEnabled&&object->meshRenderer->terrain;
            std::uint64_t group=0;
            if(active){const auto& mesh=*object->meshRenderer;compatible&=mesh.terrainLodEnabled&&object->matrix()==tile.matrix;if(!mesh.material.renderEquivalent(tile.material)||mesh.color!=tile.color||mesh.surface!=tile.surface)group=rootId_;}
            sources.push_back({tile.x,tile.z,tile.id,active,active?object->meshRenderer->terrain:tile.preview,tile.preview,group});
            tile.synchronizedData=object->meshRenderer->terrain;tile.synchronizedPose=object->body->poseRevision();
        }
        if(!compatible)for(auto& source:sources)source.active=false;
        world_->sources(std::move(sources));
        synchronizedRevision_=scene_.objectRevision();
        synchronizedDimensions_=rootMesh.terrainDimensions;synchronizedMaterial_=rootMesh.material;synchronizedColor_=rootMesh.color;synchronizedSurface_=rootMesh.surface;synchronizedLod_=rootMesh.terrainLodEnabled;synchronizedStrength_=rootMesh.terrainLodStrength;synchronized_=true;
    }
    void clear(){if(scene_.findObject(rootId_))scene_.destroyObject(rootId_);for(const auto& tile:tiles_)if(scene_.findObject(tile.id))scene_.destroyObject(tile.id);tiles_.clear();}
    TerrainStreamingStatistics statistics()const {
        if(!active())return {};
        TerrainStreamingStatistics s;s.pending=(pending_.valid()?1:0)+(previewPending_.valid()?1:0)+previewQueue_.size()+previewReady_.size();s.error=error_;
        for(const auto& tile:tiles_)if(auto* o=scene_.findObject(tile.id)){++s.tiles;if(o->meshRenderer->terrain!=tile.preview)++s.detailed;}
        return s;
    }
    void update() {
        if(active())synchronizePhysicsMaterial();
        if(resizeDeferred_)return;
        if(!active()){synchronize();return;}
        if(auto* root=scene_.findObject(rootId_);root&&root->meshRenderer->terrainDefinition!=definition_)synchronize();
        updatePreviews();
        if(auto* root=scene_.findObject(rootId_);root&&root->matrix()!=rootMatrix_)synchronize();
        if(!scene_.camera())return;
        const auto camera=scene_.camera()->position;
        const auto cameraNow=std::chrono::steady_clock::now();
        glm::vec3 predicted=camera;
        if(cameraSampled_){
            const float seconds=std::chrono::duration<float>(cameraNow-cameraTime_).count();
            const auto movement=camera-lastCamera_;
            const float travel=glm::length(movement);
            // Ignore teleports/pauses. Keep the prefetch envelope bounded and
            // prioritize within the existing load radius instead of growing it.
            if(seconds>=.001f&&seconds<=.25f&&travel>0&&travel<tileSize_*.5f)
                predicted+=movement*(std::min(travel/seconds*(prepareSeconds_+.05f),tileSize_*.25f)/travel);
        }
        lastCamera_=camera;cameraTime_=cameraNow;cameraSampled_=true;
        const auto inverse=glm::inverse(worldTransform());
        const auto distance=[&](const Tile& tile,glm::vec3 p){p=glm::vec3(inverse*glm::vec4(p,1));auto center=glm::vec2((tile.x+.5f)*tileSize_,(tile.z+.5f)*tileSize_);return glm::length(glm::max(glm::abs(glm::vec2(p.x,p.z)-center)-glm::vec2(tileSize_*.5f),glm::vec2(0)));};
        std::vector<glm::vec3> physicalPositions;
        for(const auto& object:scene_.objects())if((object->body&&!object->body->GetProperties().isStatic)||object->softBody||object->player)physicalPositions.push_back(object->transform().position);
        const auto physicsNeeded=[&](const Tile& tile){for(auto p:physicalPositions)if(distance(tile,p)<1024)return true;return false;};
        if(pending_.valid()&&pending_.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
            auto& tile=tiles_.at(pendingTile_);
            try {
                const float elapsed=std::chrono::duration<float>(cameraNow-pendingStarted_).count();
                prepareSeconds_=glm::mix(prepareSeconds_,std::clamp(elapsed,.01f,1.f),.2f);
                auto ready=pending_.get();auto data=std::move(ready.data);auto* object=scene_.findObject(tile.id);
                if(object&&pendingDefinition_==definition_&&object->meshRenderer->terrain==tile.expected&&(distance(tile,camera)<loadRadius_+tileSize_*.5f||physicsNeeded(tile))) {
                    data->visibleBounds=object->meshRenderer->terrain->visibleBounds;
                    if(data->resolution<=tile.preview->resolution)throw std::runtime_error("Detailed terrain must have a higher resolution than its preview.");
                    object->setTerrain(data,true,{},std::move(ready.collision));object->meshRenderer->terrainLodGpu.reset();tile.expected=std::move(data);
                }
            }catch(const std::exception& e){error_=e.what();tile.failed=true;}
        }
        float nearest=std::numeric_limits<float>::max();std::size_t candidate=tiles_.size();
        for(std::size_t i=0;i<tiles_.size();++i) {
            auto& tile=tiles_[i];auto* object=scene_.findObject(tile.id);if(!object||!object->meshRenderer->terrainEnabled)continue;
            const bool edited=!object->meshRenderer->terrain->isGenerated()&&object->meshRenderer->terrain!=tile.expected;
            const bool selected=scene_.isSelected(tile.id);const float d=distance(tile,camera);const bool needed=physicsNeeded(tile);
            if(!edited&&!selected&&!needed&&tile.expected!=tile.preview&&d>loadRadius_+tileSize_*.5f) {
                object->setTerrain(tile.preview,true);object->meshRenderer->terrainLodGpu.reset();tile.expected=tile.preview;
            }
            // Nearby physics remains highest priority; among visible candidates,
            // bring tiles along the motion direction in before reaching them.
            const float priority=(needed?-tileSize_*8:0)+std::min(d,distance(tile,predicted))+d*.05f;
            if(!edited&&!tile.failed&&tile.expected==tile.preview&&tile.preview->resolution<resolution()&&(needed||d<loadRadius_)&&priority<nearest){nearest=priority;candidate=i;}
        }
        if(!pending_.valid()&&candidate<tiles_.size()) {
            pendingTile_=candidate;const auto path=tiles_[candidate].path;const auto scale=lodScale_;
            pendingDefinition_=definition_;
            const auto definition=definition_;const int x=tiles_[candidate].x,z=tiles_[candidate].z;
            const auto* object=scene_.findObject(tiles_[candidate].id);
            const float verticalScale=object->body->GetProperties().scale.y;
            const auto bounds=object->meshRenderer->terrain->visibleBounds;
            const auto* physicsScene=object->body->GetActor()->getScene();
            const bool tiled=physicsScene&&physicsScene->getFlags().isSet(physx::PxSceneFlag::eENABLE_GPU_DYNAMICS);
            pendingStarted_=cameraNow;
            pending_=std::async(std::launch::async,[path,scale,definition,x,z,verticalScale,bounds,tiled]{
                auto data=(definition->generator||definition->seed)?definition->generate(x,z,definition->resolution):read(path);
                if(data->resolution!=definition->resolution)data=std::make_shared<TerrainData>(data->resampled(definition->resolution));
                data->lodRangeScale=scale;data->visibleBounds=bounds;
                std::shared_ptr<const HeightFieldCollision::Prepared> collision;
                if(data->visibleBounds==glm::vec4(-.5f,-.5f,.5f,.5f))collision=HeightFieldCollision::prepare(*data,verticalScale,tiled);
                return PendingTerrain{std::move(data),std::move(collision)};
            });
        }
    }
    static std::shared_ptr<TerrainData> read(const std::filesystem::path& path) {
        if(std::filesystem::file_size(path)>128*1024*1024)throw std::invalid_argument("Terrain tile is too large.");
        std::ifstream file(path);return decode(nlohmann::json::parse(file));
    }
private:
    // The root owns the editable physics material; internal collision tiles
    // inherit it, including newly created tiles and actors restored by undo.
    void synchronizePhysicsMaterial() {
        const auto* root=scene_.findObject(rootId_);if(!root||!root->body)return;
        const auto p=root->body->GetProperties();const glm::vec3 material(p.staticFriction,p.dynamicFriction,p.restitution);
        if(physicsMaterialValid_&&physicsMaterial_==material&&physicsMaterialRevision_==scene_.objectRevision())return;
        for(const auto& tile:tiles_)if(auto* object=scene_.findObject(tile.id);object&&object->body)
            object->body->SetMaterial(material.x,material.y,material.z);
        physicsMaterial_=material;physicsMaterialRevision_=scene_.objectRevision();physicsMaterialValid_=true;
    }
    glm::vec3 physicsMaterial_{0};std::uint64_t physicsMaterialRevision_=0;bool physicsMaterialValid_=false;
    bool resizeDeferred_=false;
    std::set<Object::Id> resizeDirty_;
    void setResizeTerrain(Object& object,std::shared_ptr<const TerrainData> data,std::span<const physx::PxHeightFieldSample> prepared={}) {
        if(!resizeDeferred_){object.setTerrain(std::move(data),true,prepared);return;}
        resizeDirty_.insert(object.id());
        auto& mesh=*object.meshRenderer;if(!mesh.terrainEnabled)mesh.terrainLodEnabled=true;
        mesh.terrain=std::move(data);mesh.terrainEnabled=true;mesh.terrainGpu.reset();mesh.terrainGpuSource.reset();
    }
    void applyDefinition(std::shared_ptr<const TerrainDefinition> definition) {
        if(!definition)throw std::logic_error("Missing terrain definition.");
        const bool changed=definition_&&definition_!=definition;
        definition_=std::move(definition);tileSize_=definition_->tileSize;loadRadius_=definition_->loadRadius;lodScale_=definition_->lodScale;gridCenter_=definition_->center;generator_=definition_->generator;
        if(changed&&(generator_||definition_->seed))for(auto& tile:tiles_)if(auto* object=scene_.findObject(tile.id)){const auto& data=object->meshRenderer->terrain;auto preview=definition_->generate(tile.x,tile.z,std::min(65,resolution()));preview->visibleBounds=data->visibleBounds;tile.preview=std::move(preview);if(data->isGenerated()){tile.expected=data;if(data->resolution<=std::min(65,resolution()))tile.preview=data;}tile.failed=false;}
        TerrainWorldLod::Sampler sampler;if(generator_||definition_->seed){auto source=definition_;sampler=[source](double x,double z){return source->sample(x,z);};}
        world_=std::make_unique<TerrainWorldLod>(tileSize_,lodScale_,generator_,std::move(sampler),definition_->cells());
    }
    void initialize(Object& root,std::shared_ptr<const TerrainDefinition> definition,glm::vec2 dimensions) {
        rootId_=root.id();applyDefinition(std::move(definition));auto pose=root.transform();pose.scale=glm::vec3(1);const auto base=pose.matrix()*glm::translate(glm::mat4(1),glm::vec3(-gridCenter_.x*tileSize_,0,-gridCenter_.y*tileSize_));
        std::vector<Object::Id> created;
        try {
            for(auto& tile:tiles_) {
                auto* object=scene_.spawnPrefab("Ground",{(tile.x+.5f)*tileSize_,0,(tile.z+.5f)*tileSize_},tileSize_,false);if(!object)throw std::runtime_error("Ground prefab is required for terrain.");
                created.push_back(object->id());tile.id=object->id();object->meshRenderer->terrainSourceFile=tile.path;object->name="Terrain "+std::to_string(tile.x)+", "+std::to_string(tile.z);object->setTerrain(tile.preview,true);
                auto& mesh=*object->meshRenderer;mesh.material=root.meshRenderer->material;mesh.color=root.meshRenderer->color;mesh.surface=root.meshRenderer->surface;mesh.terrainLodEnabled=root.meshRenderer->terrainLodEnabled;mesh.terrainOwner=rootId_;
                object->setTransform(Object::fromMatrix(base*object->matrix()));tile.matrix=object->matrix();tile.material=mesh.material;tile.color=mesh.color;tile.surface=mesh.surface;
            }
            std::shared_ptr<const TerrainData> rootData=definition_->seed;
            if(!rootData){auto data=std::make_shared<TerrainData>(17);definition_->applyBaseSurface(*data);rootData=std::move(data);}
            root.body->SetTerrainRootGeometry();rootMatrix_=root.matrix();auto& mesh=*root.meshRenderer;mesh.terrain=std::move(rootData);mesh.terrainLodEnabled=true;mesh.terrainEnabled=true;mesh.terrainOwner=rootId_;mesh.terrainDimensions=dimensions;mesh.terrainDefinition=definition_;mesh.terrainGpu.reset();mesh.terrainLodGpu.reset();
        }catch(...){for(auto id:created)scene_.destroyObject(id);throw;}
        synchronize();
    }
    struct PreviewResult {Object::Id id;std::shared_ptr<TerrainData> data;std::shared_ptr<const TerrainDefinition> definition;};
    std::map<Object::Id,std::pair<int,int>> previewQueue_;
    std::future<std::vector<PreviewResult>> previewPending_;
    std::vector<PreviewResult> previewReady_;
    void updatePreviews() {
        if(resizeDeferred_)return;
        if(previewPending_.valid()&&previewPending_.wait_for(std::chrono::seconds(0))==std::future_status::ready)try {
            auto results=previewPending_.get();for(auto& result:results)previewReady_.push_back(std::move(result));
        }catch(const std::exception& e){error_=e.what();}
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::milliseconds(2);
        for(int applied=0;applied<4&&!previewReady_.empty()&&std::chrono::steady_clock::now()<deadline;++applied) {
            auto result=std::move(previewReady_.back());previewReady_.pop_back();
            if(auto* object=scene_.findObject(result.id);result.definition==definition_&&object&&object->meshRenderer&&object->meshRenderer->terrain->isGenerated()&&object->meshRenderer->terrain->resolution<std::min(65,resolution())) {
                result.data->visibleBounds=object->meshRenderer->terrain->visibleBounds;
                for(auto& tile:tiles_)if(tile.id==result.id){object->setTerrain(result.data,true);tile.preview=result.data;tile.expected=result.data;break;}
            }
        }
        if(!previewPending_.valid()&&!previewQueue_.empty()) {
            std::vector<std::tuple<Object::Id,int,int>> jobs;
            while(!previewQueue_.empty()&&jobs.size()<8){auto it=previewQueue_.begin();if(scene_.findObject(it->first))jobs.emplace_back(it->first,it->second.first,it->second.second);previewQueue_.erase(it);}
            if(!jobs.empty()){const auto definition=definition_;const float scale=lodScale_;previewPending_=std::async(std::launch::async,[jobs=std::move(jobs),definition,scale]{std::vector<PreviewResult> results;for(const auto& [id,x,z]:jobs){auto data=definition->generate(x,z,std::min(65,definition->resolution));data->lodRangeScale=scale;results.push_back({id,std::move(data),definition});}return results;});}
        }
    }
    struct Tile {int x=0,z=0;Object::Id id=0;bool failed=false;glm::mat4 matrix{1};glm::vec2 surface{.25f,32};glm::vec3 color{1};MaterialSettings material;std::filesystem::path path;std::shared_ptr<const TerrainData> preview,expected,synchronizedData;std::uint64_t synchronizedPose=0;};
    std::shared_ptr<const TerrainDefinition> definition_;
    std::shared_ptr<const TerrainDefinition> pendingDefinition_;
    std::uint64_t synchronizedRevision_=0;
    bool synchronized_=false,synchronizedLod_=true;float synchronizedStrength_=1;glm::vec2 synchronizedDimensions_{0},synchronizedSurface_{0};glm::vec3 synchronizedColor_{0};MaterialSettings synchronizedMaterial_;
    mutable std::uint64_t lookupRevision_=std::numeric_limits<std::uint64_t>::max();
    mutable std::size_t lookupSize_=0;
    mutable std::unordered_map<std::uint64_t,std::size_t> tileLookup_;
    mutable glm::mat4 inverseTransformSource_{0},inverseTransform_{1};
    const glm::mat4& inverseWorldTransform(const glm::mat4& transform)const {if(transform!=inverseTransformSource_){inverseTransformSource_=transform;inverseTransform_=glm::inverse(transform);}return inverseTransform_;}
    static std::uint64_t tileKey(int x,int z){return (std::uint64_t(std::uint32_t(x))<<32)|std::uint32_t(z);}
    std::size_t tileIndex(int x,int z)const {
        if(lookupRevision_!=scene_.objectRevision()||lookupSize_!=tiles_.size()) {tileLookup_.clear();tileLookup_.reserve(tiles_.size());for(std::size_t i=0;i<tiles_.size();++i)if(scene_.findObject(tiles_[i].id))tileLookup_[tileKey(tiles_[i].x,tiles_[i].z)]=i;lookupRevision_=scene_.objectRevision();lookupSize_=tiles_.size();}
        const auto found=tileLookup_.find(tileKey(x,z));return found==tileLookup_.end()?tiles_.size():found->second;
    }
    Scene& scene_;Object::Id rootId_=0;float tileSize_=4096,loadRadius_=6656,lodScale_=6;std::vector<Tile> tiles_;
    glm::vec2 gridCenter_{0};glm::mat4 rootMatrix_{1};
    glm::ivec4 region_{1025,1025,-1025,-1025};
    glm::mat4 worldTransform()const {const auto* root=scene_.findObject(rootId_);return root?root->matrix()*glm::translate(glm::mat4(1),glm::vec3(-gridCenter_.x*tileSize_,0,-gridCenter_.y*tileSize_)):glm::mat4(1);}
    std::shared_ptr<const TerrainGenerator> generator_;
    std::unique_ptr<TerrainWorldLod> world_;
    glm::vec3 lastCamera_{0};bool cameraSampled_=false;float prepareSeconds_=.2f;
    std::chrono::steady_clock::time_point cameraTime_{},pendingStarted_{};
    struct PendingTerrain {std::shared_ptr<TerrainData> data;std::shared_ptr<const HeightFieldCollision::Prepared> collision;};
    std::future<PendingTerrain> pending_;std::size_t pendingTile_=0;std::string error_;
    static std::shared_ptr<TerrainData> decode(const nlohmann::json& json) {
        if(json.at("version")!=1||!json.at("resolution").is_number_integer())throw std::invalid_argument("Invalid terrain tile format.");
        auto data=std::make_shared<TerrainData>(json.at("resolution").get<int>());const auto& heights=json.at("heights");
        if(!heights.is_array()||heights.size()!=data->heights.size())throw std::invalid_argument("Invalid terrain tile heights.");
        for(std::size_t i=0;i<heights.size();++i){if(!heights[i].is_number())throw std::invalid_argument("Invalid terrain tile height.");const double h=heights[i].get<double>();if(!std::isfinite(h)||std::abs(h)>10000)throw std::invalid_argument("Invalid terrain tile height.");data->heights[i]=float(h);}
        if(json.contains("colors")){const auto& colors=json.at("colors");if(!colors.is_array()||colors.size()!=data->colors.size())throw std::invalid_argument("Invalid terrain tile colors.");for(std::size_t i=0;i<colors.size();++i){if(!colors[i].is_array()||colors[i].size()!=3)throw std::invalid_argument("Invalid terrain tile color.");for(int c=0;c<3;++c){if(!colors[i][c].is_number())throw std::invalid_argument("Invalid terrain tile color.");double value=colors[i][c].get<double>();if(!std::isfinite(value)||value<0||value>1)throw std::invalid_argument("Invalid terrain tile color.");data->colors[i][c]=float(value);}}}
        data->skirtDepth=64;return data;
    }
};
}
