#pragma once
#include "Rendering/OpenGL.h"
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
    void loadEncoded(std::span<const std::uint8_t> encoded) {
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
        GLint limit=0;glGetIntegerv(GL_MAX_TEXTURE_SIZE,&limit);const auto count=std::uint64_t(width)*height*4;
        if(!width||!height||width>static_cast<UINT>(limit)||height>static_cast<UINT>(limit)||count>256*1024*1024)throw std::runtime_error("Embedded image exceeds limits.");
        std::vector<std::uint8_t> pixels(static_cast<std::size_t>(count));check(converter->CopyPixels(nullptr,width*4,static_cast<UINT>(count),pixels.data()));
        TextureOptions options;options.flipVertically=false;upload(width,height,pixels,options);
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
        GLint maxSize=0; gl::requireContext(); glGetIntegerv(GL_MAX_TEXTURE_SIZE,&maxSize);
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
        upload(static_cast<int>(width),static_cast<int>(height),pixels,options);
        file_=path;options_=options;watchFile();
#else
        (void)path; (void)options;
        throw std::runtime_error("Texture file decoding currently uses Windows WIC. Use upload() on other platforms.");
#endif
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
        glGenTextures(1,&replacement.id_); glBindTexture(GL_TEXTURE_2D,replacement.id_); glPixelStorei(GL_UNPACK_ALIGNMENT,1);
        glTexImage2D(GL_TEXTURE_2D,0,options.srgb?gl::Srgb8Alpha8:gl::Rgba8,width,height,0,GL_RGBA,GL_UNSIGNED_BYTE,rgba.data());
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,options.repeat?GL_REPEAT:gl::ClampToEdge);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,options.repeat?GL_REPEAT:gl::ClampToEdge);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,options.linear?GL_LINEAR:GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,options.generateMipmaps?
            (options.linear?GL_LINEAR_MIPMAP_LINEAR:GL_NEAREST_MIPMAP_NEAREST):(options.linear?GL_LINEAR:GL_NEAREST));
        if (options.generateMipmaps) gl::GenerateMipmap(GL_TEXTURE_2D);
        if (options.linear && options.generateMipmaps) {
        // Preserve detail on oblique surfaces using the hardware footprint filter.
        // Unsupported drivers retain ordinary trilinear mipmap filtering.
        const auto context = glfwGetCurrentContext();
        const int major = glfwGetWindowAttrib(context, GLFW_CONTEXT_VERSION_MAJOR);
        const int minor = glfwGetWindowAttrib(context, GLFW_CONTEXT_VERSION_MINOR);
        if (major > 4 || (major == 4 && minor >= 6) ||
            glfwExtensionSupported("GL_ARB_texture_filter_anisotropic") ||
            glfwExtensionSupported("GL_EXT_texture_filter_anisotropic"))
        {
            constexpr GLenum maxAnisotropy = 0x84FF;
            constexpr GLenum textureAnisotropy = 0x84FE;
            GLfloat maximum = 1.0f;
            glGetFloatv(maxAnisotropy, &maximum);
            glTexParameterf(GL_TEXTURE_2D, textureAnisotropy, std::clamp(maximum, 1.0f, 16.0f));
        }
        }
        glPixelStorei(GL_UNPACK_ALIGNMENT,alignment); glBindTexture(GL_TEXTURE_2D,static_cast<GLuint>(binding));
        swap(replacement);
    }
    void bind(unsigned int unit=0) const {
        gl::requireContext();
        if (!id_) throw std::logic_error("Texture has no image.");
        GLint limit=0; glGetIntegerv(gl::MaxTextureUnits,&limit);
        if (unit>=static_cast<unsigned int>(limit)) throw std::out_of_range("Invalid texture unit.");
        gl::ActiveTexture(gl::Texture0+unit); glBindTexture(GL_TEXTURE_2D,id_);
    }
    [[nodiscard]] GLuint id() const noexcept { return id_; }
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
    GLuint id_=0;
    int width_=0,height_=0;
    void release() noexcept { if (id_) glDeleteTextures(1,&id_); id_=0; width_=height_=0; }
    void swap(Texture& other) noexcept { std::swap(id_,other.id_); std::swap(width_,other.width_); std::swap(height_,other.height_); }
};
} // namespace engine
