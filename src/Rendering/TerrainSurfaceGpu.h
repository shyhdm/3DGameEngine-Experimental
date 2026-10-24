#pragma once
#include "Rendering/TerrainSurfaceLibrary.h"
#include "Rendering/TextureFiltering.h"
#include "Rendering/Shader.h"
#include "Rendering/Texture.h"
#include "Scene/TerrainData.h"
#include <map>

namespace engine {
class TerrainSurfaceGpu {
    GLuint color_=0,normal_=0,height_=0,bounds_=0;int capacity_=0;
    std::uint64_t uploads_=0;int filtering_=-1;
    std::array<int,16> slots_;std::array<const TerrainSurfacePixels*,16> published_{};
    using CopyImage=void(APIENTRY*)(GLuint,GLenum,GLint,GLint,GLint,GLint,GLuint,GLenum,GLint,GLint,GLint,GLint,GLsizei,GLsizei,GLsizei);
    static void configure(){glTexParameteri(0x8C1A,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(0x8C1A,GL_TEXTURE_MAG_FILTER,GL_LINEAR);glTexParameteri(0x8C1A,GL_TEXTURE_WRAP_S,GL_REPEAT);glTexParameteri(0x8C1A,GL_TEXTURE_WRAP_T,GL_REPEAT);TextureFiltering::applyBound(0x8C1A);}

    void grow(int size){
        const int n=TerrainSurfaceLibrary::instance().resolution;
        auto copy=reinterpret_cast<CopyImage>(glfwGetProcAddress("glCopyImageSubData"));if(capacity_&&!copy)throw std::runtime_error("Terrain texture cache requires ARB_copy_image");
        std::array<GLuint,3> old{color_,normal_,height_},next{};glGenTextures(3,next.data());
        for(int c=0;c<3;++c){glBindTexture(0x8C1A,next[c]);configure();gl::TexImage3D(0x8C1A,0,c==2?0x822C:0x8058,n,n,size,0,c==2?0x8227:GL_RGBA,c==2?GL_UNSIGNED_SHORT:GL_UNSIGNED_BYTE,nullptr);if(capacity_)copy(old[c],0x8C1A,0,0,0,0,next[c],0x8C1A,0,0,0,0,n,n,capacity_);}
        GLuint nextBounds=0;glGenTextures(1,&nextBounds);glBindTexture(0x8C1A,nextBounds);
        glTexParameteri(0x8C1A,GL_TEXTURE_MIN_FILTER,GL_NEAREST_MIPMAP_NEAREST);glTexParameteri(0x8C1A,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        // CopyImageSubData requires a complete destination texture, including every mip.
        int level=0;for(int width=std::min(n,256);width;width/=2,++level)
            gl::TexImage3D(0x8C1A,level,0x822C,width,width,size,0,0x8227,GL_UNSIGNED_SHORT,nullptr);
        glTexParameteri(0x8C1A,0x813D,level-1);
        if(capacity_)for(int mip=0,width=std::min(n,256);width;width/=2,++mip)
            copy(bounds_,0x8C1A,mip,0,0,0,nextBounds,0x8C1A,mip,0,0,0,width,width,capacity_);
        if(bounds_)glDeleteTextures(1,&bounds_);bounds_=nextBounds;
        glDeleteTextures(3,old.data());color_=next[0];normal_=next[1];height_=next[2];capacity_=size;
    }
    std::array<std::array<std::shared_ptr<Texture>,3>,16> rayTextures_{};
public:
    // Cached base maps for secondary rays. Never export or trace POM geometry.
    const Texture* rayTexture(int id,int component){
        if(id<0||id>=16||component<0||component>=3||slots_[id]<0)return nullptr;
        auto& cached=rayTextures_[id][component];if(cached)return cached.get();
        using Read=void(APIENTRY*)(GLuint,GLint,GLint,GLint,GLint,GLsizei,GLsizei,GLsizei,GLenum,GLenum,GLsizei,void*);
        auto read=reinterpret_cast<Read>(glfwGetProcAddress("glGetTextureSubImage"));
        if(!read)throw std::runtime_error("Ray terrain textures require texture subimage readback");
        int level=0,size=TerrainSurfaceLibrary::instance().resolution;while(size>1024){size/=2;++level;}
        std::vector<std::uint8_t> pixels(std::size_t(size)*size*4);
        GLint pbo;glGetIntegerv(0x88ED,&pbo);gl::BindBuffer(0x88EB,0);
        const std::array<GLenum,7> names{GL_PACK_ALIGNMENT,0x0D02,0x806C,0x0D04,0x0D03,0x806B,0x0D00};
        std::array<GLint,7> pack{};for(int i=0;i<7;++i){glGetIntegerv(names[i],&pack[i]);glPixelStorei(names[i],i==0?1:0);}
        read(component==0?color_:component==1?normal_:height_,level,0,0,slots_[id],size,size,1,GL_RGBA,GL_UNSIGNED_BYTE,GLsizei(pixels.size()),pixels.data());
        for(int i=0;i<7;++i)glPixelStorei(names[i],pack[i]);gl::BindBuffer(0x88EB,pbo);
        TextureOptions options;options.flipVertically=false;cached=std::make_shared<Texture>(size,size,pixels,options);return cached.get();
    }
    std::uint64_t uploads()const{return uploads_;}
    struct BoundsAudit {int layers=0,levels=0,mismatchedLevels=0;};
    // Explicit diagnostics only: read back all resident levels without changing GL pack state.
    BoundsAudit auditHeightBounds()const {
        BoundsAudit result;if(!bounds_)return result;
        const std::array<GLenum,7> names{GL_PACK_ALIGNMENT,0x0D02,0x806C,0x0D04,0x0D03,0x806B,0x0D00};
        struct Restore {
            GLint texture=0,pbo=0;std::array<GLint,7> pack{};
            const std::array<GLenum,7>& names;
            explicit Restore(const std::array<GLenum,7>& n):names(n){glGetIntegerv(0x8C1D,&texture);glGetIntegerv(0x88ED,&pbo);for(int i=0;i<7;++i)glGetIntegerv(names[i],&pack[i]);}
            ~Restore(){for(int i=0;i<7;++i)glPixelStorei(names[i],pack[i]);gl::BindBuffer(0x88EB,pbo);glBindTexture(0x8C1A,texture);}
        } restore(names);
        gl::BindBuffer(0x88EB,0);for(int i=0;i<7;++i)glPixelStorei(names[i],i==0?1:0);
        glBindTexture(0x8C1A,bounds_);
        const auto& surfaces=TerrainSurfaceLibrary::instance().surfaces;
        for(int id=0;id<int(surfaces.size());++id)if(slots_[id]>=0)++result.layers;
        int mip=0;for(int width=std::min(TerrainSurfaceLibrary::instance().resolution,256);width;width/=2,++mip){
            const auto count=std::size_t(width)*width*2;
            std::vector<std::uint16_t> pixels(count*capacity_);
            glGetTexImage(0x8C1A,mip,0x8227,GL_UNSIGNED_SHORT,pixels.data());
            for(int id=0;id<int(surfaces.size());++id)if(slots_[id]>=0){
                ++result.levels;const auto& source=surfaces[id].pixels;
                if(!source||mip>=int(source->heightBounds.levels.size())){++result.mismatchedLevels;continue;}
                const auto& expected=source->heightBounds.levels[mip].pixels;
                if(expected.size()!=count||!std::equal(expected.begin(),expected.end(),pixels.begin()+count*slots_[id]))++result.mismatchedLevels;
            }
        }
        return result;
    }

    TerrainSurfaceGpu(){slots_.fill(-1);}
    float appliedFiltering()const{if(!color_||TextureFiltering::maximum()<=1)return 1;GLint binding=0;glGetIntegerv(0x8C1D,&binding);glBindTexture(0x8C1A,color_);GLfloat level=1;glGetTexParameterfv(0x8C1A,0x84FE,&level);glBindTexture(0x8C1A,GLuint(binding));return level;}
    ~TerrainSurfaceGpu(){std::array<GLuint,3> ids{color_,normal_,height_};glDeleteTextures(3,ids.data());if(bounds_)glDeleteTextures(1,&bounds_);}
    static std::shared_ptr<TerrainSurfaceGpu> acquire(){static std::map<GLFWwindow*,std::weak_ptr<TerrainSurfaceGpu>> caches;auto& weak=caches[glfwGetCurrentContext()];auto result=weak.lock();if(!result){result=std::make_shared<TerrainSurfaceGpu>();weak=result;}return result;}
    void bind(Shader& shader,std::uint16_t mask){
        auto& library=TerrainSurfaceLibrary::instance();library.poll();
        GLint active;glGetIntegerv(0x84E0,&active);gl::ActiveTexture(gl::Texture0+40);
        // Publish one newly decoded material at a time, never decode PNG on render thread.
        for(int id=0;id<int(library.surfaces.size());++id)if(mask&(1u<<id)){
            if(published_[id])continue;library.request(id,true);auto& s=library.surfaces[id];if(!s.pixels||s.pixels->color.empty())continue;
            const auto& pixels=*s.pixels;const int slot=capacity_;grow(slot+1);slots_[id]=slot;published_[id]=s.pixels.get();++uploads_;
            GLint pbo,alignment,row,imageHeight;glGetIntegerv(0x88EF,&pbo);glGetIntegerv(GL_UNPACK_ALIGNMENT,&alignment);glGetIntegerv(0x0CF2,&row);glGetIntegerv(0x806E,&imageHeight);gl::BindBuffer(0x88EC,0);glPixelStorei(GL_UNPACK_ALIGNMENT,1);glPixelStorei(0x0CF2,0);glPixelStorei(0x806E,0);
            const std::array<GLuint,3> ids{color_,normal_,height_};
            for(int c=0;c<3;++c){glBindTexture(0x8C1A,ids[c]);const void* source=c==0?static_cast<const void*>(pixels.color.data()):c==1?static_cast<const void*>(pixels.normalRoughness.data()):static_cast<const void*>(pixels.aoHeight.data());gl::TexSubImage3D(0x8C1A,0,0,0,slot,pixels.size,pixels.size,1,c==2?0x8227:GL_RGBA,c==2?GL_UNSIGNED_SHORT:GL_UNSIGNED_BYTE,source);gl::GenerateMipmap(0x8C1A);glTexParameteri(0x8C1A,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);}
            glBindTexture(0x8C1A,bounds_);for(int level=0;level<int(pixels.heightBounds.levels.size());++level){const auto& bounds=pixels.heightBounds.levels[level];gl::TexSubImage3D(0x8C1A,level,0,0,slot,bounds.size,bounds.size,1,0x8227,GL_UNSIGNED_SHORT,bounds.pixels.data());}
            glPixelStorei(GL_UNPACK_ALIGNMENT,alignment);glPixelStorei(0x0CF2,row);glPixelStorei(0x806E,imageHeight);gl::BindBuffer(0x88EC,pbo);s.pixels->color.clear();s.pixels->color.shrink_to_fit();s.pixels->normalRoughness.clear();s.pixels->normalRoughness.shrink_to_fit();break;
        }
        if(capacity_>0&&filtering_!=TextureFiltering::requested()){
            for(GLuint id:{color_,normal_,height_}){glBindTexture(0x8C1A,id);TextureFiltering::applyBound(0x8C1A);}filtering_=TextureFiltering::requested();
        }
        shader.setBool("terrainSurfaceEnabled",mask!=0&&capacity_>0);
        if(mask&&capacity_){
            for(int c=0;c<3;++c){gl::ActiveTexture(gl::Texture0+40+c);glBindTexture(0x8C1A,c==0?color_:c==1?normal_:height_);gl::BindSampler(40+c,0);}
            gl::ActiveTexture(gl::Texture0+44);glBindTexture(0x8C1A,bounds_);gl::BindSampler(44,0);shader.setInt("terrainHeightBounds",44);
            shader.setInt("terrainSurfaceColor",40);shader.setInt("terrainSurfaceNormalRoughness",41);shader.setInt("terrainSurfaceAoHeight",42);
            for(int id=0;id<16;++id){glm::vec4 meta(-1,1,0,0);if(id<int(library.surfaces.size())){const auto& s=library.surfaces[id];meta={float(slots_[id]),s.tileMeters,s.heightMeters,s.pomEnabled()?1.f:0.f};}shader.setVector4("terrainSurfaceInfo["+std::to_string(id)+"]",meta);glm::vec4 material(1,0,1,0);if(id<int(library.surfaces.size())){const auto& s=library.surfaces[id];material={s.roughnessScale,s.roughnessOffset,s.effectiveNormalStrength(),0};}shader.setVector4("terrainSurfaceMaterial["+std::to_string(id)+"]",material);}
        }
        gl::ActiveTexture(active);
    }
};
// Four RGBA weight planes retain all 16 material weights at each sample.
struct TerrainSurfaceWeightsGpu {
    GLuint texture=0;std::shared_ptr<const TerrainData> uploaded;
    ~TerrainSurfaceWeightsGpu(){if(texture)glDeleteTextures(1,&texture);}
    void bind(Shader& shader,const std::shared_ptr<const TerrainData>& data){
        if(!data->surfaceMask){shader.setBool("terrainSurfaceEnabled",false);return;}
        GLint active;glGetIntegerv(0x84E0,&active);gl::ActiveTexture(gl::Texture0+43);
        if(!texture){glGenTextures(1,&texture);glBindTexture(0x8C1A,texture);glTexParameteri(0x8C1A,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(0x8C1A,GL_TEXTURE_MAG_FILTER,GL_LINEAR);glTexParameteri(0x8C1A,GL_TEXTURE_WRAP_S,0x812F);glTexParameteri(0x8C1A,GL_TEXTURE_WRAP_T,0x812F);gl::TexImage3D(0x8C1A,0,0x8058,data->resolution,data->resolution,4,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);}
        glBindTexture(0x8C1A,texture);
        if(!uploaded||!uploaded->surfaces.sharesStorage(data->surfaces)){
            const auto dirty=uploaded?data->changedSurfaceBounds(*uploaded):glm::ivec4(0,0,data->resolution-1,data->resolution-1);const int width=dirty.z-dirty.x+1,height=dirty.w-dirty.y+1;std::vector<unsigned char> pixels(std::size_t(std::max(0,width))*std::max(0,height)*4);
            GLint pbo,alignment,row;glGetIntegerv(0x88EF,&pbo);glGetIntegerv(GL_UNPACK_ALIGNMENT,&alignment);glGetIntegerv(0x0CF2,&row);gl::BindBuffer(0x88EC,0);glPixelStorei(GL_UNPACK_ALIGNMENT,1);glPixelStorei(0x0CF2,0);
            for(int plane=0;plane<4;++plane){for(int z=dirty.y;z<=dirty.w;++z)for(int x=dirty.x;x<=dirty.z;++x)for(int c=0;c<4;++c)pixels[(std::size_t(z-dirty.y)*width+x-dirty.x)*4+c]=static_cast<unsigned char>(std::clamp(data->surfaces[data->index(x,z)][plane*4+c],0.f,1.f)*255+.5f);if(width>0&&height>0)gl::TexSubImage3D(0x8C1A,0,dirty.x,dirty.y,plane,width,height,1,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());}
            glPixelStorei(GL_UNPACK_ALIGNMENT,alignment);glPixelStorei(0x0CF2,row);gl::BindBuffer(0x88EC,pbo);uploaded=data;
        }
        gl::BindSampler(43,0);shader.setInt("terrainSurfaceWeights",43);shader.setBool("terrainSurfaceBatch",false);gl::ActiveTexture(active);
    }
};
}
