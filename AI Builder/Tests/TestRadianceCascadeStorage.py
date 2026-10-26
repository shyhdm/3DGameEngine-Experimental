"""Run Vulkan regressions for the actual compact RC physical allocator.

Run from an x64 MSVC developer shell with VULKAN_SDK set.
Checks uniqueness, overflow rejection, SH addressing, reuse and growth demand.
"""
from pathlib import Path
import os,subprocess,shutil
repo=Path(__file__).resolve().parents[2]
out=repo/'out/cascade-storage-tests'
out.mkdir(parents=True,exist_ok=True)
sdk=Path(os.environ['VULKAN_SDK'])
if not shutil.which('cl'):raise SystemExit('Run from an x64 MSVC developer shell.')
s=(repo/'Assets/Shaders/RayTracing/GI/RayRadianceCascades.glsl').read_text(encoding='utf-8')
allocation=s[s.index('bool rcAllocate('):s.index('// Queue header after')]
helpers=s[s.index('int rcPoolMapOffset()'):s.index('// Prepare runs once')]
shader='''#version 460
layout(local_size_x=8,local_size_y=8) in;
layout(std430,binding=0) buffer Results {vec4 results[];};
layout(std430,binding=1) buffer Counters {uint sparseWords[];};
int rcStateOffset(){return 128;}
int rcStatsOffset(){return 256;}
int rcMetaIndex(int probe,int level){return level*64+probe;}
int rcPoolCount(int level){return level==0?4:16;}
'''+helpers+allocation+'''
void main(){
 int lane=int(gl_LocalInvocationIndex);
 for(int level=0;level<2;++level){
  sparseWords[rcPoolMapOffset()+rcMetaIndex(lane,level)]=0xffffffffu;
  if(lane==0)sparseWords[rcPoolCounterOffset()+level]=0u;
 }
 memoryBarrierBuffer();barrier();
 for(int level=0;level<2;++level){
  bool valid=rcAllocate(lane,level);int physical=rcPhysical(lane,level);
  bool again=valid?rcAllocate(lane,level):false;
  results[level*64+lane]=vec4(valid?1:0,physical,again?1:0,valid?rcPhysicalSH(lane,level):-1);
 }
}
'''

(out/'allocation.comp').write_text(shader,encoding='utf-8')
subprocess.run([str(sdk/'Bin/glslangValidator.exe'),'-V','--target-env','vulkan1.2','-o',str(out/'allocation.spv'),str(out/'allocation.comp')],check=True)
subprocess.run([str(sdk/'Bin/spirv-val.exe'),'--target-env','vulkan1.2',str(out/'allocation.spv')],check=True)
subprocess.run(['cl','/nologo','/TP','/std:c++20','/EHsc','/O2','/utf-8','/I'+str(sdk/'Include'),str(repo/'AI Builder/Tests/RadianceCascadeStorageTest.h'),'/Fo'+str(out/'test.obj'),'/Fe'+str(out/'test.exe'),'/link','/LIBPATH:'+str(sdk/'Lib'),'vulkan-1.lib'],check=True)
subprocess.run([str(out/'test.exe'),str(out/'allocation.spv')],check=True)
