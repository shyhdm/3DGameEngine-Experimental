param([switch]$OriginalOnly,[switch]$FullResolution)
$ErrorActionPreference='Stop'
$repo=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$scratch=Join-Path $repo $(if($OriginalOnly){'out/texture-original'}elseif($FullResolution){'out/texture-ab-full'}else{'out/texture-ab'})
New-Item -ItemType Directory -Force -Path "$scratch\Rendering\RayTracing","$scratch\Rendering","$scratch\Scene" | Out-Null
$utf8=[Text.UTF8Encoding]::new($false)
foreach($name in @('RayPipelineCache.h','RayShaderCompileHints.h','RayTextureImage.h','RaySampledTextureSupport.inl')){Copy-Item -LiteralPath "$repo\src\Rendering\RayTracing\$name" -Destination "$scratch\Rendering\RayTracing\$name"}
$hardware=[IO.File]::ReadAllText("$repo\src\Rendering\RayTracing\HardwareRayTracing.h")
if($OriginalOnly){$hardware=[regex]::Replace($hardware,'sampledTexturesSupported_=indexing\.shaderSampledImageArrayNonUniformIndexing[^;]+;', 'sampledTexturesSupported_=false;')}
$hardware=$hardware.Replace('    const std::string& DeviceName() const', '    std::vector<double> benchTimings()const{std::vector<double> result;for(const auto& window:timingWindows_)result.push_back(window.samples.empty()?-1:window.samples.back());return result;}'+"`r`n"+'    const std::string& DeviceName() const')
[IO.File]::WriteAllText("$scratch\Rendering\RayTracing\HardwareRayTracing.h",$hardware,$utf8)
$ray=[IO.File]::ReadAllText("$repo\src\Rendering\RayTracing\RayReflections.h")
$ray=$ray.Replace('    std::vector<double> debugCpuSamples()const', '    std::vector<double> benchTimings()const{return hardware_?hardware_->benchTimings():std::vector<double>{};}'+"`r`n"+'    std::vector<double> debugCpuSamples()const')
$ray=$ray.Replace('        RayTracingDiagnostics::CpuScope cpu{&diagnostics_};','        frameIndex_=42;RayTracingDiagnostics::CpuScope cpu{&diagnostics_};')
[IO.File]::WriteAllText("$scratch\Rendering\RayTracing\RayReflections.h",$ray,$utf8)
$renderer=[IO.File]::ReadAllText("$repo\src\Rendering\SceneRenderer.h")
$renderer=$renderer.Replace('    std::uint64_t triangleCount()const', '    std::vector<double> benchTimings()const{return reflections_?reflections_->benchTimings():std::vector<double>{};}'+"`r`n"+'    std::uint64_t triangleCount()const')
[IO.File]::WriteAllText("$scratch\Rendering\SceneRenderer.h",$renderer,$utf8)
$scene=[IO.File]::ReadAllText("$repo\src\Scene\StandardScene.h")
$scene=$scene.Replace('    std::uint64_t triangleCount()const', '    std::vector<double> benchTimings()const{return renderer_.benchTimings();}'+"`r`n"+'    std::uint64_t triangleCount()const')
[IO.File]::WriteAllText("$scratch\Scene\StandardScene.h",$scene,$utf8)
$materials=[IO.File]::ReadAllText("$repo\src\Rendering\MaterialLibrary.h")
$materials=$materials.Replace('std::chrono::duration<float>(std::chrono::steady_clock::now()-animationStart_).count()', '0.f')
[IO.File]::WriteAllText("$scratch\Rendering\MaterialLibrary.h",$materials,$utf8)
$cpp=@'
#include "Core/Window.h"
#include "Scene/StandardScene.h"
#include "Imgui/ImGuiSystem.h"
#include <fstream>
#include <iostream>
#include <chrono>
#include <thread>
using Clock=std::chrono::steady_clock;
double ms(Clock::duration value){return std::chrono::duration<double,std::milli>(value).count();}
int main(int argc,char** argv)try{
 engine::WindowConfig config;config.width=1440;config.height=900;config.visible=false;config.vsync=false;engine::Window window(config);engine::ImGuiSystem ui(window);
 std::filesystem::path output=argv[1],root=std::filesystem::path(argv[2])/"Assets";std::ofstream csv(output/"frames.csv");csv<<"block,mode,resolution,frame,frame_wall_ms,render_cpu_wall_ms,ray_gpu_ms,reflection_gpu_ms,gi_gpu_ms,transmission_gpu_ms,triangles\n";
 std::cout<<"GPU "<<glGetString(GL_RENDERER)<<"; benchmark display 1440x900, trace 360x225, 1 sample, 1 bounce, frozen animations/seeds, reuse/denoise disabled"<<std::endl;
 {
 engine::StandardScene scene(engine::ShaderAssets::lighting(root/"Shaders"),root/"Scripts/Scene/Examples.lua",true);scene.onEnter();scene.setDebugOptions(false,true);scene.light()->angularDiameter=0;
 engine::RenderSettings settings;settings.rayTracing=true;settings.rayParameters.hardware=true;settings.rayParameters.resolution=.25f;settings.rayParameters.samples=1;settings.rayParameters.bounces=1;settings.rayParameters.reuse=false;settings.rayParameters.denoise=false;settings.rayParameters.worldProbes=false;settings.volumetricFog.enabled=false;settings.bloom.enabled=false;settings.lensFlare.enabled=false;
 engine::DrawCalls calls;std::vector<uint8_t> reference;uint64_t expectedTriangles=0;
 #if defined(BENCH_ORIGINAL_ONLY)
 const int blocks=1;
 #else
 const int blocks=5;
 #endif
 for(int block=0;block<blocks;++block){
  const bool direct=block==1||block==2||block==4;const int resolution=block==4?1024:256;
  settings.rayParameters.directTextureSampling=direct;settings.rayParameters.textureResolution=resolution;scene.setRenderSettings(settings);scene.setRayTracingDiagnostics(true);
  int ready=0;const auto blockStart=Clock::now();std::cout<<"Preparing "<<(direct?"direct":"packed")<<" "<<resolution<<" px, block "<<block<<std::endl;
  for(int attempt=0;ready<42;++attempt){
   if(ms(Clock::now()-blockStart)>240000)throw std::runtime_error("Ray pipeline preparation timed out");
   glfwPollEvents();ui.beginFrame();calls.beginFrame();scene.updateAnimations(0);scene.update(0);glViewport(0,0,1440,900);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
   const auto start=Clock::now();scene.render(0,1440,900);const double cpu=ms(Clock::now()-start);glFinish();const double wall=ms(Clock::now()-start);
   auto timings=scene.benchTimings();const bool active=scene.rayTracingHardwareActive()&&scene.rayTracingStatus().empty();
   if(!active){if(attempt%300==0)std::cout<<scene.rayTracingStatus()<<std::endl;if(!scene.rayTracingStatus().empty()&&scene.rayTracingStatus().find("准备")==std::string::npos&&attempt>5)throw std::runtime_error(scene.rayTracingStatus());}
   else {
    if(ready==0)std::cout<<"First active frame after "<<ms(Clock::now()-blockStart)<<" ms; "<<scene.triangleCount()<<" triangles"<<std::endl;
    if(expectedTriangles==0)expectedTriangles=scene.triangleCount();if(scene.triangleCount()!=expectedTriangles)throw std::runtime_error("Scene geometry changed during A/B test");
    if(ready>=12){if(timings.size()!=13||timings[0]<0)throw std::runtime_error("Missing Vulkan timings");csv<<block<<','<<(direct?"direct":"packed")<<','<<resolution<<','<<ready<<','<<wall<<','<<cpu<<','<<timings[0]<<','<<timings[3]<<','<<timings[4]<<','<<timings[7]<<','<<scene.triangleCount()<<'\n';}
    if(ready==41){
     std::vector<uint8_t> pixels(1440*900*4);glReadPixels(0,0,1440,900,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());std::ofstream image(output/("block-"+std::to_string(block)+".rgba"),std::ios::binary);image.write(reinterpret_cast<const char*>(pixels.data()),pixels.size());
     if(block==0)reference=pixels;
     if(direct&&resolution==256){double absError=0,squared=0;int maximum=0;std::size_t differing=0;for(std::size_t i=0;i<pixels.size();++i)if(i%4!=3){int error=std::abs(int(pixels[i])-int(reference[i]));absError+=error;squared+=error*error;maximum=std::max(maximum,error);differing+=error>4;}double n=1440.*900*3;std::ofstream quality(output/("quality-"+std::to_string(block)+".txt"));quality<<"Mean absolute error (8-bit): "<<absError/n<<"\nPSNR dB: "<<(squared?10*std::log10(255.*255*n/squared):100)<<"\nMax channel error: "<<maximum<<"\nChannels differing by >4: "<<double(differing)/n*100<<"%\n";std::cout<<"Image comparison MAE "<<absError/n<<" / 255"<<std::endl;}
     std::ofstream diagnostics(output/("diagnostics-"+std::to_string(block)+".txt"));diagnostics<<scene.rayTracingDebugText();
    }
    ++ready;
   }
   calls.endFrame();ui.render();window.swapBuffers();
  }
  csv.flush();std::cout<<"Completed block "<<block<<std::endl;
 }
 scene.onExit();glFinish();
 }
 return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
'@
[IO.File]::WriteAllText("$scratch\bench.cpp",$cpp,$utf8)
if($FullResolution){$cpp=$cpp.Replace('trace 360x225','trace 1440x900').Replace('settings.rayParameters.resolution=.25f','settings.rayParameters.resolution=1.f');[IO.File]::WriteAllText("$scratch\bench.cpp",$cpp,$utf8)}
$ninja=Get-Content "$repo\out\build\windows-release\build.ninja"
$includes=($ninja|Where-Object {$_ -match '^  INCLUDES ='}|Select-Object -Last 1) -replace '^  INCLUDES = ',''
$libraries=($ninja|Where-Object {$_ -match '^  LINK_LIBRARIES ='}|Select-Object -Last 1) -replace '^  LINK_LIBRARIES = ',''
$response="/nologo /std:c++20 /EHsc /O2 /Ob2 /DNDEBUG /MT /utf-8 /bigobj /DENGINE_VULKAN_RT=1 /I`"$scratch`" $includes `"$scratch\bench.cpp`" /Fo`"$scratch\bench.obj`" /Fe`"$scratch\bench.exe`" /link /SUBSYSTEM:CONSOLE $libraries CMakeFiles\3DGameEngineDemo.dir\ThirdParty\ImGui\imgui_impl_opengl3.cpp.obj"
if($OriginalOnly){$response='/DBENCH_ORIGINAL_ONLY '+$response}
[IO.File]::WriteAllText("$scratch\compile.rsp",$response,$utf8)
$vswhere=Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
$vsInstall=if($env:VSINSTALLDIR){$env:VSINSTALLDIR}else{& $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath}
$developerShell=Join-Path $vsInstall "Common7\Tools\VsDevCmd.bat"
$batch="@echo off`r`ncall `"$developerShell`" -arch=x64 -host_arch=x64 >nul`r`ncd /d `"$repo\out\build\windows-release`"`r`ncl @`"$scratch\compile.rsp`"`r`n"
[IO.File]::WriteAllText("$scratch\build.cmd",$batch,[Text.Encoding]::ASCII)
& "$scratch\build.cmd"
if($LASTEXITCODE -ne 0){throw 'A/B benchmark compilation failed'}
foreach($dll in Get-ChildItem "$repo\out\build\windows-release\bin" -Filter '*.dll'){Copy-Item -LiteralPath $dll.FullName -Destination $scratch}
& "$scratch\bench.exe" "$scratch" "$repo"
if($LASTEXITCODE -ne 0){throw 'A/B benchmark failed'}
