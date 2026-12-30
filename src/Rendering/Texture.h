#pragma once
#include <atomic>
#include "Rendering/OpenGL.h"
#include "Rendering/TextureFiltering.h"
#include "Core/LiveFiles.h"
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <span>
#include <utility>
#include <vector>
#ifdef _WIN32
#include <wincodec.h>
#include <wrl/client.h>
#endif

namespace engine {
struct TextureOptions {
    bool flipVertically=true;
    bool generateMipmaps=true;
    bool srgb=false;
    bool repeat=true;
    bool linear=true;
};
class Texture final {
public:
    Texture() = default;
    explicit Texture(const std::filesystem::path& path,TextureOptions options={}) { load(path,options); }
    Texture(int width,int height,std::span<const std::uint8_t> rgba,TextureOptions options={}) {
        upload(width,height,rgba,options);
    }
    explicit Texture(std::span<const std::uint8_t> encoded) { loadEncoded(encoded); }
    struct Image {
        int width=0,height=0;
        std::vector<std::uint8_t> pixels;
    };
    static int maxDimension(){
        gl::requireContext();GLint limit=0;glGetIntegerv(GL_MAX_TEXTURE_SIZE,&limit);return limit;
    }
    void loadEncoded(std::span<const std::uint8_t> encoded) {
        auto image=decodeEmbedded(encoded,maxDimension());
        TextureOptions options;options.flipVertically=false;
        upload(image.width,image.height,image.pixels,options);
    }
    // Worker-safe CPU decode. No GL queries or file watches on a worker.
    static Image decodeEmbedded(std::span<const std::uint8_t> encoded,int limit) {
#ifdef _WIN32
        const HRESULT init=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
        struct Com { HRESULT value;~Com(){if(SUCCEEDED(value))CoUninitialize();} } com{init};
        if(FAILED(init)&&init!=RPC_E_CHANGED_MODE)throw std::runtime_error("Cannot initialize image decoder.");
        const auto check=[](HRESULT value){if(FAILED(value))throw std::runtime_error("Cannot decode embedded GLB image.");};
        using Microsoft::WRL::ComPtr;
        ComPtr<IWICImagingFactory> factory;check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(factory.GetAddressOf())));
        ComPtr<IWICStream> stream;check(factory->CreateStream(stream.GetAddressOf()));
        if(encoded.empty()||encoded.size()>std::numeric_limits<DWORD>::max())throw std::runtime_error("Invalid embedded image size.");
        check(stream->InitializeFromMemory(const_cast<BYTE*>(encoded.data()),static_cast<DWORD>(encoded.size())));
        ComPtr<IWICBitmapDecoder> decoder;check(factory->CreateDecoderFromStream(stream.Get(),nullptr,WICDecodeMetadataCacheOnLoad,decoder.GetAddressOf()));
        ComPtr<IWICBitmapFrameDecode> frame;check(decoder->GetFrame(0,frame.GetAddressOf()));
        ComPtr<IWICFormatConverter> converter;check(factory->CreateFormatConverter(converter.GetAddressOf()));
        check(converter->Initialize(frame.Get(),GUID_WICPixelFormat32bppRGBA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom));
        UINT width=0,height=0;check(converter->GetSize(&width,&height));
        const auto count=std::uint64_t(width)*height*4;
        if(!width||!height||width>static_cast<UINT>(limit)||height>static_cast<UINT>(limit)||count>256*1024*1024)throw std::runtime_error("Embedded image exceeds limits.");
        std::vector<std::uint8_t> pixels(static_cast<std::size_t>(count));check(converter->CopyPixels(nullptr,width*4,static_cast<UINT>(count),pixels.data()));
        return {int(width),int(height),std::move(pixels)};
#else
        throw std::runtime_error("Embedded image decoding requires Windows WIC.");
#endif
    }
    ~Texture() { LiveFiles::forget(this);release(); }
    Texture(const Texture&)=delete;
    Texture& operator=(const Texture&)=delete;
    Texture(Texture&& other) { swap(other);file_=std::move(other.file_);options_=other.options_;LiveFiles::forget(&other);watchFile(); }
    Texture& operator=(Texture&& other) { if (this!=&other) { LiveFiles::forget(this);release(); swap(other);file_=std::move(other.file_);options_=other.options_;LiveFiles::forget(&other);watchFile(); } return *this; }
    void load(const std::filesystem::path& path,TextureOptions options={}) {
        auto image=decodeFile(path,options,maxDimension());
        upload(image.width,image.height,image.pixels,options);
        file_=path;options_=options;watchFile();
    }
    static Image decodeFile(const std::filesystem::path& path,TextureOptions options,int maxSize) {
#ifdef _WIN32
        // WIC provides PNG/JPEG/BMP/TIFF/GIF decoding without an extra library.
        struct ComScope {
            HRESULT result=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
            ComScope() {
                if (FAILED(result) && result!=RPC_E_CHANGED_MODE) throw std::runtime_error("COM initialization failed.");
            }
            ~ComScope() { if (SUCCEEDED(result)) CoUninitialize(); }
        } com;
        auto check=[&](HRESULT result) {
            if (FAILED(result)) throw std::runtime_error("Cannot decode texture: " + path.string() + " (HRESULT " + std::to_string(result) + ")");
        };
        using Microsoft::WRL::ComPtr;
        ComPtr<IWICImagingFactory> factory;
        check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(factory.GetAddressOf())));
        ComPtr<IWICBitmapDecoder> decoder;
        check(factory->CreateDecoderFromFilename(path.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnLoad,decoder.GetAddressOf()));
        ComPtr<IWICBitmapFrameDecode> frame; check(decoder->GetFrame(0,frame.GetAddressOf()));
        ComPtr<IWICFormatConverter> converter; check(factory->CreateFormatConverter(converter.GetAddressOf()));
        check(converter->Initialize(frame.Get(),GUID_WICPixelFormat32bppRGBA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom));
        UINT width=0,height=0; check(converter->GetSize(&width,&height));

        const auto byteCount=static_cast<std::uint64_t>(width)*height*4;
        if (!width || !height || width>static_cast<UINT>(maxSize) || height>static_cast<UINT>(maxSize) || byteCount>std::numeric_limits<UINT>::max())
            throw std::length_error("Texture exceeds decoder/GPU limits.");
        std::vector<std::uint8_t> pixels(static_cast<std::size_t>(byteCount));
        check(converter->CopyPixels(nullptr,width*4,static_cast<UINT>(pixels.size()),pixels.data()));
        if (options.flipVertically) {
            const std::size_t stride=static_cast<std::size_t>(width)*4;
            for (UINT y=0;y<height/2;++y)
                std::swap_ranges(pixels.begin()+y*stride,pixels.begin()+(y+1)*stride,pixels.begin()+(height-1-y)*stride);
        }
        return {int(width),int(height),std::move(pixels)};
