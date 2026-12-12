// FLUX CAPACITOR: runs the doctor tool (doctor.cpp) inside the combined app.
// Every header doctor.cpp includes is included here first, outside the namespace; the tool's own code then lands in namespace
// zgt_doctor, so its globals and helper names cannot clash with the other tools. If you add an #include to doctor.cpp, add it here too.
#include <psp2/ctrl.h>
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
#include "zerog/palette.h"
#include "zerog/taicfg.h"
#include "zerog/fastscroll.h"
#include "toolhost.h"   // after the headers: redirects vita2d_init/fini and sceKernelExitProcess to the host
namespace zgt_doctor {
#include "doctor.cpp"
}
int zgt_doctor_main() { return zgt_doctor::main(0, nullptr); }
