// FLUX CAPACITOR: runs the plugins tool (plugins.cpp) inside the combined app.
// Every header plugins.cpp includes is included here first, outside the namespace; the tool's own code then lands in namespace
// zgt_plugins, so its globals and helper names cannot clash with the other tools. If you add an #include to plugins.cpp, add it here too.
#include <psp2/ctrl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <string>
#include <vector>
#include <vita2d.h>
#include "../common/zgui.h"
#include "../common/cfgedit.h"
#include "../common/vitafs.h"
#include "../common/vitanav.h"
#include "zerog/fastscroll.h"
#include "zerog/palette.h"
#include "zerog/pluginlist.h"
#include "toolhost.h"   // after the headers: redirects vita2d_init/fini and sceKernelExitProcess to the host
namespace zgt_plugins {
#include "plugins.cpp"
}
int zgt_plugins_main() { return zgt_plugins::main(0, nullptr); }
