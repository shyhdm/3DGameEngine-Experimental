#define WinMain EngineHostTestUnusedEntry
#include "Core/EngineHost.cpp"
#undef WinMain
#include <thread>
#include <iostream>
void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
int main(int argc,char** argv)try{
 wchar_t path[32768];GetModuleFileNameW(nullptr,path,32768);const fs::path self=path;
 if(self.filename()==L"3DGameEngine.exe"){std::ofstream(self.parent_path()/"restarted.txt")<<"unexpected automatic relaunch";return 0;}
 if(argc==3&&std::string(argv[1])=="--child"){
  Host host;host.binary=fs::path(argv[2]);host.build=host.binary;host.root=host.binary;host.installUpdatedHostAfterExit();
  std::ofstream(host.binary/"ready.txt")<<GetCurrentProcessId();
  const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(15);
  while(!fs::exists(host.binary/"allow-exit.txt")&&std::chrono::steady_clock::now()<deadline)std::this_thread::sleep_for(std::chrono::milliseconds(50));
  require(fs::exists(host.binary/"allow-exit.txt"),"Parent never allowed normal exit");return 0;
 }
 const auto fixture=fs::path(ENGINE_BUILD_DIR)/("host update's test "+std::to_string(GetCurrentProcessId()));fs::create_directories(fixture/"host-update");
 fs::copy_file(self,fixture/"host-update/3DGameEngine.exe",fs::copy_options::overwrite_existing);std::ofstream(fixture/"3DGameEngine.exe")<<"old launcher";
 {
  Host host;host.root=ENGINE_SOURCE_DIR;host.binary=fixture;host.build=fixture;
  WNDCLASSW wc{};wc.hInstance=GetModuleHandleW(nullptr);wc.lpfnWndProc=windowProc;wc.lpszClassName=L"EngineKeepWindowRegression";RegisterClassW(&wc);
  host.window=CreateWindowW(wc.lpszClassName,L"Keep window regression",WS_OVERLAPPEDWINDOW,0,0,320,240,nullptr,nullptr,wc.hInstance,nullptr);
  require(host.window!=nullptr,"Cannot create hidden regression window");SetWindowLongPtrW(host.window,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(&host));
  const auto originalWindow=host.window;const auto originalProcess=GetCurrentProcessId();
  const auto stamp=fs::file_time_type::clock::now();
  host.changedFiles({{host.root/"CMakeLists.txt",stamp},{host.root/"cmake/BuildTests.cmake",stamp}});
  require(host.engineDirty&&!host.hostDirty,"Build configuration incorrectly requests launcher replacement");
  host.buildingHost=true;host.buildingEngine=true;host.runtimeRunning=true;host.completeBuild(0);
  require(host.hostUpdatePending&&!host.quit&&!host.reload,"Launcher update closed/reloaded the current session");
  fs::copy_file(fs::path(ENGINE_BUILD_DIR)/"bin/EditorCode.dll",fixture/"EditorCode.dll",fs::copy_options::overwrite_existing);
  host.buildingHost=false;host.completeBuild(0);
  require(host.reload&&!host.quit,"Runtime change did not use in-process reload");host.reload=false;
  host.buildingEngine=false;host.completeBuild(0);require(!host.reload&&!host.quit,"Editor-only swap reloaded the engine");
  host.markChanged(host.root/"src/Core/EngineHostBridge.h");host.buildingHost=true;host.completeBuild(0);
  host.buildingHost=false;host.buildingEngine=true;host.completeBuild(0);
  require(host.hostAbiPending&&!host.quit&&!host.reload,"Incompatible host ABI was applied live");
  host.completeBuild(123);require(!host.error.empty()&&!host.quit&&!host.reload,"Failed build closed the window");
  DWORD owner=0;GetWindowThreadProcessId(originalWindow,&owner);
  require(IsWindow(originalWindow)&&host.window==originalWindow&&owner==originalProcess,"Compile completion replaced the persistent window/process");
  DestroyWindow(host.window);host.window=nullptr;
 }
 std::wstring command=L"\""+self.wstring()+L"\" --child \""+fixture.wstring()+L"\"";
 STARTUPINFOW si{sizeof(si)};PROCESS_INFORMATION pi{};
 require(CreateProcessW(nullptr,command.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&si,&pi),"Cannot start update test child");CloseHandle(pi.hThread);
 auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(10);
 while(!fs::exists(fixture/"ready.txt")&&std::chrono::steady_clock::now()<deadline)std::this_thread::sleep_for(std::chrono::milliseconds(50));
 require(fs::exists(fixture/"ready.txt"),"Deferred installer did not start");
 require(WaitForSingleObject(pi.hProcess,0)==WAIT_TIMEOUT&&fs::file_size(fixture/"3DGameEngine.exe")==12,"Installer replaced the launcher before user exit");
 std::ofstream(fixture/"allow-exit.txt")<<"normal user exit";
 require(WaitForSingleObject(pi.hProcess,10000)==WAIT_OBJECT_0,"Update child did not exit");DWORD code=1;GetExitCodeProcess(pi.hProcess,&code);CloseHandle(pi.hProcess);require(code==0,"Update child failed");
 deadline=std::chrono::steady_clock::now()+std::chrono::seconds(30);
 while(fs::file_size(fixture/"3DGameEngine.exe")!=fs::file_size(self)&&std::chrono::steady_clock::now()<deadline)std::this_thread::sleep_for(std::chrono::milliseconds(100));
 require(fs::file_size(fixture/"3DGameEngine.exe")==fs::file_size(self),"Staged launcher not installed after normal exit");
 const auto script=fixture/"hot-reload-install-host.ps1";std::ifstream stream(script);std::string text((std::istreambuf_iterator<char>(stream)),{});
 require(text.find("Start-Process")==std::string::npos,"Installer still contains an automatic relaunch command");
 std::this_thread::sleep_for(std::chrono::seconds(1));require(!fs::exists(fixture/"restarted.txt"),"Installer unexpectedly started a new window");
 std::cout<<"PASS stable HWND/PID, runtime and editor hot reload, build-config routing, ABI deferral, failure retention, install only after normal exit and no automatic relaunch\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
