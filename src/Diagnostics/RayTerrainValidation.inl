// Test-only GPU readback, compared against the existing CPU terrain evaluator.
void validateTerrainGeometry(){
    float maxPosition=0,maxNormal=0,maxUv=0;std::size_t checked=0;
    for(const auto& [key,g]:geometry_)if(g.gpuTerrain){
        const auto& mesh=*reinterpret_cast<const Mesh*>(key.first);
        const auto [packed,positions]=hardware_->DebugTerrainGeometry(g.root);
        const auto vertices=mesh.vertices();const auto indices=mesh.indices();
        for(std::size_t t=0;t<g.triangleOrder.size();++t)for(int c=0;c<3;++c){
            const auto i=std::size_t(g.triangleOrder[t])*3+c;
            const auto& vertex=vertices[indices.empty()?i:indices[i]];
            const auto p=glm::vec3(packed[t*16+c]);
            const auto delta=glm::vec3(mesh.terrainDraw()->world*glm::vec4(p-vertex.position,0));
            if(!std::isfinite(glm::length(delta))||glm::vec3(positions[t*3+c])!=p){const auto q=glm::vec3(positions[t*3+c]);std::cerr<<"Mismatch root "<<g.root<<" triangle "<<t<<" corner "<<c<<" packed "<<p.x<<","<<p.y<<","<<p.z<<" BLAS "<<q.x<<","<<q.y<<","<<q.z<<" CPU "<<vertex.position.x<<","<<vertex.position.y<<","<<vertex.position.z<<std::endl;throw std::runtime_error("Terrain GPU position/BLAS mismatch");}
            maxPosition=std::max(maxPosition,glm::length(delta));
            maxNormal=std::max(maxNormal,glm::length(glm::vec3(packed[t*16+3+c])-vertex.normal));
            for(int uv=0;uv<3;++uv){
                const int component=(uv*3+c)*2;
                const auto& record=packed[t*16+10+component/4];
                maxUv=std::max(maxUv,glm::length(glm::vec2(record[component%4],record[component%4+1])-vertex.texCoord));
            }
            const auto color=glm::clamp(glm::vec3(vertex.color),glm::vec3(0),glm::vec3(1));
            const auto rgb=uint32_t(std::round(color.x*255))|(uint32_t(std::round(color.y*255))<<8)|(uint32_t(std::round(color.z*255))<<16);
            const auto actual=uint32_t(packed[t*16+2+c].w);
            for(int channel=0;channel<3;++channel)if(std::abs(int((rgb>>(channel*8))&255)-int((actual>>(channel*8))&255))>1)throw std::runtime_error("Terrain GPU color mismatch");
            ++checked;
        }
    }
    std::cout<<"Terrain GPU validation: "<<checked<<" corners; position "<<maxPosition<<" m; normal "<<maxNormal<<"; UV "<<maxUv<<std::endl;
    if(maxPosition>.01f||maxNormal>.003f||maxUv>.0001f)throw std::runtime_error("Terrain GPU deformation differs from CPU");
}
