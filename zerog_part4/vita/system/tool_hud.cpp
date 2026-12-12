// FLUX CAPACITOR: runs the hud tool (hud.cpp) inside the combined app.
// Every header hud.cpp includes is included here first, outside the namespace; the tool's own code then lands in namespace
// zgt_hud, so its globals and helper names cannot clash with the other tools. If you add an #include to hud.cpp, add it here too.
#include <psp2/ctrl.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <stdio.h>
#include <string.h>
#ifdef HAVE_VITA2D
#include <vita2d.h>
#include "../common/ui_vita2d.h"
#endif
#include "hudmodel.h"
#include "zerog/fastscroll.h"
#ifdef HAVE_VITA2D
#include <vita2d.h>
#endif
#include "toolhost.h"   // after the headers: redirects vita2d_init/fini and sceKernelExitProcess to the host
namespace zgt_hud {
#include "hud.cpp"
}
int zgt_hud_main() { return zgt_hud::main(); }
