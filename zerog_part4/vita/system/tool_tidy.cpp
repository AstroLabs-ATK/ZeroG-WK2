// FLUX CAPACITOR: runs the tidy tool (tidy.cpp) inside the combined app.
// Every header tidy.cpp includes is included here first, outside the namespace; the tool's own code then lands in namespace
// zgt_tidy, so its globals and helper names cannot clash with the other tools. If you add an #include to tidy.cpp, add it here too.
#include <psp2/ctrl.h>
#include <psp2/kernel/processmgr.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <set>
#include <string>
#include <vector>
#include <vita2d.h>
#include "../common/zgui.h"
#include "../common/vitafs.h"
#include "../common/vitanav.h"
#include "zerog/fastscroll.h"
#include "zerog/palette.h"
#include "zerog/tidy.h"
#include "toolhost.h"   // after the headers: redirects vita2d_init/fini and sceKernelExitProcess to the host
namespace zgt_tidy {
#include "tidy.cpp"
}
int zgt_tidy_main() { return zgt_tidy::main(0, nullptr); }
