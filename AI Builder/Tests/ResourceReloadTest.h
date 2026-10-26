#include "Core/Window.h"
#include "Rendering/Shader.h"
#include "Rendering/Texture.h"
#include <thread>
#include <iostream>
void check(bool v,const char* message){if(!v)throw std::runtime_error(message);}
void poll(){for(int i=0;i<5;++i){engine::LiveFiles::poll();std::this_thread::sleep_for(std::chrono::milliseconds(260));}}
int main(int argc,char** argv)try{
 namespace fs=std::filesystem;fs::create_directories(argv[1]);fs::current_path(argv[1]);engine::WindowConfig c;c.visible=false;engine::Window window(c);
 if(argc>2){engine::Shader probes(fs::absolute(argv[2]),{"ProbeDebug"});probes.usePass("ProbeDebug");check(probes.id()!=0,"probe debug program missing");std::cout<<"PASS probe debug vertex/fragment compilation and linking"<<std::endl;}
 auto file=fs::absolute("reload-test.glsl");const std::string source="#ifdef VERTEX_SHADER\nvoid main(){gl_Position=vec4(0,0,0,1);}\n#else\nout vec4 color;void main(){color=vec4(1);}\n#endif\n";
 std::ofstream(file)<<source;engine::Shader shader(file);const auto original=shader.id();std::ofstream(file)<<source<<"\n// saved";poll();check(shader.id()!=original,"shader did not reload");auto good=shader.id();std::ofstream(file)<<"invalid source";poll();check(shader.id()==good&&!engine::LiveFiles::error().empty(),"bad shader replaced good program");std::ofstream(file)<<source;poll();check(engine::LiveFiles::error().empty()&&shader.id()!=good,"corrected shader did not recover");
 engine::Shader moved(std::move(shader));good=moved.id();std::ofstream(file)<<source<<"\n// moved";poll();check(moved.id()!=good,"moved shader watcher is stale");
 fs::remove(file);poll();check(!engine::LiveFiles::error().empty(),"deletion not reported");std::ofstream(file)<<source;poll();check(engine::LiveFiles::error().empty(),"recreated file did not recover");
 std::cout<<"PASS shader reload, failed-save rollback, move, delete and recreate"<<std::endl;
 const auto textureFile=fs::absolute("reload-texture.bmp");
 const auto bmp=[&](unsigned char red){std::vector<unsigned char> bytes(58,0);bytes[0]='B';bytes[1]='M';bytes[2]=58;bytes[10]=54;bytes[14]=40;bytes[18]=1;bytes[22]=1;bytes[26]=1;bytes[28]=24;bytes[34]=4;bytes[56]=red;std::ofstream out(textureFile,std::ios::binary);out.write(reinterpret_cast<const char*>(bytes.data()),bytes.size());};
 bmp(128);engine::Texture texture(textureFile);auto tex=texture.id();bmp(255);poll();check(texture.id()!=tex,"texture did not reload");tex=texture.id();std::ofstream(textureFile)<<"bad image";poll();check(texture.id()==tex&&!engine::LiveFiles::error().empty(),"bad texture replaced good image");bmp(64);poll();check(texture.id()!=tex&&engine::LiveFiles::error().empty(),"texture did not recover");
 std::cout<<"PASS texture reload and invalid-image recovery"<<std::endl;
 fs::remove(file);fs::remove(textureFile);return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
