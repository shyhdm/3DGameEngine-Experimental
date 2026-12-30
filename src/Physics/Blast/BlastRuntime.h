#pragma once
#include "BlastPacket.h"
#include "Rendering/Models/ModelLibrary.h"
#include <NvBlast.h>
#include <NvBlastExtDamageShaders.h>
#include <string_view>
#include <filesystem>
#include <numeric>
#include <chrono>
#include <deque>

namespace engine::fracture {
struct Face {unsigned slot;int cut;};
struct Piece {
    std::vector<Face> faces;
    std::shared_ptr<ModelData> mesh;glm::vec3 center{};float volume=0,shellDepth=0;};
struct Asset {
    std::vector<Piece> pieces;
    std::vector<BlastEdge> edges;
    std::string error;
    bool ready=false;
    void read(const BlastPacket& data){
        if(data.parts<2||data.parts>32||!data.edges||data.edges>512)throw std::runtime_error("Invalid Blast graph");
        edges.assign(data.links,data.links+data.edges);
        for(const auto& e:edges){
            if(!std::isfinite(e.area)||e.area<=0)throw std::runtime_error("Invalid Blast surface area");
            for(int k=0;k<3;k++)if(!std::isfinite(e.center[k])||!std::isfinite(e.normal[k]))
                throw std::runtime_error("Invalid Blast interface");
        }
        std::vector<bool> seen(data.parts);seen[0]=true;
        for(unsigned i=0;i<data.parts;i++)for(auto e:edges){
            if(e.a>=data.parts||e.b>=data.parts||e.a==e.b)throw std::runtime_error("Invalid Blast bond");
            if(seen[e.a]||seen[e.b])seen[e.a]=seen[e.b]=true;
        }
        for(unsigned i=0;i<data.parts;i++){
            auto first=data.ends[i],end=data.ends[i+1];
            if(!seen[i]||end>data.outputLimit||end<=first||(end-first)%3)throw std::runtime_error("Disconnected Blast asset");
            Piece p;p.shellDepth=data.shellDepth;p.mesh=std::make_shared<ModelData>();
            glm::dvec3 sum(0);double volume=0;
            std::map<unsigned,double> exteriorArea;
            for(auto j=first;j<end;j++){
                const auto& v=data.points[j];Vertex a;
                a.position={v.x,v.y,v.z};a.texCoord={v.u,v.v};a.normal={v.nx,v.ny,v.nz};
                a.tangent={v.tx,v.ty,v.tz,v.tw};a.texCoord1={v.u1,v.v1};a.texCoord2={v.u2,v.v2};
                a.color={v.r,v.g,v.b,v.a};
                auto& m=*p.mesh;m.indices.push_back(unsigned(m.vertices.size()));m.vertices.push_back(a);
                if(m.vertices.size()%3==0){
                    auto* tri=&m.vertices[m.vertices.size()-3];
                    glm::dvec3 x=tri[0].position,y=tri[1].position,z=tri[2].position;
                    double dv=p.shellDepth>0?.5*glm::length(glm::cross(y-x,z-x))*p.shellDepth:glm::dot(x,glm::cross(y,z))/6.;
                    volume+=dv;sum+=(x+y+z)*(dv/(p.shellDepth>0?3.:4.));
                    auto normal=glm::cross(y-x,z-x);
                    auto& face=p.faces.emplace_back(Face{data.slots[j/3],data.cuts[j/3]});
                    if(face.slot!=UINT32_MAX)exteriorArea[face.slot]+=glm::length(normal);
                    if(glm::length(normal)>1.e-12)for(int k=0;k<3;k++)
                        if(!(glm::length(tri[k].normal)>.1f))tri[k].normal=glm::vec3(glm::normalize(normal));
                }
            }
            if(!std::isfinite(volume)||std::abs(volume)<1.e-10)throw std::runtime_error("Degenerate Blast piece");
            p.volume=float(std::abs(volume));p.center=glm::vec3(sum/volume);
            // Cuts have UVs but no authored material. Use the dominant outer
            // surface of the cell, consistently across later splits.
            unsigned dominant=0;double area=-1;
            for(auto [slot,size]:exteriorArea)if(size>area){area=size;dominant=slot;}
            for(auto& face:p.faces)if(face.slot==UINT32_MAX)face.slot=dominant;
            pieces.push_back(std::move(p));
        }
        ready=true;
    }
};

// Keep the original closed cells for collisions and subsequent splits.
// The visible surface alone omits interfaces within a connected group.
struct Fragment {
    std::shared_ptr<Asset> asset;
    std::vector<unsigned> nodes;
    glm::vec3 origin;
    unsigned generation;
    std::vector<unsigned> slotIds;
    std::shared_ptr<Asset> subset()const{
        auto part=std::make_shared<Asset>();
        std::vector<unsigned> index(asset->pieces.size(),UINT32_MAX);
        for(auto id:nodes){
            index.at(id)=unsigned(part->pieces.size());
            part->pieces.push_back(asset->pieces.at(id));
        }
        for(auto e:asset->edges)
            if(index[e.a]!=UINT32_MAX&&index[e.b]!=UINT32_MAX)
                {e.a=index[e.a];e.b=index[e.b];part->edges.push_back(e);}
        part->ready=true;
        return part;
    }
};

// One low-priority native job per scene. Neither unloading a scene nor destroying
// an instance can leave a thread executing code in an unloaded engine DLL.
class Cache {
    struct Entry {
        ModelType type;
        std::shared_ptr<const ModelData> source;
        std::shared_ptr<Asset> asset;
    };
    std::deque<Entry> entries;
    HANDLE job=nullptr,mapping=nullptr,process=nullptr;
    BlastPacket* data=nullptr;
    ULONGLONG started=0;
    std::shared_ptr<Asset> current;
    void close(){
        if(job)CloseHandle(job);
        if(process)CloseHandle(process);
        if(data)UnmapViewOfFile(data);
        if(mapping)CloseHandle(mapping);
        process=job=mapping=nullptr;data=nullptr;current.reset();
    }
    void launch(const Entry& entry){
        current=entry.asset;
        auto source=entry.source;
        if(!source){
            auto m=ModelBuilder::Create(entry.type==ModelType::Plane?ModelType::Box:entry.type);
            if(entry.type==ModelType::Plane)for(auto& v:m.vertices)v.position.y*=.04f;
            source=std::make_shared<ModelData>(std::move(m));
        }
        if(source->indices.empty()||source->indices.size()>BlastPacket::inputLimit)
            throw std::runtime_error("网格为空或超出预切割预算");
        auto token=L"Local\\Blast-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64())+L"-"+std::to_wstring(reinterpret_cast<uintptr_t>(this));
        mapping=CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,sizeof(BlastPacket),token.c_str());
        if(!mapping||GetLastError()==ERROR_ALREADY_EXISTS)throw std::runtime_error("Blast mapping failed");
        data=static_cast<BlastPacket*>(MapViewOfFile(mapping,FILE_MAP_ALL_ACCESS,0,0,sizeof(BlastPacket)));
        if(!data)throw std::runtime_error("Blast mapping unavailable");
        // Imported primitives are flattened in draw order (including mirrored nodes).
        // Only carry indices through the cache, never instance material overrides.
        size_t face=0;
        for(unsigned i=0;i<source->parts.size();++i){
            auto& mesh=source->parts[i].mesh;
            auto count=mesh?(mesh->indices.empty()?mesh->vertices.size():mesh->indices.size()):0;
            if(count%3||face+count/3>source->indices.size()/3)throw std::runtime_error("Invalid Blast material range");
            std::fill_n(data->slots+face,count/3,i);face+=count/3;
        }
        if(!source->parts.empty()&&face!=source->indices.size()/3)throw std::runtime_error("Incomplete Blast material ranges");
        if(!face)std::fill_n(data->slots,source->indices.size()/3,0u);
        data->count=0;
        for(auto i:source->indices){
            auto& v=source->vertices.at(i);
            data->points[data->count++]={v.position.x,v.position.y,v.position.z,v.normal.x,v.normal.y,v.normal.z,v.texCoord.x,v.texCoord.y,
                v.tangent.x,v.tangent.y,v.tangent.z,v.tangent.w,v.texCoord1.x,v.texCoord1.y,
                v.texCoord2.x,v.texCoord2.y,v.color.r,v.color.g,v.color.b,v.color.a};
        }
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE|JOB_OBJECT_LIMIT_PROCESS_MEMORY;
        limits.ProcessMemoryLimit=512ull<<20;
        job=CreateJobObjectW(nullptr,nullptr);
        if(!job||!SetInformationJobObject(job,JobObjectExtendedLimitInformation,&limits,sizeof limits))throw std::runtime_error("Cannot limit Blast job");
        wchar_t path[32768]={};GetModuleFileNameW(nullptr,path,32768);
        auto exe=std::filesystem::path(path).parent_path()/L"EngineBlastCooker.exe";
        auto args=L"\""+exe.wstring()+L"\" "+token;
        STARTUPINFOW si{};si.cb=sizeof si;PROCESS_INFORMATION pi{};
        if(!CreateProcessW(exe.c_str(),args.data(),nullptr,nullptr,FALSE,CREATE_SUSPENDED|CREATE_NO_WINDOW|BELOW_NORMAL_PRIORITY_CLASS,nullptr,nullptr,&si,&pi))
            throw std::runtime_error("Cannot start Blast cooker");
        process=pi.hProcess;started=GetTickCount64();
        bool ok=AssignProcessToJobObject(job,process)&&ResumeThread(pi.hThread)!=DWORD(-1);
        CloseHandle(pi.hThread);
        if(!ok){TerminateProcess(process,1);throw std::runtime_error("Blast job rejected");}
    }
public:
    ~Cache(){close();}
    std::shared_ptr<Asset> request(ModelType type,std::shared_ptr<const ModelData> source){
        for(auto& e:entries)if(e.type==type&&e.source==source)return e.asset;
        auto asset=std::make_shared<Asset>();entries.push_back({type,source,asset});return asset;
    }
    void tick(){
        try{
            if(current){
                DWORD exitCode=1;
                if(WaitForSingleObject(process,0)==WAIT_TIMEOUT){
                    if(GetTickCount64()-started<5000)return;
                    throw std::runtime_error("预切割超时");
                }
                if(!GetExitCodeProcess(process,&exitCode)||exitCode)throw std::runtime_error("预切割失败，检查网格退化或切割预算");
                current->read(*data);close();
            }
            if(entries.size()>12)std::erase_if(entries,[](auto& e){return e.asset.use_count()==1;});
            for(auto& e:entries)if(!e.asset->ready&&e.asset->error.empty()&&e.asset.use_count()>1){launch(e);break;}
        }catch(const std::exception& ex){if(current)current->error=ex.what();close();}
    }
};

