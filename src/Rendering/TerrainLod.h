#pragma once
#include "Rendering/TerrainMesh.h"
#include "Rendering/TerrainSurfaceGpu.h"
#include "Rendering/TerrainPomField.h"
#include <array>
#include <map>

namespace engine {
struct TerrainPatchGeometry {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
};
inline TerrainPatchGeometry buildTerrainPatch(const TerrainData& terrain,int x0,int z0,int x1,int z1,int stride,std::array<int,4> edges) {
    TerrainPatchGeometry result;std::vector<int> xs,zs;
    for(int x=x0;x<x1;x+=stride)xs.push_back(x);xs.push_back(x1);
    for(int z=z0;z<z1;z+=stride)zs.push_back(z);zs.push_back(z1);
    const float cells=float(terrain.resolution-1);
    const auto normalAt=[&](int x,int z) {
        const auto a=terrain.position(std::max(0,x-1),z),b=terrain.position(std::min(terrain.resolution-1,x+1),z);
        const auto c=terrain.position(x,std::max(0,z-1)),d=terrain.position(x,std::min(terrain.resolution-1,z+1));
        return glm::normalize(glm::cross(d-c,b-a));
    };
    const auto edgeValue=[&](int coordinate,int begin,int end,int step,bool alongX,int fixed,auto value) {
        const int low=begin+(coordinate-begin)/step*step,high=std::min(end,low+step);
        const auto height=[&](int coordinate){return alongX?value(coordinate,fixed):value(fixed,coordinate);};
        return high==low?height(low):glm::mix(height(low),height(high),float(coordinate-low)/float(high-low));
    };
    for(int z:zs)for(int x:xs) {
        Vertex vertex;vertex.position=terrain.position(x,z);
        vertex.normal=normalAt(x,z);vertex.texCoord={float(x)/cells,1-float(z)/cells};vertex.color={terrain.colors[terrain.index(x,z)],1};
        const auto snap=[&](int coordinate,int begin,int end,int step,bool alongX,int fixed) {
            vertex.position.y=.5f+edgeValue(coordinate,begin,end,step,alongX,fixed,[&](int x,int z){return terrain.heights[terrain.index(x,z)];});
            vertex.color=glm::vec4(edgeValue(coordinate,begin,end,step,alongX,fixed,[&](int x,int z){return terrain.colors[terrain.index(x,z)];}),1);
            vertex.normal=edgeValue(coordinate,begin,end,step,alongX,fixed,normalAt);
        };
        if(x==x0)snap(z,z0,z1,edges[0],false,x);
        if(x==x1)snap(z,z0,z1,edges[1],false,x);
        if(z==z0)snap(x,x0,x1,edges[2],true,z);
        if(z==z1)snap(x,x0,x1,edges[3],true,z);
        result.vertices.push_back(vertex);
    }
    const auto width=static_cast<std::uint32_t>(xs.size());
    for(std::uint32_t z=0;z+1<zs.size();++z)for(std::uint32_t x=0;x+1<xs.size();++x) {
        const auto a=z*width+x,b=a+1,c=a+width,d=c+1;result.indices.insert(result.indices.end(),{a,c,b,b,c,d});
    }
    return result;
}
class TerrainLodMesh final {
public:
    static constexpr int patchCells=32;
    struct Patch {
        int x0=0,z0=0,x1=0,z1=0,level=0,mask=15;
        float low=0,high=0;
        std::shared_ptr<Mesh> mesh;
    };
    struct Statistics {std::size_t visited=0,selected=0,created=0,textureSamples=0;};
    void prepare(const std::shared_ptr<const TerrainData>& data,const glm::mat4& matrix,glm::vec3 camera,bool enabled,std::span<const glm::mat4> views={},const glm::mat4* textureTransform=nullptr,float strength=1,bool deferTextures=false,const std::shared_ptr<TerrainPomField>& pomField={}) {
        strength=std::isfinite(strength)?std::clamp(strength,.25f,8.f):1.f;
        const auto textureMatrix=textureTransform?*textureTransform:terrainTextureScale(matrix);
        if(resource_&&resource_->data==data&&matrix==matrix_&&textureMatrix==textureMatrix_&&camera==camera_&&enabled==enabled_&&strength==strength_&&pomField==pomField_&&std::equal(views.begin(),views.end(),views_.begin(),views_.end())){stats_={};stats_.selected=patches_.size();return;}
        const bool updateRange=!resource_||resource_->data!=data||matrix!=matrix_||strength!=strength_;
        stats_={};++age_;
        if(!resource_||resource_->data->resolution!=data->resolution) {
            nodes_.clear();patches_.clear();resource_=std::make_shared<Resource>();
            int span=patchCells;while(span<data->resolution-1)span*=2;
            build(0,0,span,data->resolution-1);resource_->update(data,stats_,deferTextures);
            bounds(0,*data);
        } else if(resource_->data!=data) {
            const bool sameHeights=resource_->data->heights.sharesStorage(data->heights);
            const auto dirty=resource_->update(data,stats_,deferTextures);
            if(dirty.x<=dirty.z)for(auto& node:nodes_)if(node.x<=dirty.z+1&&node.z<=dirty.w+1&&node.x+node.span>=dirty.x-1&&node.z+node.span>=dirty.y-1)for(auto& [mask,cached]:node.meshes)cached.dirty=true;
            if(!sameHeights)bounds(0,*data,dirty);
        }
        pomField_=pomField;matrix_=matrix;textureMatrix_=textureMatrix;camera_=camera;enabled_=enabled;strength_=strength;views_.assign(views.begin(),views.end());patches_.clear();
        const float cells=float(data->resolution-1);
        if(updateRange) {
            baseRange_=std::max(glm::length(glm::vec3(matrix[0])),glm::length(glm::vec3(matrix[2])))*patchCells/cells*(data->lodRangeScale>0?data->lodRangeScale:4.f);
            if(data->lodRangeScale<=0)for(const auto& node:nodes_){auto [low,high]=localBounds(node);const auto size=high-low;const auto diagonal=glm::abs(glm::vec3(matrix[0]))*size.x+glm::abs(glm::vec3(matrix[1]))*size.y+glm::abs(glm::vec3(matrix[2]))*size.z;baseRange_=std::max(baseRange_,glm::length(diagonal)/(.4f*float(1<<node.level)));}
            baseRange_/=strength_;
        }
        select(0);
        for(auto& node:nodes_)if(node.last+120<age_)node.meshes.clear();
        stats_.selected=patches_.size();
    }
    const std::vector<Patch>& patches()const noexcept{return patches_;}
    const Statistics& statistics()const noexcept{return stats_;}
private:
    struct Resource {
        inline static std::uint64_t nextId=0;
        const std::uint64_t id=++nextId;
        std::shared_ptr<const TerrainData> data;
        std::shared_ptr<const TerrainData> uploaded;
        GLuint heights=0,colors=0;
        TerrainSurfaceWeightsGpu surfaceWeights;std::shared_ptr<TerrainSurfaceGpu> surfaceCache=TerrainSurfaceGpu::acquire();
        std::array<std::array<GLuint,2>,3> textures{};std::array<std::size_t,2> textureSlot{};
        ~Resource(){for(auto& pair:textures)for(auto texture:pair)if(texture)glDeleteTextures(1,&texture);}
        glm::ivec4 update(const std::shared_ptr<const TerrainData>& next,Statistics& stats,bool deferred) {
            const int n=next->resolution;const auto dirty=data?next->changedBounds(*data):glm::ivec4(0,0,n-1,n-1);data=next;if(!deferred)synchronizeTextures(&stats);return dirty;
        }
        void synchronizeTextures(Statistics* stats=nullptr) {
            const auto& next=data;
            const int n=next->resolution;
            if(uploaded&&uploaded->heights.sharesStorage(next->heights)&&uploaded->colors.sharesStorage(next->colors)){uploaded=next;return;}
            const auto heightDirty=uploaded?next->changedBounds(*uploaded,true):glm::ivec4(0,0,n-1,n-1);
            const auto colorDirty=uploaded?next->changedColorBounds(*uploaded):glm::ivec4(0,0,n-1,n-1);
            if(heightDirty.x<=heightDirty.z||colorDirty.x<=colorDirty.z) {
                GLint old=0,alignment=0,row=0,unpack=0;glGetIntegerv(GL_TEXTURE_BINDING_2D,&old);glGetIntegerv(GL_UNPACK_ALIGNMENT,&alignment);glGetIntegerv(0x0CF2,&row);glGetIntegerv(0x88EF,&unpack);
                gl::BindBuffer(0x88EC,0);glPixelStorei(GL_UNPACK_ALIGNMENT,1);glPixelStorei(0x0CF2,0);
                const auto upload=[&](int channel,glm::ivec4 region,GLuint& current,GLint format,GLenum input,const auto& samples){
                    if(region.x>region.z)return;
                    if(n<=patchCells+1){textureSlot[channel]=(textureSlot[channel]+1)%textures.size();region={0,0,n-1,n-1};}
                    auto& texture=textures[textureSlot[channel]][channel];
                    const int width=region.z-region.x+1,height=region.w-region.y+1;
                    std::vector<std::remove_cvref_t<decltype(samples[0])>> values;values.reserve(std::size_t(width)*height);
                    for(int z=region.y;z<=region.w;++z)for(int x=region.x;x<=region.z;++x)values.push_back(samples[next->index(x,z)]);
                    if(!texture){glGenTextures(1,&texture);glBindTexture(GL_TEXTURE_2D,texture);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,0x812F);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,0x812F);glTexImage2D(GL_TEXTURE_2D,0,format,n,n,0,input,GL_FLOAT,values.data());}
                    else{glBindTexture(GL_TEXTURE_2D,texture);glTexSubImage2D(GL_TEXTURE_2D,0,region.x,region.y,width,height,input,GL_FLOAT,values.data());}
                    current=texture;if(stats)stats->textureSamples=std::max(stats->textureSamples,std::size_t(width)*height);
                };
                upload(0,heightDirty,heights,0x822E,0x1903,next->heights);upload(1,colorDirty,colors,0x8815,GL_RGB,next->colors);
                glBindTexture(GL_TEXTURE_2D,old);glPixelStorei(GL_UNPACK_ALIGNMENT,alignment);glPixelStorei(0x0CF2,row);gl::BindBuffer(0x88EC,unpack);
            }
            uploaded=next;
        }
    };
    struct CameraState {glm::vec3 camera{0};bool ready=false;};
    struct Cached {
        std::shared_ptr<Mesh> mesh;
        std::shared_ptr<CameraState> pose;
        std::shared_ptr<TerrainDrawData> draw;
        bool dirty=false;std::shared_ptr<TerrainPomField> pomField;
        glm::mat4 matrix{0},textureMatrix{0};glm::vec3 camera{0};bool enabled=false;float range=0,morphStart=0;glm::vec4 edges{0},clip{0};
    };
    struct Node {
        int x=0,z=0,span=0,level=0;float low=0,high=0;
        std::array<int,4> children{-1,-1,-1,-1};
        std::map<int,Cached> meshes;
        std::uint64_t last=0;
    };
    std::vector<Node> nodes_;std::vector<Patch> patches_;
    std::map<std::tuple<int,int,int,int>,std::shared_ptr<Mesh>> grids_;
    inline static std::map<std::tuple<std::uintptr_t,int,int,int,int>,std::weak_ptr<Mesh>> sharedGrids_;
    std::shared_ptr<Resource> resource_;
    glm::mat4 matrix_{0},textureMatrix_{0};glm::vec3 camera_{0};bool enabled_=true;std::shared_ptr<TerrainPomField> pomField_;
    std::vector<glm::mat4> views_;Statistics stats_;float baseRange_=1,strength_=1;std::uint64_t age_=0;
    int build(int x,int z,int span,int cells) {
        if(x>=cells||z>=cells)return -1;
        const int index=int(nodes_.size());nodes_.emplace_back();nodes_[index].x=x;nodes_[index].z=z;nodes_[index].span=span;
        int level=0;for(int n=span;n>patchCells;n/=2)++level;nodes_[index].level=level;
        if(span>patchCells)for(int q=0;q<4;++q){const int child=build(x+(q%2)*span/2,z+(q/2)*span/2,span/2,cells);nodes_[index].children[q]=child;}
        return index;
    }
    void bounds(int index,const TerrainData& data,glm::ivec4 dirty=glm::ivec4(0,0,1024,1024)) {
        const auto& before=nodes_[index];if(before.x>dirty.z||before.z>dirty.w||before.x+before.span<dirty.x||before.z+before.span<dirty.y)return;
        auto& node=nodes_[index];node.low=std::numeric_limits<float>::max();node.high=-node.low;
        if(node.level==0)for(int z=node.z;z<=std::min(node.z+node.span,data.resolution-1);++z)for(int x=node.x;x<=std::min(node.x+node.span,data.resolution-1);++x){float h=data.heights[data.index(x,z)];node.low=std::min(node.low,h);node.high=std::max(node.high,h);}
        else for(int child:node.children)if(child>=0){bounds(child,data,dirty);node.low=std::min(node.low,nodes_[child].low);node.high=std::max(node.high,nodes_[child].high);}
    }
    std::pair<glm::vec3,glm::vec3> localBounds(const Node& node)const {
        float cells=float(resource_->data->resolution-1);
        return {{node.x/cells-.5f,.5f+node.low-resource_->data->skirtDepth,node.z/cells-.5f},{std::min(node.x+node.span,int(cells))/cells-.5f,.5f+node.high,std::min(node.z+node.span,int(cells))/cells-.5f}};
    }
    float distance(const Node& node)const {
        auto [low,high]=localBounds(node);auto center=glm::vec3(matrix_*glm::vec4((low+high)*.5f,1)),half=(high-low)*.5f;
        half=glm::abs(glm::vec3(matrix_[0]))*half.x+glm::abs(glm::vec3(matrix_[1]))*half.y+glm::abs(glm::vec3(matrix_[2]))*half.z;
        return glm::length(glm::max(glm::abs(camera_-center)-half,glm::vec3(0)));
    }
    bool visible(const Node& node)const {
        if(views_.empty())return true;
        auto [low,high]=localBounds(node);auto center=(low+high)*.5f,half=(high-low)*.5f;
        for(const auto& view:views_) {
            auto clip=view*matrix_;bool outside=false;
            for(int axis=0;axis<3&&!outside;++axis)for(float sign:{-1.f,1.f}){
                glm::vec4 p;for(int k=0;k<4;++k)p[k]=clip[k][3]+sign*clip[k][axis];
                if(glm::dot(glm::vec3(p),center)+p.w+glm::dot(glm::abs(glm::vec3(p)),half)<0){outside=true;break;}
            }
            if(!outside)return true;
        }
        return false;
    }
    float range(int level)const{return baseRange_*float(1<<level);}
    void select(int index) {
        auto& node=nodes_[index];++stats_.visited;if(!visible(node))return;
        int mask=15;
        if(node.level>0&&(!enabled_||distance(node)<=range(node.level-1))) {
            for(int q=0;q<4;++q){const int child=node.children[q];if(child<0){mask&=~(1<<q);continue;}if(!enabled_||distance(nodes_[child])<=range(node.level-1)){select(child);mask&=~(1<<q);}}
        }
        if(mask)emit(node,mask);
    }
    std::shared_ptr<Mesh> grid(int cells,int mask,int width,int height) {
        const bool skirts=resource_->data->skirtDepth>0;const int code=mask+(skirts?16:0);auto& mesh=grids_[{cells,code,width,height}];if(mesh)return mesh;
        const auto key=std::tuple{reinterpret_cast<std::uintptr_t>(glfwGetCurrentContext()),cells,code,width,height};if(auto cached=sharedGrids_[key].lock()){mesh=std::move(cached);return mesh;}
        std::vector<Vertex> vertices;std::vector<std::uint32_t> indices;
        for(int z=0;z<=cells;++z)for(int x=0;x<=cells;++x){Vertex v;v.position={float(x),0,float(z)};vertices.push_back(v);}
        for(int z=0;z<height;++z)for(int x=0;x<width;++x){const int q=(x>=cells/2?1:0)+(z>=cells/2?2:0);if(!(mask&(1<<q)))continue;const auto a=std::uint32_t(z*(cells+1)+x),b=a+1,c=a+cells+1,d=c+1;indices.insert(indices.end(),{a,c,b,b,c,d});}
        if(skirts)for(int edge=0;edge<4;++edge) {
            const auto base=std::uint32_t(vertices.size());
            for(int i=0;i<=cells;++i){Vertex v;v.position={float(edge<2?(edge?width:0):i),-1,float(edge<2?i:(edge==3?height:0))};vertices.push_back(v);}
            for(int i=0;i<(edge<2?height:width);++i){const int q=edge<2?(edge?1:0)+(i>=cells/2?2:0):(i>=cells/2?1:0)+(edge==3?2:0);if(!(mask&(1<<q)))continue;const auto a=std::uint32_t(edge<2?i*(cells+1)+(edge?width:0):(edge==3?height*(cells+1):0)+i),b=a+(edge<2?cells+1:1),c=base+i,d=c+1;if(edge==0||edge==3)indices.insert(indices.end(),{a,c,b,b,c,d});else indices.insert(indices.end(),{a,b,c,b,d,c});}
        }
        mesh=std::make_shared<Mesh>(vertices,indices);sharedGrids_[key]=mesh;if(sharedGrids_.size()>1024)std::erase_if(sharedGrids_,[](const auto& entry){return entry.second.expired();});return mesh;
    }
    static float sampleHeight(const TerrainData& data,glm::vec2 c){const float n=float(data.resolution-1);return data.sample(c.x/n-.5f,c.y/n-.5f);}
    static glm::vec3 color(const TerrainData& data,glm::vec2 c) {
        const int x=std::clamp(int(c.x),0,data.resolution-2),z=std::clamp(int(c.y),0,data.resolution-2);const float u=c.x-x,v=c.y-z;
        return glm::mix(glm::mix(data.colors[data.index(x,z)],data.colors[data.index(x+1,z)],u),glm::mix(data.colors[data.index(x,z+1)],data.colors[data.index(x+1,z+1)],u),v);
    }
    int morphRegion(const Node& node,glm::vec3 camera)const {
        if(!enabled_)return 0;
        const auto [low,high]=localBounds(node);const auto center=glm::vec3(matrix_*glm::vec4((low+high)*.5f,1));const auto half=(high-low)*.5f;
        const auto extent=glm::abs(glm::vec3(matrix_[0]))*half.x+glm::abs(glm::vec3(matrix_[1]))*half.y+glm::abs(glm::vec3(matrix_[2]))*half.z;
        const auto delta=glm::abs(camera-center);const float limit=range(node.level);const auto edges=resource_->data->lodEdgeScale;
        if(glm::length(delta+extent)<=limit*resource_->data->lodMorphStart)return 0;
        if(glm::length(glm::max(delta-extent,glm::vec3(0)))>=limit*std::max({1.f,edges.x,edges.y,edges.z,edges.w}))return 2;
        return 1;
    }
    void emit(Node& node,int mask) {
        node.last=age_;auto& cached=node.meshes[mask];const bool fresh=!cached.mesh;
        const int cells=resource_->data->resolution-1,gridCells=patchCells,stride=1<<node.level;
        const int width=(std::min(node.span,cells-node.x)+stride-1)/stride,height=(std::min(node.span,cells-node.z)+stride-1)/stride;
        bool bindingChanged=fresh;
        if(fresh||cached.dirty){auto [low,high]=localBounds(node);const auto topology=grid(gridCells,mask,width,height);if(fresh){cached.mesh=std::make_shared<Mesh>();++stats_.created;}bindingChanged=fresh||cached.draw->topology!=topology;if(bindingChanged)cached.mesh->setSharedGeometry(topology,low,high);else cached.mesh->updateProceduralBounds(low,high);if(cached.pose)cached.pose->ready=false;cached.dirty=false;}
        if(bindingChanged||cached.pomField!=pomField_||cached.clip!=resource_->data->visibleBounds||cached.matrix!=matrix_||cached.textureMatrix!=textureMatrix_||cached.enabled!=enabled_||cached.range!=baseRange_||cached.edges!=resource_->data->lodEdgeScale||cached.morphStart!=resource_->data->lodMorphStart) {
            const glm::vec4 rect{float(node.x),float(node.z),float(stride),float(cells)};
            const glm::vec2 limit{float(std::min(node.x+node.span,cells)),float(std::min(node.z+node.span,cells))};
            const glm::vec2 morph=enabled_?glm::vec2(range(node.level)*resource_->data->lodMorphStart,range(node.level)):glm::vec2(1e30f,2e30f);
            const auto edges=resource_->data->lodEdgeScale;
            auto resource=resource_;const auto matrix=matrix_;const auto textureMatrix=textureMatrix_;auto* mesh=cached.mesh.get();auto topology=grid(gridCells,mask,width,height);
            cached.pose=std::make_shared<CameraState>();const auto pose=cached.pose;pose->camera=camera_;
            if(!cached.draw)cached.draw=std::make_shared<TerrainDrawData>();
            const auto parametersRevision=cached.draw->parametersRevision+1;
            *cached.draw={resource->data,topology,resource->id,matrix,textureMatrix,rect,edges,resource->data->visibleBounds,limit,morph,camera_};cached.draw->parametersRevision=parametersRevision;cached.draw->pomField=pomField_;mesh->setTerrainDraw(cached.draw);
            mesh->setProceduralDraw([resource,rect,limit,morph,matrix,textureMatrix,pose,edges,pomField=pomField_](Shader& shader){
                if(pomField)pomField->bind(shader);else shader.setBool("terrainPomFieldEnabled",false);
                resource->synchronizeTextures();resource->surfaceCache->bind(shader,resource->data->surfaceMask);resource->surfaceWeights.bind(shader,resource->data);
                shader.setMatrix4("terrainTextureMatrix",textureMatrix);shader.setVector4("terrainBounds",resource->data->visibleBounds);
                GLint active=0;glGetIntegerv(0x84E0,&active);
                gl::ActiveTexture(gl::Texture0+35);glBindTexture(GL_TEXTURE_2D,resource->heights);gl::BindSampler(35,0);
                gl::ActiveTexture(gl::Texture0+36);glBindTexture(GL_TEXTURE_2D,resource->colors);gl::BindSampler(36,0);gl::ActiveTexture(active);
                shader.setVector4("terrainEdges",edges);shader.setFloat("terrainSkirt",resource->data->skirtDepth);shader.setInt("terrainHeights",35);shader.setInt("terrainColors",36);shader.setVector4("terrainRect",rect);shader.setVector2("terrainLimit",limit);shader.setVector2("terrainMorph",morph);shader.setVector3("terrainCamera",pose->camera);shader.setMatrix4("terrainWorld",matrix);
            },[resource,rect,limit,morph,matrix,textureMatrix,pose,mesh,topology,edges]{
                if(pose->ready)return;const auto camera=pose->camera;const auto& data=*resource->data;std::vector<Vertex> vertices;vertices.reserve((patchCells+1)*(patchCells+1));
                for(const auto& point:topology->topologyVertices()){const float x=point.position.x,z=point.position.z;
                    glm::vec2 c=glm::min(glm::vec2(rect)+glm::vec2(x,z)*rect.z,limit);
                    float edge=1;if(c.x<=0)edge=std::max(edge,edges.x);if(c.x>=rect.w)edge=std::max(edge,edges.y);if(c.y<=0)edge=std::max(edge,edges.z);if(c.y>=rect.w)edge=std::max(edge,edges.w);
                    if(edge>1)c=glm::floor(c/(rect.z*edge))*(rect.z*edge);
                    const auto original=glm::vec3(c.x/rect.w-.5f,.5f+sampleHeight(data,c),c.y/rect.w-.5f);
                    const float distance=glm::length(glm::vec3(matrix*glm::vec4(original,1))-camera),a=std::clamp((distance-morph.x*edge)/((morph.y-morph.x)*edge),0.f,1.f);
                    auto target=glm::floor(c/(2.f*rect.z*edge))*(2.f*rect.z*edge);if(c.x>=rect.w)target.x=c.x;if(c.y>=rect.w)target.y=c.y;float blendedHeight=glm::mix(sampleHeight(data,c),sampleHeight(data,target),a);c=glm::mix(c,target,a);const auto clipped=glm::clamp(c,(glm::vec2(data.visibleBounds)+.5f)*rect.w,(glm::vec2(data.visibleBounds.z,data.visibleBounds.w)+.5f)*rect.w);if(clipped!=c)blendedHeight=sampleHeight(data,clipped);c=clipped;
                    Vertex v;v.position={c.x/rect.w-.5f,.5f+blendedHeight,c.y/rect.w-.5f};if(point.position.y<0&&(c.x<=0||c.y<=0||c.x>=rect.w||c.y>=rect.w))v.position.y-=data.skirtDepth;v.texCoord=v.texCoord1=v.texCoord2=terrainTextureCoordinate(glm::vec3(textureMatrix*glm::vec4(v.position,1)));v.color={color(data,c),1};
                    const auto l=glm::max(c-glm::vec2(1,0),glm::vec2(0)),r=glm::min(c+glm::vec2(1,0),glm::vec2(rect.w)),b=glm::max(c-glm::vec2(0,1),glm::vec2(0)),t=glm::min(c+glm::vec2(0,1),glm::vec2(rect.w));
                    v.normal=glm::normalize(glm::cross(glm::vec3(0,sampleHeight(data,t)-sampleHeight(data,b),(t.y-b.y)/rect.w),glm::vec3((r.x-l.x)/rect.w,sampleHeight(data,r)-sampleHeight(data,l),0)));vertices.push_back(v);
                }
                mesh->setProceduralVertices(vertices);pose->ready=true;
            });
            cached.pomField=pomField_;cached.matrix=matrix_;cached.textureMatrix=textureMatrix_;cached.camera=camera_;cached.enabled=enabled_;cached.range=baseRange_;cached.edges=edges;cached.clip=resource_->data->visibleBounds;cached.morphStart=resource_->data->lodMorphStart;
            cached.dirty=false;
        } else if(cached.camera!=camera_) {
            const int before=morphRegion(node,cached.camera),after=morphRegion(node,camera_);
            cached.camera=camera_;cached.pose->camera=camera_;
            if(before!=after||after==1){cached.pose->ready=false;cached.mesh->invalidateProceduralPose();}
        }
        if(cached.draw->camera!=camera_||cached.draw->data->skirtDepth!=resource_->data->skirtDepth)++cached.draw->parametersRevision;
        cached.draw->data=resource_->data;cached.draw->camera=camera_;
        patches_.push_back({node.x,node.z,std::min(node.x+node.span,cells),std::min(node.z+node.span,cells),node.level,mask,node.low,node.high,cached.mesh});
    }
};
}
