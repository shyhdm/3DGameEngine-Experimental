"""Exercise production scene registry and file watchers with CPU scene/GL adapters."""
from pathlib import Path
import argparse,subprocess
ROOT=Path(__file__).resolve().parents[2]
def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--output',type=Path,required=True);a=p.parse_args();out=a.output.resolve()
 if out.is_relative_to(ROOT):raise ValueError('Use an output directory outside the project')
 stub=out/'stubs';(stub/'Scene').mkdir(parents=True,exist_ok=True);(stub/'Rendering').mkdir(parents=True,exist_ok=True)
 (stub/'Scene/Scene.h').write_text('''#pragma once
#include <memory>
#include <filesystem>
namespace engine {
struct SceneRenderResources{};
struct Scene {
 int state=0;int* enters=nullptr;int* exits=nullptr;std::filesystem::path path;
 virtual ~Scene()=default;
 void setRenderResources(const std::shared_ptr<SceneRenderResources>&){}
 void releaseRenderSceneResources(){}
 void onEnter(){if(enters)++*enters;}
 void onExit(){if(exits)++*exits;}
 void updateAnimations(float){} void update(float){} void render(float,int,int){}
 void relocateScript(const std::filesystem::path& value){path=value;}
};}
''',encoding='utf-8')
 (stub/'Rendering/OpenGL.h').write_text('''#pragma once
#define APIENTRY __stdcall
using GLuint=unsigned;using GLint=int;using GLsizei=int;using GLenum=unsigned;
inline void* glfwGetProcAddress(const char*){return nullptr;}
inline void glFinish(){}
namespace engine::gl {inline void UseProgram(unsigned){}}
''',encoding='utf-8')
 exe=out/'scene-catalog-live.exe'
 try:
  subprocess.run(['cl','/nologo','/TP','/std:c++20','/EHsc','/utf-8','/MT','/O2','/I'+str(stub),'/I'+str(ROOT/'src'),str(ROOT/'AI Builder/Tests/SceneCatalogLiveTest.h'),'/Fo'+str(out/'live.obj'),'/Fe'+str(exe)],check=True)
  subprocess.run([str(exe),str(out/'files')],check=True)
 finally:exe.unlink(missing_ok=True)
if __name__=='__main__':main()
