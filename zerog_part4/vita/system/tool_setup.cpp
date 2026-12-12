// FLUX CAPACITOR: runs the setup tool (setup.cpp) inside the combined app.
// Every header setup.cpp includes is included here first, outside the namespace; the tool's own code then lands in namespace
// zgt_setup, so its globals and helper names cannot clash with the other tools. If you add an #include to setup.cpp, add it here too.
#include <psp2/ctrl.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>
#include "zerog/setuplogic.h"
#ifdef HAVE_VITA2D
#include <vita2d.h>
#include "../common/zgui.h"
#include "../common/ui_vita2d.h"
#endif
#include "toolhost.h"   // after the headers: redirects vita2d_init/fini and sceKernelExitProcess to the host
namespace zgt_setup {
#include "setup.cpp"
}
int zgt_setup_main() { return zgt_setup::main(); }
