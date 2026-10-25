#pragma once
#include "Rendering/OpenGL.h"
#include "Diagnostics/RasterDiagnostics.h"
#include <cstddef>
#include <limits>
#include <span>
#include <utility>

namespace engine {
// General buffer storage for vertices, indices, instances or indirect commands.
// Storage is target-independent. Bind id() to the desired target at the point of use.
// Destroy with the owning context current, before the window. No ownership sharing.
class GpuBuffer final {
public:
    GpuBuffer()=default;
    ~GpuBuffer() { release(); }
    GpuBuffer(const GpuBuffer&)=delete;
    GpuBuffer& operator=(const GpuBuffer&)=delete;
    GpuBuffer(GpuBuffer&& other) noexcept { swap(other); }
    GpuBuffer& operator=(GpuBuffer&& other) noexcept {
        if (this!=&other) { release(); swap(other); }
        return *this;
    }
    [[nodiscard]] GLuint id() const noexcept { return id_; }
    [[nodiscard]] std::size_t sizeBytes() const noexcept { return size_; }
    explicit operator bool() const noexcept { return id_!=0; }

    // Replaces the entire storage. nullptr allocates uninitialized storage.
    void Upload(const void* data,std::size_t bytes,GLenum usage=0x88E8 /* GL_DYNAMIC_DRAW */) {
        checkContext();
        if (bytes>static_cast<std::size_t>(std::numeric_limits<std::ptrdiff_t>::max()))
            throw std::length_error("GPU buffer exceeds addressable size.");
        if (!id_) {
            gl::GenBuffers(1,&id_);
            if (!id_) throw std::runtime_error("Cannot allocate GPU buffer.");
            context_=glfwGetCurrentContext();
        }
        Binding restore;
        gl::BindBuffer(gl::ArrayBuffer,id_);
        RasterDiagnostics::Scope diagnosticBuffer(RasterDiagnostics::BufferUpload);
        gl::BufferData(gl::ArrayBuffer,static_cast<std::ptrdiff_t>(bytes),data,usage);
        size_=bytes;
    }
    void Upload(std::span<const std::byte> data,GLenum usage=0x88E8) {
        Upload(data.data(),data.size_bytes(),usage);
    }
    void Allocate(std::size_t bytes,GLenum usage=0x88E8) { Upload(nullptr,bytes,usage); }

    // Updates existing storage without reallocating it. Offsets/sizes are bytes.
    void Update(std::size_t offset,std::span<const std::byte> data) {
        checkContext();
        if (!id_) throw std::logic_error("Allocate a GPU buffer before updating it.");
        if (offset>size_ || data.size_bytes()>size_-offset)
            throw std::out_of_range("GPU buffer update exceeds allocated storage.");
        if (data.empty()) return;
        if (!subData_) {
            subData_=reinterpret_cast<SubData>(glfwGetProcAddress("glBufferSubData"));
            if (!subData_) throw std::runtime_error("glBufferSubData unavailable.");
        }
        Binding restore;
        gl::BindBuffer(gl::ArrayBuffer,id_);
        RasterDiagnostics::Scope diagnosticBuffer(RasterDiagnostics::BufferUpload);
        subData_(gl::ArrayBuffer,static_cast<std::ptrdiff_t>(offset),
                 static_cast<std::ptrdiff_t>(data.size_bytes()),data.data());
    }
private:
    using SubData=void(APIENTRY*)(GLenum,std::ptrdiff_t,std::ptrdiff_t,const void*);
    GLuint id_=0;
    std::size_t size_=0;
    GLFWwindow* context_=nullptr;
    SubData subData_=nullptr;
    struct Binding {
        GLint previous=0;
        Binding() { glGetIntegerv(gl::ArrayBufferBinding,&previous); }
        ~Binding() { gl::BindBuffer(gl::ArrayBuffer,static_cast<GLuint>(previous)); }
    };
    void checkContext() const {
        gl::requireContext();
        if (context_ && context_!=glfwGetCurrentContext())
            throw std::logic_error("GPU buffer belongs to a different OpenGL context.");
    }
    void release() noexcept {
        if (id_) gl::DeleteBuffers(1,&id_);
        id_=0; size_=0; context_=nullptr; subData_=nullptr;
    }
    void swap(GpuBuffer& other) noexcept {
        std::swap(id_,other.id_); std::swap(size_,other.size_);
        std::swap(context_,other.context_); std::swap(subData_,other.subData_);
    }
};
} // namespace engine
