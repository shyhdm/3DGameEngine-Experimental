// Included inside RayReflections. Base terrain layers share the ray texture table;
// neither secondary hits nor visibility queries perform height-field marching.
    struct RayTerrainSurface {
        std::shared_ptr<const TerrainData> data;
        std::array<std::shared_ptr<Texture>,4> weights{};
        std::array<glm::vec4,34> records{};
        int offset=-1;
        bool weightsChanged=true;
    };
    std::map<std::uint64_t,RayTerrainSurface> terrainSurfaces_;
    std::map<std::array<std::uint8_t,4>,std::weak_ptr<Texture>> uniformTerrainWeights_;
    std::shared_ptr<TerrainSurfaceGpu> terrainSurfaceGpu_;
    bool terrainPomActive_=false;
    void prepareTerrainSurfaces(const std::vector<Entry>& entries){
        std::set<std::uint64_t> retained;terrainPomActive_=false;
        const auto& library=TerrainSurfaceLibrary::instance();
        for(const auto& entry:entries){
            const auto* draw=entry.mesh->terrainDraw();if(!draw||!draw->data->surfaceMask||!retained.insert(draw->resource).second)continue;
            for(int id=0;id<16&&id<int(library.surfaces.size());++id)
                if((draw->data->surfaceMask&(1u<<id))&&library.surfaces[id].pom&&library.surfaces[id].heightMeters>0.f)terrainPomActive_=true;
            if(!terrainSurfaceGpu_)terrainSurfaceGpu_=TerrainSurfaceGpu::acquire();
            auto& cached=terrainSurfaces_[draw->resource];const auto& data=*draw->data;
            if(!cached.data||cached.data->resolution!=data.resolution||!cached.data->surfaces.sharesStorage(data.surfaces)){
                const int size=data.resolution;std::vector<std::uint8_t> pixels(std::size_t(size)*size*4);
                TextureOptions options;options.repeat=false;options.flipVertically=false;
                for(int plane=0;plane<4;++plane){
                    for(std::size_t i=0;i<data.surfaces.size();++i)for(int c=0;c<4;++c)pixels[i*4+c]=std::uint8_t(std::clamp(data.surfaces[i][plane*4+c],0.f,1.f)*255+.5f);
                    // Replace the GL identity; the ray table notices it and invalidates history.
                    if(const auto uniform=uniformTerrainWeight(pixels)){
                        auto& shared=uniformTerrainWeights_[*uniform];auto texture=shared.lock();
                        if(!texture){texture=std::make_shared<Texture>(1,1,*uniform,options);shared=texture;}
                        cached.weights[plane]=std::move(texture);
                    }else cached.weights[plane]=std::make_shared<Texture>(size,size,pixels,options);
                }
                cached.weightsChanged=true;
            }
            cached.data=draw->data;
        }
        for(auto it=terrainSurfaces_.begin();it!=terrainSurfaces_.end();)if(!retained.contains(it->first))it=terrainSurfaces_.erase(it);else ++it;
        std::erase_if(uniformTerrainWeights_,[](const auto& entry){return entry.second.expired();});
    }
    int terrainSurfaceMaterial(const Entry& entry){
        const auto* draw=entry.mesh->terrainDraw();if(!draw||!draw->data->surfaceMask)return -1;
        auto& surface=terrainSurfaces_.at(draw->resource);std::array<glm::vec4,34> records{};
        MaterialMapping mapping;mapping.wrapS=mapping.wrapT=0x812F;
        for(int plane=0;plane<4;++plane)records[0][plane]=float(texture(surface.weights[plane].get(),mapping));
        records[1]=glm::vec4(float(surface.data->resolution),0,0,0);
        mapping.wrapS=mapping.wrapT=GL_REPEAT;
        const auto& library=TerrainSurfaceLibrary::instance();
        for(int id=0;id<16;++id){
            records[2+id*2]=glm::vec4(-1,-1,-1,1);
            if(!(surface.data->surfaceMask&(1u<<id))||id>=int(library.surfaces.size()))continue;
            const auto* color=terrainSurfaceGpu_->rayTexture(id,0);if(!color)continue;
            const auto& material=library.surfaces[id];
            records[2+id*2]={float(texture(color,mapping)),float(texture(terrainSurfaceGpu_->rayTexture(id,1),mapping)),float(texture(terrainSurfaceGpu_->rayTexture(id,2),mapping)),material.tileMeters};
            records[3+id*2]={material.roughnessScale,material.roughnessOffset,material.normalStrength,0};
            if(material.pom&&material.heightMeters>0.f)records[1].y=1.f;
        }
        const bool fresh=surface.offset<0;
        if(fresh){surface.offset=int(texels_.size());texels_.resize(texels_.size()+records.size());texturesDirty_=true;}
        if(fresh||surface.weightsChanged||surface.records!=records){
            for(std::size_t i=0;i<records.size();++i)texels_[surface.offset+i]=glm::floatBitsToUint(records[i]);
            surface.records=records;surface.weightsChanged=false;materialUpdates_.emplace_back(surface.offset,int(records.size()));
            if(!materialDirty_)resetLightingHistory(false);materialDirty_=true;
        }
        return surface.offset;
    }
