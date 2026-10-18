#pragma once
#include "Rendering/Graphics/GpuBuffer.h"
#include <PxPhysicsAPI.h>
#include <glm/glm.hpp>
#include <map>
#include <set>
#include <memory>
#include <cstring>
#include <algorithm>
#include <cstdint>
#include <vector>

namespace engine {
class HeightfieldDebugMesh final {
public:
    struct Chunk {
        int row=0,column=0,rows=0,columns=0;
        GLuint vao=0;GpuBuffer vertices,indices;GLsizei count=0;
        glm::vec3 low{0},high{0};
        ~Chunk(){if(vao)gl::DeleteVertexArrays(1,&vao);}
        bool visible(const glm::mat4& matrix)const {
            const auto center=(low+high)*.5f,half=(high-low)*.5f;
            for(int axis=0;axis<3;++axis)for(float sign:{-1.f,1.f}) {
                const glm::vec4 plane{matrix[0][3]+sign*matrix[0][axis],matrix[1][3]+sign*matrix[1][axis],matrix[2][3]+sign*matrix[2][axis],matrix[3][3]+sign*matrix[3][axis]};
                if(glm::dot(glm::vec3(plane),center)+plane.w+glm::dot(glm::abs(glm::vec3(plane)),half)<0)return false;
            }
            return true;
        }
    };
    struct Cache {
        physx::PxHeightField* field=nullptr;physx::PxU32 timestamp=0;
        std::vector<physx::PxHeightFieldSample> samples;
        std::vector<std::unique_ptr<Chunk>> chunks;
        ~Cache(){if(field)field->release();}
    };
    void beginFrame(){seen_.clear();uploads_=0;drawnIndices_=0;}
    void endFrame(){std::erase_if(fields_,[&](const auto& item){return !seen_.contains(item.first);});}
    std::size_t uploads()const noexcept{return uploads_;}
    std::size_t drawnIndices()const noexcept{return drawnIndices_;}
    const Cache& prepare(physx::PxHeightField& field) {
        seen_.insert(&field);auto& stored=fields_[&field];
        if(!stored){stored=std::make_unique<Cache>();stored->field=&field;field.acquireReference();}
        auto& cache=*stored;const int rows=int(field.getNbRows()),columns=int(field.getNbColumns());
        if(!cache.samples.empty()&&cache.timestamp==field.getTimestamp())return cache;
        std::vector<physx::PxHeightFieldSample> samples(std::size_t(rows)*columns);
        const auto bytes=physx::PxU32(samples.size()*sizeof(physx::PxHeightFieldSample));
        if(field.saveCells(samples.data(),bytes)!=bytes)throw std::runtime_error("Cannot read collision heightfield.");
        if(cache.chunks.empty())for(int row=0;row<rows-1;row+=64)for(int column=0;column<columns-1;column+=64) {
            auto chunk=std::make_unique<Chunk>();chunk->row=row;chunk->column=column;
            chunk->rows=std::min(65,rows-row);chunk->columns=std::min(65,columns-column);cache.chunks.push_back(std::move(chunk));
        }
        for(auto& owned:cache.chunks) {
            auto& chunk=*owned;bool changed=cache.samples.empty();
            if(!changed)for(int row=0;row<chunk.rows&&!changed;++row) {
                const auto index=std::size_t(chunk.row+row)*columns+chunk.column;
                changed=std::memcmp(samples.data()+index,cache.samples.data()+index,std::size_t(chunk.columns)*sizeof(physx::PxHeightFieldSample))!=0;
            }
            if(changed){upload(chunk,samples,columns);++uploads_;}
        }
        cache.samples=std::move(samples);cache.timestamp=field.getTimestamp();return cache;
    }
    void draw(const Cache& cache,const glm::mat4& matrix) {
        for(const auto& chunk:cache.chunks)if(chunk->visible(matrix)) {
            gl::BindVertexArray(chunk->vao);glDrawElements(GL_LINES,chunk->count,GL_UNSIGNED_INT,nullptr);drawnIndices_+=std::size_t(chunk->count);
        }
    }
private:
    std::map<physx::PxHeightField*,std::unique_ptr<Cache>> fields_;
    std::set<physx::PxHeightField*> seen_;
    std::size_t uploads_=0,drawnIndices_=0;
    static void upload(Chunk& chunk,const std::vector<physx::PxHeightFieldSample>& samples,int columns) {
        std::vector<glm::vec3> vertices;std::vector<std::uint32_t> indices;
        vertices.reserve(std::size_t(chunk.rows)*chunk.columns);indices.reserve(std::size_t(chunk.rows)*chunk.columns*6);
        chunk.low=glm::vec3(std::numeric_limits<float>::max());chunk.high=-chunk.low;
        const auto line=[&](std::uint32_t a,std::uint32_t b){indices.push_back(a);indices.push_back(b);};
        for(int row=0;row<chunk.rows;++row)for(int column=0;column<chunk.columns;++column) {
            const auto& sample=samples[std::size_t(chunk.row+row)*columns+chunk.column+column];
            const glm::vec3 point{float(chunk.row+row),float(sample.height),float(chunk.column+column)};
            vertices.push_back(point);chunk.low=glm::min(chunk.low,point);chunk.high=glm::max(chunk.high,point);
            const auto a=std::uint32_t(row*chunk.columns+column),b=a+std::uint32_t(chunk.columns),c=a+1;
            if(row+1<chunk.rows)line(a,b);
            if(column+1<chunk.columns)line(a,c);
            if(row+1<chunk.rows&&column+1<chunk.columns){if(sample.tessFlag())line(a,b+1);else line(b,c);}
        }
        chunk.vertices.Upload(vertices.data(),vertices.size()*sizeof(glm::vec3),gl::StaticDraw);
        chunk.indices.Upload(indices.data(),indices.size()*sizeof(std::uint32_t),gl::StaticDraw);
        if(!chunk.vao)gl::GenVertexArrays(1,&chunk.vao);
        gl::BindVertexArray(chunk.vao);gl::BindBuffer(gl::ArrayBuffer,chunk.vertices.id());
        gl::EnableVertexAttribArray(0);gl::VertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(glm::vec3),nullptr);
        gl::BindBuffer(gl::ElementArrayBuffer,chunk.indices.id());chunk.count=static_cast<GLsizei>(indices.size());
    }
};
}
