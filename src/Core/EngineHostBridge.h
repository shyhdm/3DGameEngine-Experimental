#pragma once
// Only POD and C function pointers cross the host/runtime DLL boundary.
struct EngineHostBridge {
 void* window;
 void* user;
 const char* initialScene;
 void (*rememberScene)(void*,const char*);
 int (*poll)(void* user,const char** error); // 0 continue, 1 reload, 2 exit
 void (*beginReload)(void* user);
 void (*frameReady)(void* user);
};
using EngineRunFunction=int(*)(const EngineHostBridge*,char*,unsigned);