// Allocate on first qualifying hit. Each object owns its own bond health;
// descendants share the same native family, never the mutable state of another instance.
struct Family {
    using Buffer=std::vector<std::max_align_t>;
    // The asset is immutable. History shares it but never a live actor or family.
    std::shared_ptr<Buffer> storage;
    Buffer memory;
    NvBlastActor* first=nullptr;
    struct Release {void operator()(NvBlastExtDamageAccelerator* a)const{a->release();}};
    std::unique_ptr<NvBlastExtDamageAccelerator,Release> accelerator;
    std::vector<NvBlastBondFractureData> commands;
    glm::vec3 authoredScale{1.f};
    float cellSize=0;
    unsigned capacity=0;
    Family(const Family&)=delete;
    Family& operator=(const Family&)=delete;
    Family(const std::vector<glm::vec3>& centers,const std::vector<BlastEdge>& edges,
           const Asset* solid=nullptr,glm::vec3 scale=glm::vec3(1)):authoredScale(scale){
        const float determinant=std::abs(scale.x*scale.y*scale.z);
        if(!(determinant>0)||!std::isfinite(determinant))throw std::runtime_error("Invalid fracture scale");
        unsigned n=unsigned(centers.size());
        std::vector<NvBlastChunkDesc> chunks(n+1);
        chunks[0].parentChunkDescIndex=UINT32_MAX;chunks[0].volume=0;
        for(unsigned i=0;i<n;i++){
            auto& c=chunks[i+1];c.flags=NvBlastChunkDesc::SupportFlag;c.volume=solid?solid->pieces[i].volume*determinant:1.f;
            chunks[0].volume+=c.volume;
            for(int j=0;j<3;j++){
                c.centroid[j]=centers[i][j]*scale[j];
                chunks[0].centroid[j]+=c.centroid[j]*c.volume;
            }
        }
        for(auto& x:chunks[0].centroid)x/=chunks[0].volume;
        cellSize=std::cbrt(chunks[0].volume/n);
        if(solid&&solid->pieces.front().shellDepth>0){
            // The damage radius follows spacing along the surface, not wall thickness.
            float length=0;
            for(auto& e:edges)length+=glm::length((centers[e.a]-centers[e.b])*scale);
            if(!edges.empty())cellSize=std::max(cellSize,length/float(edges.size()));
        }
        std::vector<NvBlastBondDesc> bonds;
        for(auto e:edges){
            NvBlastBondDesc b{};b.chunkIndices[0]=e.a+1;b.chunkIndices[1]=e.b+1;
            auto d=(centers[e.b]-centers[e.a])*scale;
            glm::vec3 normal,center;
            if(solid){
                // Inverse transpose for normals, surface Jacobian for area.
                normal=glm::vec3(e.normal[0],e.normal[1],e.normal[2]);
                if(!(glm::length(normal)>1.e-8f))throw std::runtime_error("Missing Blast interface normal");
                normal=glm::normalize(normal)/scale;
                b.bond.area=e.area*determinant*glm::length(normal);
                normal=glm::normalize(normal);
                if(glm::dot(normal,d)<0)normal=-normal;
                center=glm::vec3(e.center[0],e.center[1],e.center[2])*scale;
            }else{
                // Attachment links have no geometric cut surface.
                normal=glm::length(d)>1.e-6f?glm::normalize(d):glm::vec3(0,1,0);
                center=(centers[e.a]+centers[e.b])*.5f;b.bond.area=e.area;
            }
            for(int j=0;j<3;j++){b.bond.normal[j]=normal[j];b.bond.centroid[j]=center[j];}
            bonds.push_back(b);
        }
        NvBlastAssetDesc desc{n+1,chunks.data(),unsigned(bonds.size()),bonds.data()};
        auto buffer=[](size_t size){return Buffer(size/sizeof(std::max_align_t)+1);};
        storage=std::make_shared<Buffer>(buffer(NvBlastGetAssetMemorySize(&desc,nullptr)));
        auto work=buffer(NvBlastGetRequiredScratchForCreateAsset(&desc,nullptr));
        auto* asset=NvBlastCreateAsset(storage->data(),&desc,work.data(),nullptr);
        if(!asset)throw std::runtime_error("Cannot initialize Blast graph");
        if(solid){
            capacity=NvBlastAssetGetBondCount(asset,nullptr);
            if(capacity!=edges.size())throw std::runtime_error("Unexpected Blast bond count");
            accelerator.reset(NvBlastExtDamageAcceleratorCreate(asset,1));
            if(!accelerator)throw std::runtime_error("Blast impact accelerator unavailable");
            commands.reserve(capacity);
        }
        memory=buffer(NvBlastAssetGetFamilyMemorySize(asset,nullptr));
        auto* family=NvBlastAssetCreateFamily(memory.data(),asset,nullptr);
        if(!family)throw std::runtime_error("Cannot initialize Blast graph");
        NvBlastActorDesc initial{};initial.uniformInitialBondHealth=initial.uniformInitialLowerSupportChunkHealth=1;
        // Use SDK order, not authoring order.
        std::vector<float> health;
        if(solid){
            auto* faces=NvBlastAssetGetBonds(asset,nullptr);
            health.resize(capacity);
            for(unsigned i=0;i<capacity;i++)
                health[i]=std::clamp(.65f+.55f*faces[i].area/(cellSize*cellSize),.65f,1.f);
            initial.initialBondHealths=health.data();
        }
        work=buffer(NvBlastFamilyGetRequiredScratchForCreateFirstActor(family,nullptr));
        first=NvBlastFamilyCreateFirstActor(family,&initial,work.data(),nullptr);
        if(!first)throw std::runtime_error("Cannot initialize Blast graph");
    }
    struct Snapshot {
        std::shared_ptr<Buffer> asset;
        glm::vec3 scale;
        float cell;
        unsigned capacity;
        Buffer actor;
    };
    Snapshot save(NvBlastActor* actor)const{
        const auto bytes=NvBlastActorGetSerializationSize(actor,nullptr);
        Snapshot s{storage,authoredScale,cellSize,capacity,Buffer(bytes/sizeof(std::max_align_t)+1)};
        if(!bytes||!NvBlastActorSerialize(s.actor.data(),bytes,actor,nullptr))
            throw std::runtime_error("Cannot save Blast actor");
        return s;
    }
    explicit Family(const Snapshot& s):storage(s.asset),authoredScale(s.scale),cellSize(s.cell),capacity(s.capacity){
        auto* asset=reinterpret_cast<NvBlastAsset*>(storage->data());
        memory.resize(NvBlastAssetGetFamilyMemorySize(asset,nullptr)/sizeof(std::max_align_t)+1);
        auto* family=NvBlastAssetCreateFamily(memory.data(),asset,nullptr);
        if(!family||!(first=NvBlastFamilyDeserializeActor(family,s.actor.data(),nullptr)))
            throw std::runtime_error("Cannot restore Blast actor");
        if(capacity){
            accelerator.reset(NvBlastExtDamageAcceleratorCreate(asset,1));
            if(!accelerator)throw std::runtime_error("Blast impact accelerator unavailable");
            commands.reserve(capacity);
        }
    }
    static std::vector<unsigned> nodes(NvBlastActor* actor){
        std::vector<unsigned> ids(NvBlastActorGetGraphNodeCount(actor,nullptr));
        ids.resize(NvBlastActorGetGraphNodeIndices(ids.data(),unsigned(ids.size()),actor,nullptr));
        return ids;
    }
    static std::vector<NvBlastActor*> damage(NvBlastActor* actor,std::vector<NvBlastBondFractureData>& hits){
        if(hits.empty())return {};
        NvBlastFractureBuffers cmd{unsigned(hits.size()),0,hits.data(),nullptr};
        NvBlastActorApplyFracture(nullptr,actor,&cmd,nullptr,nullptr);
        if(!NvBlastActorIsSplitRequired(actor,nullptr))return {};
        std::vector<NvBlastActor*> actors(NvBlastActorGetMaxActorCountForSplit(actor,nullptr));
        NvBlastActorSplitEvent result{nullptr,actors.data()};
        Buffer work(NvBlastActorGetRequiredScratchForSplit(actor,nullptr)/sizeof(std::max_align_t)+1);
        auto count=NvBlastActorSplit(&result,actor,unsigned(actors.size()),work.data(),nullptr,nullptr);
        if(count<2)return {};
        actors.resize(count);
        return actors;
    }
};

