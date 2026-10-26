#include "Core/CenteredDialog.h"
#include <iostream>
#include <cstdlib>
static HWND owner=nullptr;static int seen=0;static bool centered=true;static int response=IDCANCEL;
static LRESULT CALLBACK observe(int code,WPARAM w,LPARAM l){
    if(code==HCBT_ACTIVATE){const auto dialog=reinterpret_cast<HWND>(w);if(GetWindow(dialog,GW_OWNER)==owner){
        RECT outer{},box{};GetWindowRect(owner,&outer);GetWindowRect(dialog,&box);
        const auto width=box.right-box.left,height=box.bottom-box.top;
        LONG x=outer.left+((outer.right-outer.left)-width)/2,y=outer.top+((outer.bottom-outer.top)-height)/2;
        MONITORINFO m{sizeof(m)};GetMonitorInfoW(MonitorFromWindow(owner,MONITOR_DEFAULTTONEAREST),&m);
        if(x+width>m.rcWork.right)x=m.rcWork.right-width;if(x<m.rcWork.left)x=m.rcWork.left;
        if(y+height>m.rcWork.bottom)y=m.rcWork.bottom-height;if(y<m.rcWork.top)y=m.rcWork.top;
        centered=centered&&std::abs(box.left-x)<=1&&std::abs(box.top-y)<=1;++seen;
        PostMessageW(dialog,WM_COMMAND,response,0);
    }}return CallNextHookEx(nullptr,code,w,l);
}
int main(){
    owner=CreateWindowExW(0,L"STATIC",L"Dialog positioning test",WS_OVERLAPPEDWINDOW,120,100,800,600,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!owner)return 1;const auto hook=SetWindowsHookExW(WH_CBT,observe,nullptr,GetCurrentThreadId());if(!hook)return 2;
    const auto first=engine::centeredMessageBox(owner,L"保存定位测试",L"定位测试",MB_OKCANCEL);
    SetWindowPos(owner,nullptr,260,180,600,400,SWP_NOZORDER|SWP_NOACTIVATE);
    const auto second=engine::centeredMessageBox(owner,L"修改窗口位置后仍应居中",L"定位测试",MB_OKCANCEL);
    const auto exit=engine::centeredConfirmExit(owner);
    const auto cancelDelete=engine::confirmSceneDelete(owner,"测试场景");response=IDOK;
    const auto acceptDelete=engine::confirmSceneDelete(owner,"测试场景");
    UnhookWindowsHookEx(hook);DestroyWindow(owner);
    if(first!=IDCANCEL||second!=IDCANCEL||exit||cancelDelete||!acceptDelete||seen!=5||!centered){std::cerr<<"Dialog center/lifecycle check failed: "<<seen<<' '<<centered;return 3;}
    std::cout<<"PASS: 5 native dialogs centered; delete accept/cancel, UTF-8 name and hook cleanup completed\n";
}