#else
        (void)path; (void)options;
        throw std::runtime_error("Texture file decoding currently uses Windows WIC. Use upload() on other platforms.");
#endif
    }
    // The streaming owner keeps this texture private until the last row
    // and all mip levels are ready. Never bind partially uploaded textures.
    bool streamRows(const Image& image,int& row,int budget,const std::filesystem::path& file){
        gl::requireContext();
        GLint binding=0,alignment=0,unpack=0,rowLength=0;
        glGetIntegerv(GL_TEXTURE_BINDING_2D,&binding);glGetIntegerv(GL_UNPACK_ALIGNMENT,&alignment);
        glGetIntegerv(0x88EF,&unpack);glGetIntegerv(GL_UNPACK_ROW_LENGTH,&rowLength);
        gl::BindBuffer(0x88EC,0);glPixelStorei(GL_UNPACK_ALIGNMENT,1);glPixelStorei(GL_UNPACK_ROW_LENGTH,0);
        if(!id_){
            width_=image.width;height_=image.height;identity_=++nextIdentity_;
            glGenTextures(1,&id_);glBindTexture(GL_TEXTURE_2D,id_);
            glTexImage2D(GL_TEXTURE_2D,0,gl::Rgba8,width_,height_,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_REPEAT);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_REPEAT);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
        }else glBindTexture(GL_TEXTURE_2D,id_);
        const int stride=width_*4;
        int count=std::min(height_-row,std::max(1,budget/stride));
        glTexSubImage2D(GL_TEXTURE_2D,0,0,row,width_,count,GL_RGBA,GL_UNSIGNED_BYTE,
                        image.pixels.data()+static_cast<size_t>(row)*stride);
        row+=count;
        if(row==height_){
            gl::GenerateMipmap(GL_TEXTURE_2D);
            filterEligible_=true;TextureFiltering::applyBound(GL_TEXTURE_2D,true);
            filterLevel_=TextureFiltering::requested();
        }
        glBindTexture(GL_TEXTURE_2D,binding);glPixelStorei(GL_UNPACK_ALIGNMENT,alignment);
        glPixelStorei(GL_UNPACK_ROW_LENGTH,rowLength);gl::BindBuffer(0x88EC,unpack);
        if(row==height_&&!file.empty()){file_=file;watchFile();}
        return row==height_;
    }
    // Raw pixels are already in OpenGL row order; flipVertically applies only to files.
    void upload(int width,int height,std::span<const std::uint8_t> rgba,TextureOptions options={}) {
        gl::requireContext();
        GLint maxSize=0; glGetIntegerv(GL_MAX_TEXTURE_SIZE,&maxSize);
        if (width<=0 || height<=0 || width>maxSize || height>maxSize) throw std::invalid_argument("Invalid texture dimensions.");
        const auto size=static_cast<std::uint64_t>(width)*static_cast<std::uint64_t>(height)*4;
        if (size!=rgba.size()) throw std::invalid_argument("Texture needs exactly width * height * 4 RGBA bytes.");
        Texture replacement; replacement.width_=width; replacement.height_=height;
        GLint binding=0,alignment=0; glGetIntegerv(GL_TEXTURE_BINDING_2D,&binding); glGetIntegerv(GL_UNPACK_ALIGNMENT,&alignment);
        glGenTextures(1,&replacement.id_); replacement.identity_=++nextIdentity_; glBindTexture(GL_TEXTURE_2D,replacement.id_); glPixelStorei(GL_UNPACK_ALIGNMENT,1);
        glTexImage2D(GL_TEXTURE_2D,0,options.srgb?gl::Srgb8Alpha8:gl::Rgba8,width,height,0,GL_RGBA,GL_UNSIGNED_BYTE,rgba.data());
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,options.repeat?GL_REPEAT:gl::ClampToEdge);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,options.repeat?GL_REPEAT:gl::ClampToEdge);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,options.linear?GL_LINEAR:GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,options.generateMipmaps?
            (options.linear?GL_LINEAR_MIPMAP_LINEAR:GL_NEAREST_MIPMAP_NEAREST):(options.linear?GL_LINEAR:GL_NEAREST));
        if (options.generateMipmaps) gl::GenerateMipmap(GL_TEXTURE_2D);
        replacement.filterEligible_=options.linear&&options.generateMipmaps;
        TextureFiltering::applyBound(GL_TEXTURE_2D,replacement.filterEligible_);
        replacement.filterLevel_=TextureFiltering::requested();
        glPixelStorei(GL_UNPACK_ALIGNMENT,alignment); glBindTexture(GL_TEXTURE_2D,static_cast<GLuint>(binding));
        swap(replacement);
    }
    // Nearest-only data texture for GLSL 3.30 geometry traversal.
    void uploadFloatTable(int width,int height,const float* rgba){
        if(!rgba||width<=0||height<=0||width>maxDimension()||height>maxDimension())
            throw std::invalid_argument("Invalid geometry texture");
        Texture replacement;replacement.width_=width;replacement.height_=height;
        GLint binding=0;glGetIntegerv(GL_TEXTURE_BINDING_2D,&binding);
        glGenTextures(1,&replacement.id_);replacement.identity_=++nextIdentity_;
        glBindTexture(GL_TEXTURE_2D,replacement.id_);
        glTexImage2D(GL_TEXTURE_2D,0,0x8814,width,height,0,GL_RGBA,GL_FLOAT,rgba);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        glBindTexture(GL_TEXTURE_2D,static_cast<GLuint>(binding));swap(replacement);
    }
    void bind(unsigned int unit=0) const {
        gl::requireContext();
        if (!id_) throw std::logic_error("Texture has no image.");
        GLint limit=0; glGetIntegerv(gl::MaxTextureUnits,&limit);
        if (unit>=static_cast<unsigned int>(limit)) throw std::out_of_range("Invalid texture unit.");
        gl::ActiveTexture(gl::Texture0+unit); glBindTexture(GL_TEXTURE_2D,id_);
        if(filterLevel_!=TextureFiltering::requested()){TextureFiltering::applyBound(GL_TEXTURE_2D,filterEligible_);filterLevel_=TextureFiltering::requested();}
    }
    [[nodiscard]] GLuint id() const noexcept { return id_; }
    [[nodiscard]] std::uint64_t identity() const noexcept {return identity_;}
    [[nodiscard]] int width() const noexcept { return width_; }
    [[nodiscard]] int height() const noexcept { return height_; }
    static Texture checkerboard(int size=64) {
        if (size<=0 || size>4096) throw std::invalid_argument("Checkerboard size must be 1..4096.");
        std::vector<std::uint8_t> pixels(static_cast<std::size_t>(size)*size*4);
        for (int y=0;y<size;++y) for (int x=0;x<size;++x) {
            const bool light=((x/8+y/8)%2)==0;
            const auto offset=(static_cast<std::size_t>(y)*size+x)*4;
            pixels[offset]=light?225:60; pixels[offset+1]=light?195:90;
            pixels[offset+2]=light?125:130; pixels[offset+3]=255;
        }
        return Texture(size,size,pixels);
    }
private:
    std::filesystem::path file_;TextureOptions options_;
    void watchFile(){if(!file_.empty())LiveFiles::watch(this,file_,[this]{load(file_,options_);});}
    bool filterEligible_=false;mutable int filterLevel_=-1;
    inline static std::atomic<std::uint64_t> nextIdentity_{0};
    std::uint64_t identity_=0;
    GLuint id_=0;
    int width_=0,height_=0;
    void release() noexcept { if (id_) glDeleteTextures(1,&id_); id_=0; width_=height_=0; }
    void swap(Texture& other) noexcept { std::swap(id_,other.id_);std::swap(identity_,other.identity_); std::swap(width_,other.width_); std::swap(height_,other.height_);std::swap(filterEligible_,other.filterEligible_);std::swap(filterLevel_,other.filterLevel_); }
};
} // namespace engine
