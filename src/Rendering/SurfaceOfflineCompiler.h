#include "Rendering/Shader.h"

namespace engine {
// Compile only. No GLFW window, scene, frame loop, presentation or framebuffer writes.
// Pixel formats are process-local. Bootstrap WGL with a message-only device
// handle: no desktop surface, engine instance or render loop is created.
class SurfaceOfflineCompiler {
    HDC dc_=nullptr;
    HWND window_=nullptr;
    HGLRC gl_=nullptr;
public:
    ~SurfaceOfflineCompiler(){
        wglMakeCurrent(nullptr,nullptr);
        if(gl_)wglDeleteContext(gl_);
        if(dc_)ReleaseDC(window_,dc_);
        if(window_)DestroyWindow(window_);
    }
    int run(const std::wstring& token){
        SurfaceCompileJob job;
        std::string vs,fs;
        HWND owner=nullptr;
        if(!job.read(token,owner,vs,fs))return 1;
        WNDCLASSW type{};type.style=CS_OWNDC;type.lpfnWndProc=DefWindowProcW;
        type.hInstance=GetModuleHandleW(nullptr);type.lpszClassName=L"EngineCompilerDevice";
        if(!RegisterClassW(&type))return 11;
        window_=CreateWindowExW(0,type.lpszClassName,L"",0,0,0,1,1,HWND_MESSAGE,nullptr,type.hInstance,nullptr);
        if(!window_)return 12;
        dc_=GetDC(window_);if(!dc_)return 13;
        PIXELFORMATDESCRIPTOR pixel{};pixel.nSize=sizeof(pixel);pixel.nVersion=1;
        pixel.dwFlags=PFD_SUPPORT_OPENGL|PFD_DRAW_TO_WINDOW|PFD_DOUBLEBUFFER;
        pixel.iPixelType=PFD_TYPE_RGBA;pixel.cColorBits=32;pixel.cDepthBits=24;
        const int index=ChoosePixelFormat(dc_,&pixel);
        if(!index||!SetPixelFormat(dc_,index,&pixel))return 14;
        gl_=wglCreateContext(dc_);if(!gl_||!wglMakeCurrent(dc_,gl_))return 3;
        using Create=HGLRC(WINAPI*)(HDC,HGLRC,const int*);
        auto create=reinterpret_cast<Create>(wglGetProcAddress("wglCreateContextAttribsARB"));
        if(!create)return 4;
        const int attributes[]={0x2091,3,0x2092,3,0x9126,1,0};
        auto core=create(dc_,nullptr,attributes);if(!core)return 5;
        wglMakeCurrent(nullptr,nullptr);wglDeleteContext(gl_);gl_=core;
        if(!wglMakeCurrent(dc_,gl_))return 6;
#define SURFACE_LOAD(fn) gl::fn=reinterpret_cast<gl::fn##Function>(wglGetProcAddress("gl" #fn));if(!gl::fn)return 7
        SURFACE_LOAD(CreateShader);SURFACE_LOAD(ShaderSource);SURFACE_LOAD(CompileShader);
        SURFACE_LOAD(GetShaderiv);SURFACE_LOAD(GetShaderInfoLog);SURFACE_LOAD(DeleteShader);
        SURFACE_LOAD(CreateProgram);SURFACE_LOAD(AttachShader);SURFACE_LOAD(LinkProgram);
        SURFACE_LOAD(GetProgramiv);SURFACE_LOAD(GetProgramInfoLog);SURFACE_LOAD(DeleteProgram);
        SURFACE_LOAD(DetachShader);
#undef SURFACE_LOAD
        SurfaceBinaryCache cache;
        cache.parameter_=reinterpret_cast<SurfaceBinaryCache::Parameter>(wglGetProcAddress("glProgramParameteri"));
        cache.read_=reinterpret_cast<SurfaceBinaryCache::Read>(wglGetProcAddress("glGetProgramBinary"));
        if(!cache.parameter_||!cache.read_)return 8;
        const auto id=Shader::createProgram(vs,fs,"material",cache.parameter_,SurfaceBinaryCache::binaryHint);
        GLenum format=0;const auto bytes=cache.extract(id,format);
        gl::DeleteProgram(id);
        return job.result(format,bytes)?0:9;
    }
};
}
int WINAPI WinMain(HINSTANCE,HINSTANCE,LPSTR token,int){
    try{
        const std::string job(token);
        return engine::SurfaceOfflineCompiler{}.run(std::wstring(job.begin(),job.end()));
    }catch(...){return 10;}
}
