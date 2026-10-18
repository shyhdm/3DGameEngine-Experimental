#pragma once

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include <GL/gl.h>
#ifndef GLFW_INCLUDE_NONE
#define GLFW_INCLUDE_NONE
#endif
#include <GLFW/glfw3.h>
#include <cstddef>
#include <stdexcept>
#include <string>
#include "Diagnostics/DrawCalls.h"

// Small OpenGL 3.3 loader: all entry points are resolved from the current GLFW context.
namespace engine::gl {
inline constexpr GLenum ArrayBuffer = 0x8892, ElementArrayBuffer = 0x8893;
inline constexpr GLenum StaticDraw = 0x88E4, VertexArrayBinding = 0x85B5;
inline constexpr GLenum ArrayBufferBinding = 0x8894;
inline constexpr GLenum VertexShader = 0x8B31, FragmentShader = 0x8B30;
inline constexpr GLenum CompileStatus = 0x8B81, LinkStatus = 0x8B82, InfoLogLength = 0x8B84;
inline constexpr GLenum CurrentProgram = 0x8B8D, Texture0 = 0x84C0;
inline constexpr GLenum ActiveUniforms = 0x8B86, ActiveUniformMaxLength = 0x8B87, Sampler2D = 0x8B5E;
inline constexpr GLenum MaxTextureUnits = 0x8B4D, Rgba8 = 0x8058, Srgb8Alpha8 = 0x8C43;
inline constexpr GLenum ClampToEdge = 0x812F, Framebuffer = 0x8D40;
inline constexpr GLenum FramebufferBinding = 0x8CA6, DepthAttachment = 0x8D00;
inline constexpr GLenum FramebufferComplete = 0x8CD5, DepthComponent24 = 0x81A6;

#ifndef APIENTRY
#define APIENTRY
#endif
#define ENGINE_GL_FUNCTION(returnType, name, ...) \
    using name##Function = returnType (APIENTRY *)(__VA_ARGS__); \
    inline name##Function name = nullptr
ENGINE_GL_FUNCTION(void, GenVertexArrays, GLsizei, GLuint*);
ENGINE_GL_FUNCTION(void, DeleteVertexArrays, GLsizei, const GLuint*);
ENGINE_GL_FUNCTION(void, BindVertexArray, GLuint);
ENGINE_GL_FUNCTION(void, GenBuffers, GLsizei, GLuint*);
ENGINE_GL_FUNCTION(void, DeleteBuffers, GLsizei, const GLuint*);
ENGINE_GL_FUNCTION(void, BindBuffer, GLenum, GLuint);
ENGINE_GL_FUNCTION(void, BufferSubData, GLenum, std::ptrdiff_t, std::ptrdiff_t, const void*);
ENGINE_GL_FUNCTION(void, BufferData, GLenum, std::ptrdiff_t, const void*, GLenum);
ENGINE_GL_FUNCTION(void, CopyTexSubImage3D, GLenum, GLint, GLint, GLint, GLint, GLint, GLint, GLsizei, GLsizei);
ENGINE_GL_FUNCTION(void, TexImage3D, GLenum, GLint, GLint, GLsizei, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*);
ENGINE_GL_FUNCTION(void, TexSubImage3D, GLenum, GLint, GLint, GLint, GLint, GLsizei, GLsizei, GLsizei, GLenum, GLenum, const void*);
ENGINE_GL_FUNCTION(void, FramebufferTextureLayer, GLenum, GLenum, GLuint, GLint, GLint);
ENGINE_GL_FUNCTION(void, DrawBuffers, GLsizei, const GLenum*);
ENGINE_GL_FUNCTION(void, EnableVertexAttribArray, GLuint);
ENGINE_GL_FUNCTION(void, VertexAttribPointer, GLuint, GLint, GLenum, GLboolean, GLsizei, const void*);
ENGINE_GL_FUNCTION(void, VertexAttribDivisor, GLuint, GLuint);
ENGINE_GL_FUNCTION(void, DrawArraysInstanced, GLenum, GLint, GLsizei, GLsizei);
ENGINE_GL_FUNCTION(void, DrawElementsInstanced, GLenum, GLsizei, GLenum, const void*, GLsizei);
ENGINE_GL_FUNCTION(GLuint, CreateShader, GLenum);
ENGINE_GL_FUNCTION(void, ShaderSource, GLuint, GLsizei, const char* const*, const GLint*);
ENGINE_GL_FUNCTION(void, CompileShader, GLuint);
ENGINE_GL_FUNCTION(void, GetShaderiv, GLuint, GLenum, GLint*);
ENGINE_GL_FUNCTION(void, GetShaderInfoLog, GLuint, GLsizei, GLsizei*, char*);
ENGINE_GL_FUNCTION(void, DeleteShader, GLuint);
ENGINE_GL_FUNCTION(GLuint, CreateProgram, void);
ENGINE_GL_FUNCTION(void, AttachShader, GLuint, GLuint);
ENGINE_GL_FUNCTION(void, LinkProgram, GLuint);
ENGINE_GL_FUNCTION(void, GetProgramiv, GLuint, GLenum, GLint*);
ENGINE_GL_FUNCTION(void, GetProgramInfoLog, GLuint, GLsizei, GLsizei*, char*);
ENGINE_GL_FUNCTION(void, GetActiveUniform, GLuint, GLuint, GLsizei, GLsizei*, GLint*, GLenum*, char*);
ENGINE_GL_FUNCTION(void, DetachShader, GLuint, GLuint);
ENGINE_GL_FUNCTION(void, DeleteProgram, GLuint);
ENGINE_GL_FUNCTION(void, UseProgram, GLuint);
ENGINE_GL_FUNCTION(GLint, GetUniformLocation, GLuint, const char*);
ENGINE_GL_FUNCTION(void, Uniform1i, GLint, GLint);
ENGINE_GL_FUNCTION(void, Uniform1f, GLint, GLfloat);
ENGINE_GL_FUNCTION(void, Uniform2fv, GLint, GLsizei, const GLfloat*);
ENGINE_GL_FUNCTION(void, Uniform3fv, GLint, GLsizei, const GLfloat*);
ENGINE_GL_FUNCTION(void, Uniform4fv, GLint, GLsizei, const GLfloat*);
ENGINE_GL_FUNCTION(void, UniformMatrix4fv, GLint, GLsizei, GLboolean, const GLfloat*);
ENGINE_GL_FUNCTION(void, ActiveTexture, GLenum);
ENGINE_GL_FUNCTION(void, GenerateMipmap, GLenum);
ENGINE_GL_FUNCTION(void, TexBuffer, GLenum, GLenum, GLuint);
ENGINE_GL_FUNCTION(void, BlendFuncSeparate, GLenum, GLenum, GLenum, GLenum);
ENGINE_GL_FUNCTION(void, GenSamplers, GLsizei, GLuint*);
ENGINE_GL_FUNCTION(void, DeleteSamplers, GLsizei, const GLuint*);
ENGINE_GL_FUNCTION(void, BindSampler, GLuint, GLuint);
ENGINE_GL_FUNCTION(void, SamplerParameteri, GLuint, GLenum, GLint);
ENGINE_GL_FUNCTION(void, GenFramebuffers, GLsizei, GLuint*);
ENGINE_GL_FUNCTION(void, DeleteFramebuffers, GLsizei, const GLuint*);
ENGINE_GL_FUNCTION(void, BindFramebuffer, GLenum, GLuint);
ENGINE_GL_FUNCTION(void, FramebufferTexture2D, GLenum, GLenum, GLenum, GLuint, GLint);
ENGINE_GL_FUNCTION(GLenum, CheckFramebufferStatus, GLenum);
ENGINE_GL_FUNCTION(void, BlitFramebuffer, GLint,GLint,GLint,GLint,GLint,GLint,GLint,GLint,GLbitfield,GLenum);
#undef ENGINE_GL_FUNCTION

inline DrawArraysInstancedFunction realDrawArraysInstanced=nullptr;
inline DrawElementsInstancedFunction realDrawElementsInstanced=nullptr;
inline void APIENTRY trackedArraysInstanced(GLenum mode,GLint first,GLsizei count,GLsizei instances) {
    realDrawArraysInstanced(mode,first,count,instances);
    DrawCalls::record("glDrawArraysInstanced",mode,static_cast<std::uint64_t>(std::max(0,count)),static_cast<std::uint64_t>(std::max(0,instances)));
}
inline void APIENTRY trackedElementsInstanced(GLenum mode,GLsizei count,GLenum type,const void* indices,GLsizei instances) {
    realDrawElementsInstanced(mode,count,type,indices,instances);
    DrawCalls::record("glDrawElementsInstanced",mode,static_cast<std::uint64_t>(std::max(0,count)),static_cast<std::uint64_t>(std::max(0,instances)));
}
inline void trackedArrays(GLenum mode,GLint first,GLsizei count,std::source_location origin=std::source_location::current()) {
    glDrawArrays(mode,first,count);DrawCalls::record("glDrawArrays",mode,static_cast<std::uint64_t>(std::max(0,count)),1,true,origin);
}
inline void trackedElements(GLenum mode,GLsizei count,GLenum type,const void* indices,std::source_location origin=std::source_location::current()) {
    glDrawElements(mode,count,type,indices);DrawCalls::record("glDrawElements",mode,static_cast<std::uint64_t>(std::max(0,count)),1,true,origin);
}
inline void requireContext() {
    if (!glfwGetCurrentContext() || !CreateShader)
        throw std::runtime_error("A current engine OpenGL context is required.");
}

inline void initialize() {
    if (!glfwGetCurrentContext()) throw std::runtime_error("No current GLFW context.");
#define ENGINE_LOAD(name) \
    name = reinterpret_cast<name##Function>(glfwGetProcAddress("gl" #name)); \
    if (!name) throw std::runtime_error("OpenGL entry point unavailable: gl" #name)
    ENGINE_LOAD(GenVertexArrays); ENGINE_LOAD(DeleteVertexArrays); ENGINE_LOAD(BindVertexArray);
    ENGINE_LOAD(GenBuffers); ENGINE_LOAD(DeleteBuffers); ENGINE_LOAD(BindBuffer); ENGINE_LOAD(BufferData); ENGINE_LOAD(BufferSubData);
    ENGINE_LOAD(EnableVertexAttribArray); ENGINE_LOAD(VertexAttribPointer);
    ENGINE_LOAD(VertexAttribDivisor); ENGINE_LOAD(DrawArraysInstanced); ENGINE_LOAD(DrawElementsInstanced);
    ENGINE_LOAD(CreateShader); ENGINE_LOAD(ShaderSource); ENGINE_LOAD(CompileShader);
    ENGINE_LOAD(GetShaderiv); ENGINE_LOAD(GetShaderInfoLog); ENGINE_LOAD(DeleteShader);
    ENGINE_LOAD(CreateProgram); ENGINE_LOAD(AttachShader); ENGINE_LOAD(LinkProgram);
    ENGINE_LOAD(GetProgramiv); ENGINE_LOAD(GetProgramInfoLog); ENGINE_LOAD(DeleteProgram);
    ENGINE_LOAD(GetActiveUniform); ENGINE_LOAD(DetachShader);
    ENGINE_LOAD(UseProgram); ENGINE_LOAD(GetUniformLocation); ENGINE_LOAD(Uniform1i);
    ENGINE_LOAD(Uniform1f); ENGINE_LOAD(Uniform2fv); ENGINE_LOAD(Uniform3fv); ENGINE_LOAD(Uniform4fv);
    ENGINE_LOAD(UniformMatrix4fv); ENGINE_LOAD(ActiveTexture); ENGINE_LOAD(GenerateMipmap);ENGINE_LOAD(TexBuffer);
    ENGINE_LOAD(BlendFuncSeparate);ENGINE_LOAD(GenSamplers);ENGINE_LOAD(DeleteSamplers);ENGINE_LOAD(BindSampler);ENGINE_LOAD(SamplerParameteri);
    ENGINE_LOAD(GenFramebuffers); ENGINE_LOAD(DeleteFramebuffers); ENGINE_LOAD(BindFramebuffer);
    ENGINE_LOAD(CopyTexSubImage3D); ENGINE_LOAD(TexImage3D); ENGINE_LOAD(TexSubImage3D); ENGINE_LOAD(FramebufferTextureLayer); ENGINE_LOAD(DrawBuffers);
    ENGINE_LOAD(FramebufferTexture2D); ENGINE_LOAD(CheckFramebufferStatus); ENGINE_LOAD(BlitFramebuffer);
#undef ENGINE_LOAD
    realDrawArraysInstanced=DrawArraysInstanced;DrawArraysInstanced=trackedArraysInstanced;
    realDrawElementsInstanced=DrawElementsInstanced;DrawElementsInstanced=trackedElementsInstanced;
}
} // namespace engine::gl
// Track actual submissions, including direct draws in application callbacks.
#define glDrawArrays(...) ::engine::gl::trackedArrays(__VA_ARGS__)
#define glDrawElements(...) ::engine::gl::trackedElements(__VA_ARGS__)
