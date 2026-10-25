#pragma once
#include "Rendering/SceneInstanceBatches.h"
#include "Rendering/TerrainSurfaceGpu.h"
#include "Rendering/TerrainPomField.h"

namespace engine {
class TerrainBatchRenderer final : private detail::DrawSupport {
public:
    inline static bool enabled=true;
    struct Statistics {std::uint64_t draws=0,patches=0,textureSamples=0,heightSamples=0,colorSamples=0,textureBytes=0,parameterUploads=0,planBuilds=0,planReuses=0,parameterRecords=0,clipRecords=0;};
    const Statistics& statistics()const{return statistics_;}
    void beginFrame(){
        ++age_;statistics_={};
        std::erase_if(plans_,[&](const auto& entry){return entry.second.last+240<age_;});
        std::erase_if(groups_,[&](const auto& entry){return entry.second->last+240<age_;});
        for(auto it=locations_.begin();it!=locations_.end();) {
            auto& slot=it->second.page->slots[it->second.layer];
            if(slot.last+240<age_){slot.data.reset();it->second.page->free.push_back(it->second.layer);it=locations_.erase(it);}else ++it;
        }
        std::erase_if(pages_,[](const auto& page){return std::all_of(page->slots.begin(),page->slots.end(),[](const auto& slot){return !slot.data;});});
    }
    bool accepts(const SceneMeshDraw& draw)const {
        const auto* data=draw.mesh->terrainDraw();
        return enabled&&data&&data->topology&&data->data&&data->data->resolution<=maxSize_&&maxLayers_>0&&maxRecords_>=18;
    }
    TerrainBatchRenderer(){glGetIntegerv(0x88FF,&maxLayers_);glGetIntegerv(GL_MAX_TEXTURE_SIZE,&maxSize_);glGetIntegerv(0x8C2B,&maxRecords_);}
    template<class Apply>
    void draw(std::span<const SceneMeshDraw> draws,Material& material,const glm::mat4& vp,const std::string& pass,Apply&& apply) {
        RasterDiagnostics::Scope diagnosticBatch(RasterDiagnostics::TerrainBatch);
        if(draws.empty())return;
        checkContext();++submission_;
        GLint active=0;glGetIntegerv(0x84E0,&active);struct RestoreActive {GLint active;~RestoreActive(){gl::ActiveTexture(active);}} restore{active};
        std::optional<UploadState> upload;
        auto& plan=plans_[pass];plan.last=age_;
        bool rebuild=plan.entries.size()!=draws.size();
        if(!rebuild)for(std::size_t i=0;i<draws.size();++i)if(!matches(plan.entries[i],draws[i])){rebuild=true;break;}
        if(rebuild){
            ++statistics_.planBuilds;plan.entries.clear();plan.groups.clear();plan.viewValid=false;
            for(std::size_t index=0;index<draws.size();++index){const auto& draw=draws[index];
            const auto& data=*draw.mesh->terrainDraw();auto location=publish(data,upload);auto* page=location.page;
            Key key{data.topology.get(),draw.settings,page,draw.color.x,draw.color.y,draw.color.z,draw.style.textureTiling.x,draw.style.textureTiling.y,draw.style.specularStrength,draw.style.shininess,glm::determinant(glm::mat3(draw.matrix))<0,pass,0,data.pomField.get()};
            while(groups_.contains(key)&&groups_.at(key)->submission==submission_&&groups_.at(key)->records.size()+18>std::size_t(maxRecords_))++std::get<12>(key);
            auto& stored=groups_[key];if(!stored)stored=std::make_unique<Group>();auto& group=*stored;
            if(group.submission!=submission_){group.submission=submission_;group.last=age_;group.first=&draw;group.topology=data.topology;group.page=page;group.records.clear();group.dirty=true;group.mask=0;plan.groups.push_back(&group);}
            Entry entry;entry.mesh=draw.mesh;entry.data=&data;entry.resource=data.resource;entry.topology=data.topology.get();entry.settings=draw.settings;entry.color=draw.color;entry.tiling=draw.style.textureTiling;entry.specular=draw.style.specularStrength;entry.shininess=draw.style.shininess;entry.mirrored=std::get<10>(key);entry.location=location;entry.pomField=data.pomField.get();entry.group=&group;entry.offset=group.records.size();
            group.records.resize(group.records.size()+18);plan.entries.push_back(entry);
            }
        }else ++statistics_.planReuses;
        const bool viewChanged=!plan.viewValid||plan.vp!=vp;
        for(std::size_t index=0;index<draws.size();++index){auto& entry=plan.entries[index];const auto& draw=draws[index];const auto& data=*draw.mesh->terrainDraw();auto& group=*entry.group;
            if(group.submission!=submission_){group.submission=submission_;group.last=age_;group.first=&draw;group.mask=0;}
            group.mask|=data.data->surfaceMask;
            touch(entry.location,data,upload);
            const bool matrixChanged=!entry.valid||entry.matrix!=draw.matrix;
            const auto assign=[&](std::size_t offset,glm::vec4 value){auto& record=group.records[entry.offset+offset];if(record!=value){record=value;group.dirty=true;}};
            if(!entry.valid||entry.parameters!=data.parametersRevision||matrixChanged){
                for(int column=0;column<4;++column){assign(column,draw.matrix[column]);assign(4+column,data.texture[column]);}
                assign(8,data.rect);assign(9,data.edges);assign(10,data.bounds);assign(11,glm::vec4(data.limit,data.morph));assign(12,glm::vec4(data.camera,data.data->skirtDepth));assign(13,glm::vec4(float(entry.location.layer),0,0,0));
                entry.parameters=data.parametersRevision;++statistics_.parameterRecords;
            }
            if(viewChanged||matrixChanged){const auto clip=vp*draw.matrix;for(int column=0;column<4;++column)assign(14+column,clip[column]);++statistics_.clipRecords;}
            entry.matrix=draw.matrix;entry.valid=true;
        }
        plan.vp=vp;plan.viewValid=true;
        for(auto* group:plan.groups) {
            const auto& first=*group->first;apply(first);
            material.use(pass);auto& shader=material.shader();setDrawUniforms(shader,false,glm::mat4(1),vp,first.style);const auto& field=first.mesh->terrainDraw()->pomField;if(field)field->bind(shader);
            if(group->dirty){group->buffer.Upload(group->records.data(),group->records.size()*sizeof(glm::vec4));group->dirty=false;++statistics_.parameterUploads;}
            if(!group->texture)glGenTextures(1,&group->texture);
            gl::ActiveTexture(gl::Texture0+37);glBindTexture(0x8C2A,group->texture);gl::TexBuffer(0x8C2A,0x8814,group->buffer.id());gl::BindSampler(37,0);
            gl::ActiveTexture(gl::Texture0+38);glBindTexture(0x8C1A,group->page->heights);gl::BindSampler(38,0);
            gl::ActiveTexture(gl::Texture0+39);glBindTexture(0x8C1A,group->page->colors);gl::BindSampler(39,0);
            shader.setInt("terrainPatchData",37);shader.setInt("terrainBatchHeights",38);shader.setInt("terrainBatchColors",39);shader.setBool("terrainGpu",true);shader.setBool("terrainBatch",true);
            surfaceCache_->bind(shader,group->mask);gl::ActiveTexture(gl::Texture0+43);glBindTexture(0x8C1A,group->page->surfaces);gl::BindSampler(43,0);shader.setInt("terrainSurfaceWeights",43);shader.setBool("terrainSurfaceBatch",true);
            const auto cull=glIsEnabled(GL_CULL_FACE);if(first.settings->doubleSided)glDisable(GL_CULL_FACE);
            glFrontFace(glm::determinant(glm::mat3(first.matrix))<0?GL_CW:GL_CCW);
            DrawCalls::Scope scope(std::nullopt,pass,first.object?std::string_view(first.object->name):std::string_view("Terrain"),"TerrainBatch",first.object?first.object->id():0);
            const auto count=static_cast<GLsizei>(group->records.size()/18);group->topology->drawInstances(count);++statistics_.draws;statistics_.patches+=count;
            shader.setBool("terrainBatch",false);shader.setBool("terrainGpu",false);glFrontFace(GL_CCW);if(cull)glEnable(GL_CULL_FACE);
        }
    }
private:
    struct Slot {std::shared_ptr<const TerrainData> data;std::uint64_t last=0;};
    struct Page {
        GLuint heights=0,colors=0,surfaces=0;int resolution=0,capacity=0,next=0;std::vector<Slot> slots;std::vector<int> free;
        ~Page(){if(heights)glDeleteTextures(1,&heights);if(colors)glDeleteTextures(1,&colors);if(surfaces)glDeleteTextures(1,&surfaces);}
    };
    struct Location {Page* page=nullptr;int layer=0;};
    using Key=std::tuple<const Mesh*,const MaterialSettings*,Page*,float,float,float,float,float,std::optional<float>,std::optional<float>,bool,std::string,int,const TerrainPomField*>;
    struct Group {
        GpuBuffer buffer;GLuint texture=0;std::shared_ptr<const Mesh> topology;Page* page=nullptr;const SceneMeshDraw* first=nullptr;
        std::uint64_t submission=0,last=0;std::vector<glm::vec4> records;bool dirty=false;std::uint16_t mask=0;
        ~Group(){if(texture)glDeleteTextures(1,&texture);}
    };
    struct Entry {
        const Mesh* mesh=nullptr;const TerrainDrawData* data=nullptr;const TerrainPomField* pomField=nullptr;std::uint64_t resource=0,parameters=0;const Mesh* topology=nullptr;
        const MaterialSettings* settings=nullptr;glm::vec3 color{1};glm::vec2 tiling{1};std::optional<float> specular,shininess;bool mirrored=false,valid=false;
        Location location;Group* group=nullptr;std::size_t offset=0;glm::mat4 matrix{0};
    };
    struct Plan {std::vector<Entry> entries;std::vector<Group*> groups;glm::mat4 vp{0};bool viewValid=false;std::uint64_t last=0;};
    static bool matches(const Entry& entry,const SceneMeshDraw& draw){const auto* data=draw.mesh->terrainDraw();return entry.mesh==draw.mesh&&entry.data==data&&entry.pomField==data->pomField.get()&&entry.resource==data->resource&&entry.topology==data->topology.get()&&entry.settings==draw.settings&&entry.color==draw.color&&entry.tiling==draw.style.textureTiling&&entry.specular==draw.style.specularStrength&&entry.shininess==draw.style.shininess&&(entry.matrix==draw.matrix||entry.mirrored==(glm::determinant(glm::mat3(draw.matrix))<0));}
    struct UploadState {
        GLint active=0,unpack=0,buffer=0;std::array<GLint,6> values{};
        static constexpr std::array<GLenum,6> fields{GL_UNPACK_ALIGNMENT,0x0CF2,0x0CF3,0x0CF4,0x806E,0x806D};
        UploadState(){glGetIntegerv(0x84E0,&active);glGetIntegerv(0x88EF,&unpack);glGetIntegerv(0x8C2A,&buffer);for(std::size_t i=0;i<fields.size();++i){glGetIntegerv(fields[i],&values[i]);glPixelStorei(fields[i],i?0:1);}gl::BindBuffer(0x88EC,0);}
        ~UploadState(){for(std::size_t i=0;i<fields.size();++i)glPixelStorei(fields[i],values[i]);gl::BindBuffer(0x88EC,unpack);gl::BindBuffer(0x8C2A,buffer);gl::ActiveTexture(active);}
    };
    std::shared_ptr<TerrainSurfaceGpu> surfaceCache_=TerrainSurfaceGpu::acquire();
    GLint maxLayers_=0,maxSize_=0,maxRecords_=0;
    std::uint64_t age_=0,submission_=0;Statistics statistics_;
    std::vector<std::unique_ptr<Page>> pages_;std::map<std::uint64_t,Location> locations_;
    std::map<Key,std::unique_ptr<Group>> groups_;std::map<std::string,Plan> plans_;
    std::vector<float> heightStaging_;std::vector<glm::vec3> colorStaging_;
    Location publish(const TerrainDrawData& draw,std::optional<UploadState>& upload) {
        auto found=locations_.find(draw.resource);Location location;
        if(found!=locations_.end())location=found->second;
        else {
            if(!upload)upload.emplace();
            const int resolution=draw.data->resolution;
            for(auto& page:pages_)if(page->resolution==resolution&&(!page->free.empty()||page->next<page->capacity)){location.page=page.get();break;}
            if(!location.page){
                auto page=std::make_unique<Page>();page->resolution=resolution;page->capacity=int(std::min<std::size_t>({512,std::size_t(maxLayers_/4),std::max<std::size_t>(1,16*1024*1024/(std::size_t(resolution)*resolution*16))}));page->slots.resize(page->capacity);
                const auto allocate=[&](GLuint& texture,GLint format){glGenTextures(1,&texture);gl::ActiveTexture(gl::Texture0+38);glBindTexture(0x8C1A,texture);glTexParameteri(0x8C1A,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(0x8C1A,GL_TEXTURE_MAG_FILTER,GL_NEAREST);glTexParameteri(0x8C1A,GL_TEXTURE_WRAP_S,gl::ClampToEdge);glTexParameteri(0x8C1A,GL_TEXTURE_WRAP_T,gl::ClampToEdge);gl::TexImage3D(0x8C1A,0,format,resolution,resolution,page->capacity,0,format==0x822E?0x1903:GL_RGB,GL_FLOAT,nullptr);};
                allocate(page->heights,0x822E);allocate(page->colors,0x8815);location.page=page.get();pages_.push_back(std::move(page));
            }
            if(location.page->free.empty())location.layer=location.page->next++;else{location.layer=location.page->free.back();location.page->free.pop_back();}
            locations_.emplace(draw.resource,location);
        }
        touch(location,draw,upload);return location;
    }
    void touch(Location location,const TerrainDrawData& draw,std::optional<UploadState>& upload) {
        auto& slot=location.page->slots[location.layer];slot.last=age_;
        if(slot.data!=draw.data){
            const int n=draw.data->resolution;
            const auto heightDirty=slot.data?draw.data->changedBounds(*slot.data,true):glm::ivec4(0,0,n-1,n-1);
            const auto colorDirty=slot.data?draw.data->changedColorBounds(*slot.data):glm::ivec4(0,0,n-1,n-1);
            const glm::ivec4 dirty{glm::min(glm::ivec2(heightDirty),glm::ivec2(colorDirty)),glm::max(glm::ivec2(heightDirty.z,heightDirty.w),glm::ivec2(colorDirty.z,colorDirty.w))};
            if(dirty.x<=dirty.z){
                if(!upload)upload.emplace();
                const auto send=[&](glm::ivec4 region,GLuint texture,GLenum format,const auto& samples,auto& staging,std::uint64_t& count){
                    if(region.x>region.z)return;
                    const int width=region.z-region.x+1,height=region.w-region.y+1;staging.clear();staging.reserve(std::size_t(width)*height);
                    for(int z=region.y;z<=region.w;++z)for(int x=region.x;x<=region.z;++x)staging.push_back(samples[draw.data->index(x,z)]);
                    gl::ActiveTexture(gl::Texture0+38);glBindTexture(0x8C1A,texture);gl::TexSubImage3D(0x8C1A,0,region.x,region.y,location.layer,width,height,1,format,GL_FLOAT,staging.data());
                    count+=staging.size();statistics_.textureBytes+=staging.size()*sizeof(staging.front());
                };
                send(heightDirty,location.page->heights,0x1903,draw.data->heights,heightStaging_,statistics_.heightSamples);
                send(colorDirty,location.page->colors,GL_RGB,draw.data->colors,colorStaging_,statistics_.colorSamples);
                statistics_.textureSamples+=std::uint64_t(dirty.z-dirty.x+1)*(dirty.w-dirty.y+1);
            }
            const bool surfaceChanged=!slot.data||!draw.data->surfaces.sharesStorage(slot.data->surfaces);
            if(surfaceChanged&&(draw.data->surfaceMask||location.page->surfaces)){
                if(!upload)upload.emplace();gl::ActiveTexture(gl::Texture0+43);
                if(!location.page->surfaces){glGenTextures(1,&location.page->surfaces);glBindTexture(0x8C1A,location.page->surfaces);glTexParameteri(0x8C1A,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(0x8C1A,GL_TEXTURE_MAG_FILTER,GL_LINEAR);glTexParameteri(0x8C1A,GL_TEXTURE_WRAP_S,0x812F);glTexParameteri(0x8C1A,GL_TEXTURE_WRAP_T,0x812F);std::vector<unsigned char> zero(std::size_t(n)*n*location.page->capacity*16);gl::TexImage3D(0x8C1A,0,0x8058,n,n,location.page->capacity*4,0,GL_RGBA,GL_UNSIGNED_BYTE,zero.data());}
                glBindTexture(0x8C1A,location.page->surfaces);const auto region=slot.data?draw.data->changedSurfaceBounds(*slot.data):glm::ivec4(0,0,n-1,n-1);const int width=region.z-region.x+1,height=region.w-region.y+1;std::vector<unsigned char> pixels(std::size_t(std::max(0,width))*std::max(0,height)*4);
                for(int plane=0;plane<4;++plane){for(int z=region.y;z<=region.w;++z)for(int x=region.x;x<=region.z;++x)for(int c=0;c<4;++c)pixels[(std::size_t(z-region.y)*width+x-region.x)*4+c]=static_cast<unsigned char>(std::clamp(draw.data->surfaces[draw.data->index(x,z)][plane*4+c],0.f,1.f)*255+.5f);if(width>0&&height>0)gl::TexSubImage3D(0x8C1A,0,region.x,region.y,location.layer*4+plane,width,height,1,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());}
            }
            slot.data=draw.data;
        }
    }
};
}