// Gameplay defaults in energy per unit area, not laboratory material data.
inline float toughness(std::string_view id){
    if(id.starts_with("material.glass."))return 48.f;
    if(id.starts_with("material.ceramic."))return 75.f;
    if(id.starts_with("material.metal."))return 255.f;
    return 105.f;
}
inline float attachmentDamage(float energy,std::string_view id){
    return std::min(1.f,energy/(.15f*toughness(id)));
}
inline std::vector<NvBlastActor*> impact(Family& family,NvBlastActor* actor,const glm::vec3& local,
                                        glm::vec3 origin,glm::vec3 scale,float energy,std::string_view material){
    if(NvBlastActorGetGraphNodeCount(actor,nullptr)<2||!(energy>0))return {};
    const auto point=(local/scale+origin)*family.authoredScale;
    const auto resize=glm::abs(scale/family.authoredScale);
    const float size=family.cellSize*std::cbrt(resize.x*resize.y*resize.z);
    const float ratio=energy/(toughness(material)*size*size);
    const float inner=family.cellSize*(1.58f+.20f*std::log2(std::max(1.f,ratio)));
    NvBlastExtImpactSpreadDamageDesc desc{std::min(1.f,ratio),{point.x,point.y,point.z},inner,inner+family.cellSize*.8f};
    // Accelerator and scratch are family-local, used serially on the simulation thread.
    NvBlastExtProgramParams params(&desc,nullptr,family.accelerator.get());
    NvBlastDamageProgram program{NvBlastExtImpactSpreadGraphShader,NvBlastExtImpactSpreadSubgraphShader};
    auto& hits=family.commands;
    hits.resize(family.capacity);
    NvBlastFractureBuffers buffers{family.capacity,0,hits.data(),nullptr};
    NvBlastActorGenerateFracture(&buffers,actor,program,&params,nullptr,nullptr);
    hits.resize(buffers.bondFractureCount);
    return Family::damage(actor,hits);
}
}
