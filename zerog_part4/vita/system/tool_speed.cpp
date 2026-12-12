// FLUX CAPACITOR: runs the speed tool (speed.cpp) inside the combined app.
// Every header speed.cpp includes is included here first, outside the namespace; the tool's own code then lands in namespace
// zgt_speed, so its globals and helper names cannot clash with the other tools. If you add an #include to speed.cpp, add it here too.
#include <psp2/ctrl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/power.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <string>
#include <vector>
#include <vita2d.h>
#include "../common/zgui.h"
#include "../common/vitafs.h"
#include "../common/vitanav.h"
#include "zerog/fastscroll.h"
#include "zerog/palette.h"
#include "zerog/speedstat.h"
#include "toolhost.h"   // after the headers: redirects vita2d_init/fini and sceKernelExitProcess to the host
namespace zgt_speed {
#include "speed.cpp"
}
int zgt_speed_main() { return zgt_speed::main(0, nullptr); }
