// FLUX CAPACITOR: runs the perf tool (perf.cpp) inside the combined app.
// Every header perf.cpp includes is included here first, outside the namespace; the tool's own code then lands in namespace
// zgt_perf, so its globals and helper names cannot clash with the other tools. If you add an #include to perf.cpp, add it here too.
#include <psp2/appmgr.h>
#include <psp2/ctrl.h>
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/power.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <string>
#include <vector>
#include <vita2d.h>
#include "../common/zgui.h"
#include "../common/vitanav.h"
#include "zerog/fastscroll.h"
#include "zerog/palette.h"
#include "zerog/frameadvice.h"
#include "zerog/perfprofile.h"
#include "zerog/sfo.h"
#include "zerog/xmb.h"
#include "toolhost.h"   // after the headers: redirects vita2d_init/fini and sceKernelExitProcess to the host
namespace zgt_perf {
#include "perf.cpp"
}
int zgt_perf_main() { return zgt_perf::main(0, nullptr); }
