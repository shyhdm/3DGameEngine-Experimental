#define NOMINMAX
#include <windows.h>
#include "EngineHostBridge.h"
#include "EditorCodeModule.h"
#include "ErrorText.h"
#include "ExitConfirmation.h"
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>
#include <chrono>
#include <algorithm>
namespace fs=std::filesystem;
struct Host {
 HWND window=nullptr;HANDLE process=nullptr;bool quit=false,reload=false,dirty=false,runtimeVisible=false;std::string error,currentScene;std::wstring message=L"Loading engine...";
 EditorCodeModule editorCode;bool engineDirty=false,buildingEngine=false,hostDirty=false,buildingHost=false,hostUpdatePending=false,hostAbiPending=false,runtimeRunning=false;
 bool packaged=false;
 fs::path binary,root=ENGINE_SOURCE_DIR,build=ENGINE_BUILD_DIR,log;unsigned generation=0;
 std::map<fs::path,fs::file_time_type> files;std::chrono::steady_clock::time_point next{},changed{};
 ~Host(){if(process){WaitForSingleObject(process,INFINITE);CloseHandle(process);}}
 std::map<fs::path,fs::file_time_type> scan(){std::map<fs::path,fs::file_time_type> out;if(packaged)return out;std::error_code ec;
  for(const auto& folder:{root/"src",root/"cmake",root/"Assets/Shaders",root/"Assets/Scripts/Scene"})if(fs::exists(folder))for(const auto& f:fs::recursive_directory_iterator(folder,fs::directory_options::skip_permission_denied,ec)){
   auto ext=f.path().extension();if(f.is_regular_file()&&(ext==".h"||ext==".cpp"||ext==".inl"||ext==".hpp"||ext==".cmake"||ext==".hlsl"))out[f.path()]=f.last_write_time();
  }out[root/"CMakeLists.txt"]=fs::last_write_time(root/"CMakeLists.txt",ec);return out;
 }
 std::map<fs::path,fs::file_time_type> assetStamps(){std::map<fs::path,fs::file_time_type> out;std::error_code ec;auto assets=root/"Assets";if(!fs::exists(assets))assets=binary/"assets";
  if(fs::exists(assets))for(const auto& f:fs::recursive_directory_iterator(assets,fs::directory_options::skip_permission_denied,ec))if(f.is_regular_file(ec))out[f.path()]=f.last_write_time(ec);return out;
 }
 static std::string quotePs(std::string s){size_t p=0;while((p=s.find('\'',p))!=std::string::npos){s.insert(p,"'");p+=2;}return "'"+s+"'";}
 bool editorFile(const fs::path& path)const {if(path.lexically_normal()==root/"src/Imgui/RenderConfig.h")return true;auto relative=path.lexically_relative(root/"src/EditorCode");return !relative.empty()&&*relative.begin()!=L"..";}
 bool hostFile(const fs::path& path)const {
  const auto p=path.lexically_normal();
  for(const auto* name:{"EngineHost.h","EngineHostBridge.h","EditorCodeApi.h","EditorCodeModule.h","ErrorText.h","ExitConfirmation.h"})if(p==root/"src/Core"/name)return true;
  return false; // Build configuration changes update the runtime, never the outer window.
 }
 void markChanged(const fs::path& path){if(!editorFile(path))engineDirty=true;if(hostFile(path))hostDirty=true;if(path.lexically_normal()==root/"src/Core/EngineHostBridge.h")hostAbiPending=true;}
 void changedFiles(const std::map<fs::path,fs::file_time_type>& current){
  for(const auto& [path,stamp]:current){auto old=files.find(path);if(old==files.end()||old->second!=stamp)markChanged(path);}
  for(const auto& [path,stamp]:files)if(!current.contains(path))markChanged(path);
 }
 void startBuild(){
  buildingEngine=engineDirty;buildingHost=hostDirty;
  fs::path script=build/"hot-reload-build.ps1";log=build/"hot-reload-build.log";std::ofstream out(script);
  out<<"$ErrorActionPreference='Stop'\n$buildLog="<<quotePs(log.string())<<"\ntry {\n";
  out<<"$vswhere=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'\n";
  out<<"$vs=& $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath\n";
  out<<"if(-not $vs){throw 'Visual Studio C++ tools not found'}\n& (Join-Path $vs 'Common7/Tools/Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation *> "<<quotePs(log.string())<<"\n";
  // Windows PowerShell can turn native stderr into a terminating exception under
  // Stop. Let the compiler finish and use its exit code; retain script failures too.
  out<<"$ErrorActionPreference='Continue'\n& "<<quotePs(ENGINE_CMAKE)<<" --build "<<quotePs(build.string())<<" --target "<<(buildingHost?"EngineHostUpdate":buildingEngine?"3DGameEngineDemo":"EngineEditorCode")<<" -j 4 *>> "<<quotePs(log.string())<<"\n$buildExit=$LASTEXITCODE\nif($buildExit -ne 0){Add-Content -LiteralPath $buildLog -Value ('C++ build error: process exited with code '+$buildExit)}\nexit $buildExit\n} catch { $_ | Out-String | Add-Content -LiteralPath $buildLog; Add-Content -LiteralPath $buildLog -Value ('Build script error: '+$_.Exception.Message); exit 1 }\n";out.close();
  std::wstring command=L"powershell.exe -NoProfile -ExecutionPolicy Bypass -File \""+script.wstring()+L"\"";
  STARTUPINFOW si{sizeof(si)};si.dwFlags=STARTF_USESHOWWINDOW;si.wShowWindow=SW_HIDE;PROCESS_INFORMATION pi{};
  if(!CreateProcessW(nullptr,command.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,root.c_str(),&si,&pi)){error="Cannot start C++ compiler: "+std::to_string(GetLastError());return;}
  CloseHandle(pi.hThread);process=pi.hProcess;dirty=false;error.clear();SetWindowTextW(window,L"3DGameEngine — compiling...");
 }
 // Launcher code is staged for the user's next launch. A compiler completion
 // must never close the persistent window or start a replacement process.
 void completeBuild(DWORD code){
  if(code==0){
   if(!dirty){
    try{
     if(buildingHost)hostUpdatePending=true;
     else if(!hostAbiPending){editorCode.load(binary);if(buildingEngine||!runtimeRunning)reload=true;}
     error.clear();engineDirty=false;hostDirty=false;
    }catch(const std::exception& e){error=e.what();}
   }
  }else{error=engine::ErrorText::readBuildLog(log);if(error.empty())error="C++ build failed (exit code "+std::to_string(code)+"); no diagnostic was captured. Log: "+log.string();}
  SetWindowTextW(window,L"3DGameEngine");
 }
 int poll(const char** result){
  MSG msg;while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){if(msg.message==WM_QUIT){quit=true;break;}TranslateMessage(&msg);DispatchMessageW(&msg);}
  auto now=std::chrono::steady_clock::now();
  if(now>=next){next=now+std::chrono::milliseconds(750);auto current=scan();if(current!=files){changedFiles(current);files=std::move(current);dirty=true;changed=now;}}
  if(process&&WaitForSingleObject(process,0)==WAIT_OBJECT_0){DWORD code=1;GetExitCodeProcess(process,&code);CloseHandle(process);process=nullptr;
   completeBuild(code);
  }
  if(dirty&&!process&&now-changed>std::chrono::milliseconds(750))startBuild();
  RECT r;GetClientRect(window,&r);if(auto child=GetWindow(window,GW_CHILD)){RECT c;GetClientRect(child,&c);if(c.right!=r.right||c.bottom!=r.bottom)SetWindowPos(child,nullptr,0,0,r.right,r.bottom,SWP_NOZORDER|SWP_NOACTIVATE);}
  *result=error.empty()?nullptr:error.c_str();return quit?2:reload?1:0;
 }
 void beginReload(){
  runtimeVisible=false;message=L"Reloading engine...";
  if(auto child=GetWindow(window,GW_CHILD))ShowWindow(child,SW_HIDE);
  InvalidateRect(window,nullptr,TRUE);UpdateWindow(window);
 }
 void frameReady(){
  if(runtimeVisible)return;
  if(auto child=GetWindow(window,GW_CHILD)){
   ShowWindow(child,SW_SHOWNOACTIVATE);
   if(GetActiveWindow()==window)SetFocus(child);
   runtimeVisible=true;
  }
 }
 void installUpdatedHostAfterExit(){
  // The running executable cannot be overwritten. A hidden helper waits for
  // normal user-requested exit, then installs the launcher without starting it.
  const auto script=build/"hot-reload-install-host.ps1";
  std::ofstream out(script);
  out<<"$ErrorActionPreference='Stop'\n";
  out<<"try {\nWait-Process -Id "<<GetCurrentProcessId()<<" -ErrorAction SilentlyContinue\n";
  out<<"$installed=$false\nfor($attempt=0;$attempt -lt 60;$attempt++){try{Copy-Item -LiteralPath "<<quotePs((binary/"host-update/3DGameEngine.exe").string())<<" -Destination "<<quotePs((binary/"3DGameEngine.exe").string())<<" -Force;$installed=$true;break}catch{Start-Sleep -Milliseconds 500}}\n";
  out<<"if(-not $installed){throw 'Could not install rebuilt launcher'}\n";
  out<<"}catch{$_ | Out-File -Encoding utf8 "<<quotePs((build/"hot-reload-host-install-error.log").string())<<"}\n";out.close();
  std::wstring command=L"powershell.exe -NoProfile -ExecutionPolicy Bypass -File \""+script.wstring()+L"\"";
  STARTUPINFOW si{sizeof(si)};si.dwFlags=STARTF_USESHOWWINDOW;si.wShowWindow=SW_HIDE;PROCESS_INFORMATION pi{};
  if(!CreateProcessW(nullptr,command.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,root.c_str(),&si,&pi))throw std::runtime_error("Cannot start launcher update: "+std::to_string(GetLastError()));
  CloseHandle(pi.hThread);CloseHandle(pi.hProcess);
 }
 static int callback(void* value,const char** error){return static_cast<Host*>(value)->poll(error);}
};
LRESULT CALLBACK windowProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l){auto* host=reinterpret_cast<Host*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
 if(msg==WM_SETFOCUS || (msg==WM_PARENTNOTIFY && (LOWORD(w)==WM_LBUTTONDOWN || LOWORD(w)==WM_RBUTTONDOWN || LOWORD(w)==WM_MBUTTONDOWN))){if(auto child=GetWindow(hwnd,GW_CHILD))SetFocus(child);if(msg==WM_SETFOCUS)return 0;}
 if(msg==WM_CLOSE || (msg==WM_KEYDOWN && w==VK_ESCAPE && !(l&(1LL<<30)))){if(host&&!host->quit&&engine::confirmExit(hwnd))host->quit=true;return 0;}
 if(msg==WM_PAINT){PAINTSTRUCT ps;auto dc=BeginPaint(hwnd,&ps);RECT r;GetClientRect(hwnd,&r);FillRect(dc,&r,reinterpret_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(235,235,235));if(host){std::wstring text=host->message;if(!host->error.empty()){int n=MultiByteToWideChar(CP_UTF8,0,host->error.data(),int(host->error.size()),nullptr,0);text.resize(n);MultiByteToWideChar(CP_UTF8,0,host->error.data(),int(host->error.size()),text.data(),n);auto gray=CreateSolidBrush(RGB(80,80,80));FillRect(dc,&r,gray);DeleteObject(gray);}r.left+=40;r.right-=40;r.top+=80;DrawTextW(dc,text.c_str(),-1,&r,DT_CENTER|DT_WORDBREAK);}EndPaint(hwnd,&ps);return 0;}
 return DefWindowProcW(hwnd,msg,w,l);
}
int WINAPI WinMain(HINSTANCE instance,HINSTANCE,LPSTR arguments,int){
 if(std::string(arguments).find("--reload-smoke")!=std::string::npos)SetEnvironmentVariableA("ENGINE_RELOAD_SMOKE","1");
 SetProcessDPIAware();Host host;wchar_t path[32768];GetModuleFileNameW(nullptr,path,32768);host.binary=fs::path(path).parent_path();
 host.packaged=fs::is_regular_file(host.binary/"portable.flag");
 if(host.packaged){host.root=host.binary;host.build=host.binary;}
 host.files=host.scan();
 WNDCLASSW wc{};wc.hInstance=instance;wc.lpfnWndProc=windowProc;wc.lpszClassName=L"EnginePersistentHost";wc.hCursor=LoadCursor(nullptr,IDC_ARROW);wc.hbrBackground=reinterpret_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));RegisterClassW(&wc);
 // Place the persistent outer window, not the GLFW child that is recreated on reload.
 const DWORD style=WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN;
 RECT frame{0,0,1440,900};AdjustWindowRectEx(&frame,style,FALSE,0);
 int x=CW_USEDEFAULT,y=CW_USEDEFAULT,width=frame.right-frame.left,height=frame.bottom-frame.top;
 POINT cursor{};MONITORINFO monitor{};monitor.cbSize=sizeof(monitor);
 if(GetCursorPos(&cursor)&&GetMonitorInfoW(MonitorFromPoint(cursor,MONITOR_DEFAULTTONEAREST),&monitor)){
  const RECT& area=monitor.rcWork;
  width=std::min(width,static_cast<int>(area.right-area.left));
  height=std::min(height,static_cast<int>(area.bottom-area.top));
  x=area.left+(area.right-area.left-width)/2;
  y=area.top+(area.bottom-area.top-height)/2;
 }
 host.window=CreateWindowW(wc.lpszClassName,L"3DGameEngine",style,x,y,width,height,nullptr,nullptr,instance,nullptr);
 if(!host.window)return 1;SetWindowLongPtrW(host.window,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(&host));ShowWindow(host.window,SW_SHOW);UpdateWindow(host.window);
 std::ofstream trace(host.build/"hot-reload-host.log",std::ios::app);trace<<"host "<<GetCurrentProcessId()<<" window "<<host.window<<std::endl;
 while(!host.quit){host.reload=false;host.runtimeVisible=false;host.message=host.generation?L"Reloading engine...":L"Loading engine...";InvalidateRect(host.window,nullptr,TRUE);UpdateWindow(host.window);
  auto live=host.binary/(L"EngineRuntime.live-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(++host.generation)+L".dll");
  trace<<"loading "<<host.generation<<std::endl;HMODULE module=nullptr;int result=-1;
  try {host.editorCode.load(host.binary);fs::copy_file(host.binary/"EngineRuntime.dll",live,fs::copy_options::overwrite_existing);module=LoadLibraryW(live.c_str());if(!module)throw std::runtime_error("Cannot load EngineRuntime.dll: "+std::to_string(GetLastError()));
   auto run=reinterpret_cast<EngineRunFunction>(GetProcAddress(module,"EngineRun"));if(!run)throw std::runtime_error("Engine runtime ABI entry missing");
   EngineHostBridge bridge{host.window,&host,host.currentScene.c_str(),[](void* value,const char* scene){static_cast<Host*>(value)->currentScene=scene;},&Host::callback,[](void* value){static_cast<Host*>(value)->beginReload();},[](void* value){static_cast<Host*>(value)->frameReady();},[](void* value,EditorField* field){static_cast<Host*>(value)->editorCode.configure(field);},[](void* value,const char* panel,void* context,EditorPanelAction action){return static_cast<Host*>(value)->editorCode.draw(panel,context,action);}};std::vector<char> error(65536);host.runtimeRunning=true;result=run(&bridge,error.data(),unsigned(error.size()));host.runtimeRunning=false;if(result<0)host.error=error.data();
  }catch(const std::exception& e){host.runtimeRunning=false;host.error=e.what();}
  trace<<"runtime result "<<result<<" "<<host.error<<std::endl;
  if(module)FreeLibrary(module);std::error_code ec;fs::remove(live,ec);
  if(result==0||result==2)break;if(result==1)continue;
  InvalidateRect(host.window,nullptr,TRUE);UpdateWindow(host.window);
  auto failedAssets=host.assetStamps();auto nextAssetScan=std::chrono::steady_clock::now();
  while(!host.quit&&!host.reload){const char* error;host.poll(&error);
   if(std::chrono::steady_clock::now()>=nextAssetScan){nextAssetScan=std::chrono::steady_clock::now()+std::chrono::seconds(1);if(host.assetStamps()!=failedAssets){host.error.clear();host.reload=true;}}
   InvalidateRect(host.window,nullptr,FALSE);Sleep(100);
  }
 }
 if(host.hostUpdatePending){try{host.installUpdatedHostAfterExit();}catch(const std::exception& e){MessageBoxA(host.window,e.what(),"Launcher update failed",MB_OK|MB_ICONERROR);}}
 DestroyWindow(host.window);return 0;
}
