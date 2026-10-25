#pragma once
#include "Rendering/TerrainLod.h"
#include "Diagnostics/RasterDiagnostics.h"
#include "Scene/TerrainGenerator.h"
#include <unordered_map>
#include <set>
#include <functional>
#include <span>
#include <chrono>

namespace engine {
class TerrainWorldLod final {
public:
    struct Source {int x=0,z=0;std::uint64_t id=0;bool active=true;std::shared_ptr<const TerrainData> data,preview;std::uint64_t group=0;};
    struct Update {int x=0,z=0;std::uint64_t id=0;std::shared_ptr<const TerrainData> data,preview;};
    struct Patch {int x=0,z=0,span=0;glm::mat4 matrix{1};const Mesh* mesh=nullptr;std::uint64_t owner=0;bool operator==(const Patch&)const=default;};
    struct Statistics {std::size_t neighborQueries=0,preparedNodes=0,culledNodes=0,newRefinements=0,deferredRefinements=0;};
    using Sampler=std::function<std::pair<float,glm::vec3>(double,double)>;
    TerrainWorldLod(float tileSize,float range,std::shared_ptr<const TerrainGenerator> generator,Sampler sampler={},int cells=1024):tileSize_(tileSize),range_(range),sourceCells_(cells),generator_(std::move(generator)),sampler_(std::move(sampler)){}
    void sources(std::vector<Source> sources) {
        const int oldMinX=minX_,oldMinZ=minZ_;
        std::vector<glm::vec4> dirtyRegions;
        bool layout=sources.size()!=sources_.size(),changed=layout;
        if(!layout)for(std::size_t i=0;i<sources.size();++i){const auto& a=sources[i];const auto& b=sources_[i];if(a.x!=b.x||a.z!=b.z||a.id!=b.id||a.active!=b.active||a.group!=b.group)layout=true;if(!sameSurface(a,b)||layout)changed=true;}
        if(!changed){sources_=std::move(sources);return;}
        if(layout){ids_.clear();groups_.clear();drawOwners_.clear();}
        else for(std::size_t i=0;i<sources.size();++i)if(!sameSurface(sources[i],sources_[i]))addDirty(sources[i],sources_[i],dirtyRegions);
        auto previous=std::move(sources_);sources_=std::move(sources);++revision_;if(layout)++selectionRevision_;
        if(layout) {
            ++descriptorRevision_;
            minX_=minZ_=1024;int maxX=-1024,maxZ=-1024;
            for(const auto& source:sources_){minX_=std::min(minX_,source.x);minZ_=std::min(minZ_,source.z);maxX=std::max(maxX,source.x);maxZ=std::max(maxZ,source.z);if(source.active)ids_.insert(source.id);}
            if(generator_||sampler_){minX_=int(std::floor(float(minX_)/32))*32;minZ_=int(std::floor(float(minZ_)/32))*32;}
            rootTiles_=1;while(rootTiles_<std::max(maxX-minX_+1,maxZ-minZ_+1))rootTiles_*=2;
            tileCells_=sourceCells_;spacing_=tileSize_/tileCells_;
            grid_.assign(std::size_t(rootTiles_)*rootTiles_,-1);owner_=0;
            for(std::size_t i=0;i<sources_.size();++i)if(sources_[i].active){const auto& source=sources_[i];grid_[std::size_t(source.z-minZ_)*rootTiles_+source.x-minX_]=int(i);if(!owner_)owner_=source.id;if(groups_.emplace(source.group,source.id).second)drawOwners_.insert(source.id);}
            remapNodes(previous,oldMinX,oldMinZ);
        }
        else updateNodes(dirtyRegions);
    }
    bool updateSources(std::span<const Update> updates) {
        for(const auto& update:updates){const int index=sourceAt(update.x-minX_,update.z-minZ_);if(index<0||sources_[index].id!=update.id)return false;}
        std::vector<glm::vec4> dirtyRegions;
        for(const auto& update:updates){auto& source=sources_[sourceAt(update.x-minX_,update.z-minZ_)];auto next=source;next.data=update.data;next.preview=update.preview;if(!sameSurface(next,source))addDirty(next,source,dirtyRegions);source=std::move(next);}
        if(!dirtyRegions.empty()){++revision_;updateNodes(dirtyRegions);}return true;
    }
private:
    void addDirty(const Source& next,const Source& before,std::vector<glm::vec4>& regions)const {
        const float x=float((next.x-minX_)*tileCells_),z=float((next.z-minZ_)*tileCells_);
        if(next.data&&before.data&&next.data->resolution==before.data->resolution){const auto dirty=next.data->changedBounds(*before.data);const float scale=float(tileCells_)/(next.data->resolution-1);if(dirty.x<=dirty.z)regions.emplace_back(x+(dirty.x-1)*scale,z+(dirty.y-1)*scale,x+(dirty.z+1)*scale,z+(dirty.w+1)*scale);}
        else regions.emplace_back(x-1,z-1,x+tileCells_+1,z+tileCells_+1);
    }
    void updateNodes(std::span<const glm::vec4> dirtyRegions) {
        if(nodes_.empty()||dirtyRegions.empty())return;
        selectionSlack_=0;
        std::set<Node*> affected;const int extent=rootTiles_*tileCells_;
        for(const auto& dirty:dirtyRegions) {
            if((dirty.z-dirty.x+64)*(dirty.w-dirty.y+64)/1024>nodes_.size()) {
                for(auto& [key,node]:nodes_)if(node.data&&node.x<=dirty.z&&node.z<=dirty.w&&node.x+node.span>=dirty.x&&node.z+node.span>=dirty.y)affected.insert(&node);
            } else for(int span=32;span<=extent;span*=2) {
                const int x0=std::clamp(int(std::ceil(dirty.x/span))-1,0,extent/span-1),x1=std::clamp(int(std::floor(dirty.z/span)),0,extent/span-1);
                const int z0=std::clamp(int(std::ceil(dirty.y/span))-1,0,extent/span-1),z1=std::clamp(int(std::floor(dirty.w/span)),0,extent/span-1);
                for(int z=z0;z<=z1;++z)for(int x=x0;x<=x1;++x)if(auto found=nodes_.find({x*span,z*span,span});found!=nodes_.end()&&found->second.data)affected.insert(&found->second);
            }
        }
        for(auto* current:affected){auto& node=*current;
            std::shared_ptr<TerrainData> next;
            for(const auto& dirty:dirtyRegions) {
                if(node.x>dirty.z||node.z>dirty.w||node.x+node.span<dirty.x||node.z+node.span<dirty.y)continue;
                const int stride=node.span/32;
                const int x0=std::clamp(int(std::ceil((dirty.x-node.x)/stride)),0,33),x1=std::clamp(int(std::floor((dirty.z-node.x)/stride)), -1,32);
                const int z0=std::clamp(int(std::ceil((dirty.y-node.z)/stride)),0,33),z1=std::clamp(int(std::floor((dirty.w-node.z)/stride)), -1,32);
                for(int z=z0;z<=z1;++z)for(int x=x0;x<=x1;++x) {
                    const auto [height,color]=sample(node.x+x*stride,node.z+z*stride);const auto index=node.data->index(x,z);
                    const auto& current=next?std::as_const(*next):*node.data;
                    const auto weights=sampleSurfaces(node.x+x*stride,node.z+z*stride);if(current.heights[index]==height&&current.colors[index]==color&&current.surfaces[index]==weights)continue;
                    if(!next)next=std::make_shared<TerrainData>(*node.data);
                    if(std::as_const(next->heights)[index]!=height)next->heights[index]=height;
                    if(std::as_const(next->colors)[index]!=color)next->colors[index]=color;
                    if(std::as_const(next->surfaces)[index]!=weights){next->surfaces[index]=weights;for(int c=0;c<16;++c)if(weights[c]>0)next->surfaceMask|=std::uint16_t(1u<<c);}
                }
            }
            if(next){node.low=1e30f;node.high=-1e30f;for(float h:std::as_const(next->heights)){node.low=std::min(node.low,h);node.high=std::max(node.high,h);}node.data=std::move(next);if(node.selectionEpoch==selectionEpoch_&&node.refined!=refine(node))++selectionRevision_;}
        }
    }
public:
    bool owns(std::uint64_t id)const{return ids_.contains(id);}
    bool drawOwner(std::uint64_t id)const{return drawOwners_.contains(id);}
    std::uint64_t owner()const{return owner_;}
    float spacing()const{return spacing_;}
    glm::vec2 origin()const{return {minX_*tileSize_,minZ_*tileSize_};}
    const std::vector<Patch>& patches()const{return patches_;}
    std::uint64_t selectionBuilds()const{return selectionEpoch_;}
    std::uint64_t patchRevision()const{return patchRevision_;}
    const Statistics& statistics()const{return statistics_;}
    void setTransform(const glm::mat4& value){if(transform_!=value){transform_=value;localCamera_=glm::vec3(glm::inverse(transform_)*glm::vec4(camera_,1));++revision_;++selectionRevision_;++descriptorRevision_;}}
    void setBounds(glm::vec4 value){if(bounds_!=value){const float step=spacing_*32;const auto bucket=[step](glm::vec4 bounds){return glm::vec4(glm::floor(glm::vec2(bounds)/step),glm::ceil(glm::vec2(bounds.z,bounds.w)/step));};if(bucket(bounds_)!=bucket(value))++selectionRevision_;bounds_=value;++revision_;++descriptorRevision_;}}
    void setStrength(float value){value=std::isfinite(value)?std::clamp(value,.25f,8.f):1.f;if(strength_!=value){strength_=value;++revision_;++selectionRevision_;}}
    // Called once per rendered frame, shared by raster, shadow and ray views.
    // Limit optional refinement, never coverage or required seam balancing.
    void beginFrame(bool progressive) {
        if(progressive_!=progressive){progressive_=progressive;++selectionRevision_;}
        if(refinementPending_){++selectionRevision_;refinementPending_=false;}
        frameRefinements_=0;selectionStarted_=false;
    }
    void prepare(glm::vec3 camera,std::span<const glm::mat4> views={}) {
        RasterDiagnostics::Scope diagnosticTerrain(RasterDiagnostics::TerrainPrepare);
        statistics_={};
        const bool sameView=camera==camera_&&std::equal(views.begin(),views.end(),views_.begin(),views_.end());
        if(preparedRevision_==revision_&&selectedRevision_==selectionRevision_&&sameView)return;
        const auto localCamera=glm::vec3(glm::inverse(transform_)*glm::vec4(camera,1));
        const bool reselect=selectedRevision_!=selectionRevision_||(localCamera!=selectionAnchor_&&glm::length(localCamera-selectionAnchor_)>=selectionSlack_);
        camera_=camera;views_.assign(views.begin(),views.end());preparedRevision_=revision_;++age_;nextPatches_.clear();
        localCamera_=localCamera;
        if(!owner_){if(!patches_.empty()){patches_.clear();++patchRevision_;}return;}
        if(reselect) {
            if(!selectionStarted_){selectionStarted_=true;selectionStart_=std::chrono::steady_clock::now();}
            selectionAnchor_=localCamera_;selectionSlack_=std::numeric_limits<float>::max();
            ++selectionEpoch_;selected_.clear();select(0,0,rootTiles_*tileCells_);balance();selectedRevision_=selectionRevision_;
            for(auto* node:selected_) {
                node->edges=glm::vec4(1);
                for(int edge=0;edge<4;++edge)if(neighbor(*node,edge,node->span*2))node->edges[edge]=2;
            }
        }
        std::vector<TerrainPomFieldData::Leaf> pomLeaves;pomLeaves.reserve(selected_.size());
        for(const auto* node:selected_)pomLeaves.push_back({node->x,node->z,node->span,node->data,node->edges});
        const glm::vec2 fieldCenter{(bounds_.x+bounds_.z)*.5f,(bounds_.y+bounds_.w)*.5f};
        pomField_->data.update(pomLeaves,glm::vec2(minX_*tileSize_,minZ_*tileSize_)-fieldCenter,rootTiles_*tileCells_,spacing_,glm::vec4(glm::vec2(bounds_)-fieldCenter,glm::vec2(bounds_.z,bounds_.w)-fieldCenter));
        planes_.clear();for(const auto& view:views_){const auto clip=view*transform_;std::array<glm::vec4,6> planes;for(int axis=0;axis<3;++axis)for(int side=0;side<2;++side)for(int column=0;column<4;++column)planes[axis*2+side][column]=clip[column][3]+(side?1.f:-1.f)*clip[column][axis];planes_.push_back(planes);}
        for(auto* node:selected_) {
            node->age=age_;
            if(node->descriptorRevision!=descriptorRevision_){
            const float width=node->span*spacing_;const glm::vec2 start{minX_*tileSize_+node->x*spacing_,minZ_*tileSize_+node->z*spacing_};
            const auto low=glm::max(start,glm::vec2(bounds_)),high=glm::min(start+width,glm::vec2(bounds_.z,bounds_.w));
                node->drawable=!glm::any(glm::lessThanEqual(high,low));node->clip={(low-start)/width-.5f,(high-start)/width-.5f};
                node->drawMatrix=transform_*node->matrix;
                node->textureMatrix=glm::translate(glm::mat4(1),glm::vec3(-(bounds_.x+bounds_.z)*.5f,0,-(bounds_.y+bounds_.w)*.5f))*node->matrix;
                node->descriptorRevision=descriptorRevision_;
            }
            if(!node->drawable)continue;
            if(!visible(*node)){++statistics_.culledNodes;continue;}
            if(node->data->visibleBounds!=node->clip||node->data->lodEdgeScale!=node->edges){auto next=std::make_shared<TerrainData>(*node->data);next->visibleBounds=node->clip;next->lodEdgeScale=node->edges;node->data=std::move(next);}
            if(!node->lod)node->lod=std::make_unique<TerrainLodMesh>();
            ++statistics_.preparedNodes;node->lod->prepare(node->data,node->drawMatrix,camera,true,views,&node->textureMatrix,strength_,true,pomField_);
            const glm::vec2 origin{minX_*tileSize_+node->x*spacing_,minZ_*tileSize_+node->z*spacing_};const auto point=glm::max(origin,glm::vec2(bounds_));
            const int sourceIndex=sourceAt(int(std::floor(point.x/tileSize_))-minX_,int(std::floor(point.y/tileSize_))-minZ_);
            if(sourceIndex<0)throw std::logic_error("Missing terrain draw source.");const auto& source=sources_[sourceIndex];
            for(const auto& patch:node->lod->patches())nextPatches_.push_back({node->x,node->z,node->span,node->drawMatrix,patch.mesh.get(),groups_.at(source.group)});
        }
        if(patches_!=nextPatches_){patches_.swap(nextPatches_);++patchRevision_;}
        std::erase_if(nodes_,[&](const auto& entry){return entry.second.age+240<age_&&entry.second.selectionEpoch!=selectionEpoch_;});
    }
private:
    bool sameSurface(const Source& a,const Source& b)const{return a.data==b.data||((generator_||sampler_)&&a.data&&b.data&&a.data->isGenerated()&&b.data->isGenerated())||(a.data&&b.data&&a.data->resolution==b.data->resolution&&a.data->heights.sharesStorage(b.data->heights)&&a.data->colors.sharesStorage(b.data->colors)&&a.data->surfaces.sharesStorage(b.data->surfaces));}
    void remapNodes(const std::vector<Source>& previous,int oldMinX,int oldMinZ) {
        std::map<std::pair<int,int>,const Source*> before,after;
        for(const auto& source:previous)if(source.active)before[{source.x,source.z}]=&source;
        for(const auto& source:sources_)if(source.active)after[{source.x,source.z}]=&source;
        decltype(nodes_) retained;
        for(auto& [key,node]:nodes_) {
            const int x=node.x+(oldMinX-minX_)*tileCells_,z=node.z+(oldMinZ-minZ_)*tileCells_;
            if(x<0||z<0||x%node.span||z%node.span||x+node.span>rootTiles_*tileCells_||z+node.span>rootTiles_*tileCells_)continue;
            bool valid=true;
            for(int iz=node.z/tileCells_;iz<=(node.z+node.span-1)/tileCells_&&valid;++iz)for(int ix=node.x/tileCells_;ix<=(node.x+node.span-1)/tileCells_;++ix) {
                const auto coordinate=std::pair(oldMinX+ix,oldMinZ+iz);const auto a=before.find(coordinate),b=after.find(coordinate);
                if(a==before.end()||b==after.end()){
                    if((generator_||sampler_)&&(a==before.end()||a->second->data->isGenerated())&&(b==after.end()||b->second->data->isGenerated()))continue;
                    valid=false;break;
                }
                if(!sameSurface(*a->second,*b->second)){valid=false;break;}
            }
            if(!valid){node.data.reset();node.lod.reset();}
            node.x=x;node.z=z;retained.emplace(std::tuple(x,z,node.span),std::move(node));
        }
        nodes_=std::move(retained);
    }
    struct Node {int x=0,z=0,span=0;float low=0,high=0;glm::mat4 matrix{1},drawMatrix{1},textureMatrix{1};glm::vec4 edges{1},clip{0};std::shared_ptr<const TerrainData> data;std::unique_ptr<TerrainLodMesh> lod;std::uint64_t age=0,selectionEpoch=0,descriptorRevision=0;bool refined=false,drawable=true;};
    struct Key {int x,z,span;bool operator==(const Key&)const=default;};
    struct KeyHash {std::size_t operator()(const Key& key)const noexcept{auto h=std::hash<std::uint64_t>{}((std::uint64_t(std::uint32_t(key.x))<<32)|std::uint32_t(key.z));return h^(std::hash<int>{}(key.span)+0x9e3779b9+(h<<6)+(h>>2));}};
    std::unordered_map<Key,Node*,KeyHash> selectedIndex_;
    std::shared_ptr<TerrainPomField> pomField_=std::make_shared<TerrainPomField>();
    Statistics statistics_;std::uint64_t descriptorRevision_=1,patchRevision_=0;
    std::vector<std::array<glm::vec4,6>> planes_;
    float tileSize_,range_,spacing_=1,strength_=1;int minX_=0,minZ_=0,rootTiles_=1,tileCells_=1024;
    int sourceCells_=1024;Sampler sampler_;
    std::shared_ptr<const TerrainGenerator> generator_;
    std::vector<Source> sources_;std::vector<int> grid_;std::set<std::uint64_t> ids_;std::uint64_t owner_=0,revision_=1,preparedRevision_=0,age_=0;
    std::map<std::uint64_t,std::uint64_t> groups_;std::set<std::uint64_t> drawOwners_;
    std::uint64_t selectionRevision_=1,selectedRevision_=0,selectionEpoch_=0;
    std::map<std::tuple<int,int,int>,Node> nodes_;std::vector<Node*> selected_;std::vector<Patch> patches_,nextPatches_;
    glm::vec3 camera_{0},localCamera_{0};std::vector<glm::mat4> views_;
    bool progressive_=false,refinementPending_=false,selectionStarted_=false;
    unsigned frameRefinements_=0;
    std::chrono::steady_clock::time_point selectionStart_{};
    glm::vec3 selectionAnchor_{0};float selectionSlack_=0;
    glm::mat4 transform_{1};
    glm::vec4 bounds_{-1e20f,-1e20f,1e20f,1e20f};
    int sourceAt(int x,int z)const {if(x<0||z<0||x>=rootTiles_||z>=rootTiles_)return -1;return grid_[std::size_t(z)*rootTiles_+x];}
    std::pair<bool,bool> coverage(int x,int z,int span)const {
        bool any=false,full=true;std::uint64_t group=0;
        for(int iz=z/tileCells_;iz<=(z+span-1)/tileCells_;++iz)for(int ix=x/tileCells_;ix<=(x+span-1)/tileCells_;++ix){if((generator_||sampler_)&&!withinBounds(ix*tileCells_,iz*tileCells_,tileCells_))continue;const int index=sourceAt(ix,iz);const bool exists=index>=0;if(exists){if(any)full&=sources_[index].group==group;else group=sources_[index].group;}any|=exists;full&=exists;}
        return {any,full};
    }
    std::pair<float,glm::vec3> sample(int x,int z)const {
        int tx=x/tileCells_,tz=z/tileCells_,index=sourceAt(tx,tz);
        if(index<0&&x%tileCells_==0)index=sourceAt(tx-1,tz);
        if(index<0&&z%tileCells_==0)index=sourceAt(tx,tz-1);
        if(index<0&&x%tileCells_==0&&z%tileCells_==0)index=sourceAt(tx-1,tz-1);
        const double wx=double(minX_)*tileSize_+double(x)*spacing_,wz=double(minZ_)*tileSize_+double(z)*spacing_;
        if(index<0){if(sampler_)return sampler_(wx,wz);if(generator_)return {generator_->height(wx,wz),glm::vec3(1)};return {0.f,glm::vec3(1)};}
        const auto& source=sources_[index];const auto& data=*source.data;
        if(data.isGenerated()){if(sampler_)return sampler_(wx,wz);if(generator_)return {generator_->height(wx,wz),glm::vec3(1)};}
        const float u=std::clamp(float((wx-source.x*double(tileSize_))/tileSize_),0.f,1.f),v=std::clamp(float((wz-source.z*double(tileSize_))/tileSize_),0.f,1.f);
        const float fx=u*(data.resolution-1),fz=v*(data.resolution-1);const int ix=std::min(int(fx),data.resolution-2),iz=std::min(int(fz),data.resolution-2);
        const auto color=glm::mix(glm::mix(data.colors[data.index(ix,iz)],data.colors[data.index(ix+1,iz)],fx-ix),glm::mix(data.colors[data.index(ix,iz+1)],data.colors[data.index(ix+1,iz+1)],fx-ix),fz-iz);
        return {data.sample(u-.5f,v-.5f),color};
    }
    TerrainData::SurfaceWeights sampleSurfaces(int x,int z)const {
        int tx=x/tileCells_,tz=z/tileCells_,index=sourceAt(tx,tz);
        if(index<0&&x%tileCells_==0)index=sourceAt(tx-1,tz);
        if(index<0&&z%tileCells_==0)index=sourceAt(tx,tz-1);
        if(index<0&&x%tileCells_==0&&z%tileCells_==0)index=sourceAt(tx-1,tz-1);
        if(index<0)return {};
        const auto& source=sources_[index];const auto& data=*source.data;if(!data.surfaceMask)return {};
        const double wx=double(minX_)*tileSize_+double(x)*spacing_,wz=double(minZ_)*tileSize_+double(z)*spacing_;
        return data.sampleSurfaces(float((wx-source.x*double(tileSize_))/tileSize_)-.5f,float((wz-source.z*double(tileSize_))/tileSize_)-.5f);
    }
    Node& node(int x,int z,int span) {
        auto& result=nodes_[{x,z,span}];result.age=age_;
        if(!result.data){result.x=x;result.z=z;result.span=span;auto data=std::make_shared<TerrainData>(33);data->lodRangeScale=range_;data->lodMorphStart=.8f;
            result.low=1e30f;result.high=-1e30f;
            for(int j=0;j<=32;++j)for(int i=0;i<=32;++i){auto [height,color]=sample(x+i*(span/32),z+j*(span/32));const auto index=data->index(i,j);data->heights[index]=height;data->colors[index]=color;const auto weights=sampleSurfaces(x+i*(span/32),z+j*(span/32));for(int c=0;c<16;++c)if(weights[c]>0)data->surfaceMask|=std::uint16_t(1u<<c);if(data->surfaceMask)data->surfaces[index]=weights;result.low=std::min(result.low,height);result.high=std::max(result.high,height);}
            const float width=span*spacing_;result.matrix=glm::scale(glm::translate(glm::mat4(1),glm::vec3(minX_*tileSize_+x*spacing_+width*.5f,-.5f,minZ_*tileSize_+z*spacing_+width*.5f)),glm::vec3(width,1,width));result.data=std::move(data);
        }
        return result;
    }
    float distance(const Node& node)const {
        const float width=node.span*spacing_;const auto center=glm::vec3(node.matrix[3])+glm::vec3(0,.5f+(node.low+node.high)*.5f,0);
        return glm::length(glm::max(glm::abs(localCamera_-center)-glm::vec3(width*.5f,(node.high-node.low)*.5f,width*.5f),glm::vec3(0)));
    }
    float refinementThreshold(const Node& node)const {
        // Preserve the original detail distances. Extending fine LOD residency
        // increased geometry load in the high-speed regression route.
        return node.span*spacing_*range_*.5f/strength_;
    }
    bool refine(const Node& node)const{return node.span>32&&distance(node)<refinementThreshold(node);}
    bool withinBounds(int x,int z,int span)const {const glm::vec2 low{minX_*tileSize_+x*spacing_,minZ_*tileSize_+z*spacing_},high=low+span*spacing_;return low.x<bounds_.z&&low.y<bounds_.w&&high.x>bounds_.x&&high.y>bounds_.y;}
    void select(int x,int z,int span) {
        if(!withinBounds(x,z,span))return;
        const auto [any,full]=coverage(x,z,span);if(!any)return;
        if(!full){split(x,z,span);return;}
        auto& current=node(x,z,span);
        const bool wasRefined=current.refined;
        bool nextRefined=refine(current);
        if(progressive_&&nextRefined&&!wasRefined&&selectedRevision_){
            // A soft CPU selection budget plus a hard count of optional splits.
            // One split is always admitted to guarantee progress. Initial scene
            // coverage and balance constraints are intentionally not postponed.
            const bool expired=frameRefinements_&&std::chrono::steady_clock::now()-selectionStart_>=std::chrono::milliseconds(2);
            if(frameRefinements_>=4||expired){nextRefined=false;refinementPending_=true;++statistics_.deferredRefinements;}
            else {++frameRefinements_;++statistics_.newRefinements;}
        }
        current.selectionEpoch=selectionEpoch_;current.refined=nextRefined;
        if(span>32){const float threshold=refinementThreshold(current);selectionSlack_=std::min(selectionSlack_,std::max(0.f,std::abs(distance(current)-threshold)-std::max(.001f,threshold*1e-6f)));}
        if(current.refined)split(x,z,span);else selected_.push_back(&current);
    }
    void split(int x,int z,int span){const int half=span/2;for(int q=0;q<4;++q)select(x+(q%2)*half,z+(q/2)*half,half);}
    Node* neighbor(const Node& node,int edge,int span) {
        const int x=edge==0?node.x-1:edge==1?node.x+node.span:node.x+node.span/2;
        const int z=edge==2?node.z-1:edge==3?node.z+node.span:node.z+node.span/2;
        const int extent=rootTiles_*tileCells_;if(x<0||z<0||x>=extent||z>=extent||span>extent)return nullptr;
        ++statistics_.neighborQueries;const auto found=selectedIndex_.find({x/span*span,z/span*span,span});return found==selectedIndex_.end()?nullptr:found->second;
    }
    bool visible(const Node& node)const {
        if(planes_.empty())return true;
        const float skirt=node.data->skirtDepth,width=node.span*spacing_;
        const glm::vec3 center=glm::vec3(node.matrix[3])+glm::vec3(0,.5f+(node.low+node.high-skirt)*.5f,0),half{width*.5f,(node.high-node.low+skirt)*.5f,width*.5f};
        for(const auto& view:planes_){bool outside=false;for(const auto& plane:view){const float distance=glm::dot(plane,glm::vec4(center,1)),radius=glm::dot(glm::abs(glm::vec3(plane)),half);const float tolerance=(glm::dot(glm::abs(glm::vec3(plane)),glm::abs(center)+half)+std::abs(plane.w)+1)*.00001f;if(distance+radius < -tolerance){outside=true;break;}}if(!outside)return true;}
        return false;
    }
    void balance() {
        selectedIndex_.clear();selectedIndex_.reserve(selected_.size()*2);
        for(auto* node:selected_)selectedIndex_.emplace(Key{node->x,node->z,node->span},node);
        for(;;){std::set<Node*> splitNodes;
            for(auto* node:selected_)for(int edge=0;edge<4;++edge)for(int span=node->span*4;span<=rootTiles_*tileCells_;span*=2)if(auto* coarse=neighbor(*node,edge,span)){splitNodes.insert(coarse);break;}
            if(splitNodes.empty())return;
            std::vector<Node*> next;for(auto* current:selected_)if(!splitNodes.contains(current))next.push_back(current);else{selectedIndex_.erase({current->x,current->z,current->span});const int half=current->span/2;for(int q=0;q<4;++q){auto* child=&node(current->x+(q%2)*half,current->z+(q/2)*half,half);next.push_back(child);selectedIndex_[{child->x,child->z,child->span}]=child;}}selected_=std::move(next);
        }
    }
};
}
