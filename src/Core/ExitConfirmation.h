#pragma once

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace engine {
inline bool confirmExit(HWND owner) {
    static thread_local bool showing=false;
    if(showing)return false;
    showing=true;
    const int result=MessageBoxW(owner,L"确定要退出 3DGameEngine 吗？",L"确认退出",
        MB_OKCANCEL|MB_ICONQUESTION|MB_DEFBUTTON2|MB_APPLMODAL);
    showing=false;
    return result==IDOK;
}
}
#endif
