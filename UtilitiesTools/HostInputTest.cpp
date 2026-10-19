#define WinMain EngineHostTestUnusedEntry
#include "Core/EngineHost.cpp"
#undef WinMain
#include "Tools/Camera.h"
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
#include <iostream>
void check(bool value,const char* message){if(!value)throw std::runtime_error(message);}
int main()try{
 Host host;host.files=host.scan();
 WNDCLASSW wc{};wc.hInstance=GetModuleHandleW(nullptr);wc.lpfnWndProc=windowProc;wc.lpszClassName=L"EngineInputRegression";RegisterClassW(&wc);
 host.window=CreateWindowW(wc.lpszClassName,L"Input regression",WS_OVERLAPPEDWINDOW,0,0,320,240,nullptr,nullptr,wc.hInstance,nullptr);
 SetWindowLongPtrW(host.window,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(&host));
 {
 engine::WindowConfig config;config.visible=false;config.width=300;config.height=200;
 engine::Window window(config);engine::Input input(window);engine::SceneCamera camera;
 auto child=glfwGetWin32Window(window.nativeHandle());
 SetWindowLongPtrW(child,GWL_STYLE,WS_CHILD|WS_VISIBLE);SetParent(child,host.window);
 ShowWindow(host.window,SW_SHOW);SetActiveWindow(host.window);SetFocus(child);
 check(input.focused(),"Embedded render window incorrectly reports unfocused");
 auto frame=[&]{input.beginFrame();const char* error=nullptr;check(host.poll(&error)==0,"Unexpected host reload");window.pollEvents();};
 frame();
 for(int key: {'W','A','S','D'}){
  const auto before=camera.position;PostMessageW(child,WM_KEYDOWN,key,1|(LPARAM(MapVirtualKeyW(key,MAPVK_VK_TO_VSC))<<16));frame();
  check(input.keyPressed(key)&&input.keyDown(key),"Host event pump lost key press");camera.update(input,.016f);check(glm::length(camera.position-before)>.001f,"WASD did not move camera");
  PostMessageW(child,WM_KEYUP,key,1|(LPARAM(MapVirtualKeyW(key,MAPVK_VK_TO_VSC))<<16)|(LPARAM(3)<<30));frame();check(!input.keyDown(key),"Key release stuck");
 }
 PostMessageW(child,WM_MOUSEWHEEL,MAKEWPARAM(0,WHEEL_DELTA),0);frame();check(input.scrollDelta().y==1,"Host event pump lost wheel event");
 PostMessageW(child,WM_RBUTTONDOWN,MK_RBUTTON,MAKELPARAM(20,20));frame();camera.update(input,.016f);
 RECT clip{},bounds{};GetClipCursor(&clip);GetClientRect(child,&bounds);POINT origin{};ClientToScreen(child,&origin);
 check(input.cursorCaptured()&&clip.left==origin.x&&clip.top==origin.y&&clip.right-clip.left==bounds.right,"Embedded mouse capture failed");
 // Exercise GLFW's real cursor callback through native events without moving the desktop cursor.
 glfwSetInputMode(window.nativeHandle(),GLFW_RAW_MOUSE_MOTION,GLFW_FALSE);
 const float yaw=camera.yaw;PostMessageW(child,WM_MOUSEMOVE,0,MAKELPARAM(100,80));PostMessageW(child,WM_MOUSEMOVE,0,MAKELPARAM(110,80));frame();camera.update(input,.016f);check(camera.yaw!=yaw,"Mouse event did not rotate camera");
 SetFocus(host.window);check(GetFocus()==child,"Host did not restore child focus");
 SetFocus(nullptr);check(!input.focused()&&!input.keyDown(GLFW_KEY_W),"Focus loss retained input");
 SetFocus(host.window);check(input.focused(),"Focus regain failed");
 camera.releaseInput(input);
 host.beginReload();check(!IsWindowVisible(child)&&!host.runtimeVisible,"Reload exposed an unfinished render window");
 host.frameReady();check(IsWindowVisible(child)&&host.runtimeVisible&&input.focused(),"Completed frame did not restore render window and focus");
 host.frameReady();check(input.focused(),"Repeated presentation changed focus");
 }
 DestroyWindow(host.window);std::cout<<"PASS embedded focus, WASD, key release, wheel, mouse capture, camera rotation, focus restoration\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
