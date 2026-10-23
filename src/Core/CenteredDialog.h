#pragma once
#ifdef _WIN32
#include "Core/ExitConfirmation.h"
#include <string_view>
#include <string>
#include <stdexcept>

namespace engine {
// Position native dialogs at activation, before their first visible frame.
class CenteredDialogScope final {
    HWND owner_=nullptr;
    HHOOK hook_=nullptr;
    CenteredDialogScope* previous_=nullptr;
    inline static thread_local CenteredDialogScope* current_=nullptr;
    static LRESULT CALLBACK callback(int code,WPARAM w,LPARAM l){
        auto* scope=current_;
        if(code==HCBT_ACTIVATE&&scope&&scope->owner_){
            const auto dialog=reinterpret_cast<HWND>(w);wchar_t name[16]{};
            GetClassNameW(dialog,name,16);
            if(std::wstring_view(name)==L"#32770"&&GetWindow(dialog,GW_OWNER)==scope->owner_){
                RECT owner{},popup{};
                if(GetWindowRect(scope->owner_,&owner)&&GetWindowRect(dialog,&popup)){
                    const auto width=popup.right-popup.left,height=popup.bottom-popup.top;
                    LONG x=owner.left+((owner.right-owner.left)-width)/2,y=owner.top+((owner.bottom-owner.top)-height)/2;
                    MONITORINFO monitor{sizeof(monitor)};
                    if(GetMonitorInfoW(MonitorFromWindow(scope->owner_,MONITOR_DEFAULTTONEAREST),&monitor)){
                        const auto& work=monitor.rcWork;
                        if(x+width>work.right)x=work.right-width;if(x<work.left)x=work.left;
                        if(y+height>work.bottom)y=work.bottom-height;if(y<work.top)y=work.top;
                    }
                    SetWindowPos(dialog,nullptr,x,y,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
                }
            }
        }
        return CallNextHookEx(nullptr,code,w,l);
    }
public:
    explicit CenteredDialogScope(HWND owner):owner_(owner?GetAncestor(owner,GA_ROOT):GetActiveWindow()),previous_(current_){current_=this;hook_=SetWindowsHookExW(WH_CBT,callback,nullptr,GetCurrentThreadId());}
    ~CenteredDialogScope(){if(hook_)UnhookWindowsHookEx(hook_);current_=previous_;}
    CenteredDialogScope(const CenteredDialogScope&)=delete;
    CenteredDialogScope& operator=(const CenteredDialogScope&)=delete;
    HWND owner()const noexcept{return owner_;}
};
inline int centeredMessageBox(HWND owner,const wchar_t* text,const wchar_t* title,UINT flags){CenteredDialogScope center(owner);return MessageBoxW(center.owner(),text,title,flags);}
inline bool centeredConfirmExit(HWND owner){CenteredDialogScope center(owner);return confirmExit(center.owner());}
inline bool confirmSceneDelete(HWND owner,std::string_view name){
    const int count=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,name.data(),int(name.size()),nullptr,0);
    if(count<=0)throw std::runtime_error("Invalid scene name encoding.");
    std::wstring scene(count,L'\0');MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,name.data(),int(name.size()),scene.data(),count);
    const auto text=L"确定删除场景“"+scene+L"”及其数据？";
    return centeredMessageBox(owner,text.c_str(),L"删除场景",MB_OKCANCEL|MB_ICONWARNING|MB_DEFBUTTON1|MB_APPLMODAL)==IDOK;
}
}
#endif
