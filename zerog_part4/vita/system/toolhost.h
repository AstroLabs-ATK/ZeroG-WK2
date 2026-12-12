// FLUX CAPACITOR tool host: included by each tool_*.cpp AFTER the tool's headers (so the real prototypes are already declared).
// Inside a tool, vita2d is started once for the whole app and kept (a second sceGxm start-up after a shutdown is avoided), and
// sceKernelExitProcess returns to the FLUX CAPACITOR menu instead of closing the app.
#pragma once
namespace zgsys {
int v2dInit();
int v2dInitAdvanced(unsigned int poolBytes);
int v2dFini();
[[noreturn]] void exitTool(int code);
}
#define vita2d_init() ::zgsys::v2dInit()
#define vita2d_init_advanced(n) ::zgsys::v2dInitAdvanced(n)
#define vita2d_fini() ::zgsys::v2dFini()
#define sceKernelExitProcess(c) (::zgsys::exitTool(c), 0)
