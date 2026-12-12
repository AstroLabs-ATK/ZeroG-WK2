// FLUX CAPACITOR: one app for the system tools that used to be seven separate bubbles:
//   Setup (install the plugin pack), Plugins (switch / remove plugins, profiles), Boot Doctor, Storage Tidy, Speedcheck, Perf (PSVshell /
//   VitaGrafix per game) and HUD settings. Each tool is its original code, unchanged apart from where it lives (see tool_*.cpp and toolhost.h).
// A tool's "quit" returns to this menu. A tool's globals keep their values after it returns, so opening a tool a second time restarts the app
// (sceAppMgrLoadExec) and opens that tool straight away in a clean process. The old apps' data folders and settings are still used as before.
// Perf's clock test relaunches the app; this menu sees the test in ux0:data/zerog_perf/trial.txt and goes straight back into Perf.
// Honest limits: checked against the VitaSDK headers on a PC only; never built with VitaSDK or run on a Vita.
#include <psp2/appmgr.h>
#include <psp2/ctrl.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vita2d.h>
#include "../common/zgui.h"
#include "../common/vitafs.h"
#include "zerog/perfprofile.h"

int zgt_setup_main(); int zgt_plugins_main(); int zgt_doctor_main(); int zgt_tidy_main(); int zgt_speed_main(); int zgt_perf_main(); int zgt_hud_main();

namespace zgsys {
static jmp_buf gJmp; static bool gInTool = false, gV2d = false;
int v2dInit() { if (gV2d) return 0; gV2d = true; return vita2d_init_advanced(2 * 1024 * 1024); }
int v2dInitAdvanced(unsigned int poolBytes) { if (gV2d) return 0; gV2d = true; return vita2d_init_advanced(poolBytes < 2u * 1024 * 1024 ? 2u * 1024 * 1024 : poolBytes); }
int v2dFini() { return 0; }   // kept running for the menu; released when the app ends
void exitTool(int code) { if (gInTool) longjmp(gJmp, 1); vita2d_fini(); sceKernelExitProcess(code); for (;;) {} }
}

struct Tool { const char* key; const char* name; const char* what; int (*run)(); };
static const Tool kTools[] = {
  {"setup", "Setup", "install or repair the ZERO-G plugin pack (config.txt is backed up first)", zgt_setup_main},
  {"plugins", "Plugins", "see every plugin, switch them on/off, profiles, remove one for good", zgt_plugins_main},
  {"doctor", "Boot Doctor", "find plugin lines that slow booting or cannot work, fix the safe ones", zgt_doctor_main},
  {"tidy", "Storage Tidy", "move leftover installers, temp files and orphaned data to a trash you can undo", zgt_tidy_main},
  {"speed", "Speedcheck", "measure storage, CPU and memory speed and compare with the last run", zgt_speed_main},
  {"perf", "Perf", "per-game clocks (PSVshell) and resolution / FPS (VitaGrafix)", zgt_perf_main},
  {"hud", "HUD settings", "what the ZERO-G HUD overlay shows in games", zgt_hud_main},
};
static const int kN = int(sizeof kTools / sizeof kTools[0]);
static const char* kNext = "ux0:data/zerog/system_next.txt";

static bool gRan[kN] = {};
static void runTool(int i) {
  // A second run in the same process would start from the first run's leftover state: restart the app and come back into the tool.
  if (gRan[i]) { zgfs::mkdirs("ux0:data/zerog"); if (zgfs::writeText(kNext, kTools[i].key)) { char* const av[] = {nullptr}; if (sceAppMgrLoadExec("app0:eboot.bin", av, nullptr) >= 0) for (;;) sceKernelDelayThread(100000); sceIoRemove(kNext); } }
  gRan[i] = true;
  if (setjmp(zgsys::gJmp) == 0) { zgsys::gInTool = true; kTools[i].run(); }
  zgsys::gInTool = false;
}

int main(int, char**) {
  zgsys::v2dInit(); zgui::loadTheme(); vita2d_pgf* font = vita2d_load_default_pgf();
  sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
  // Straight into a tool: after a restart for a second run, or when Perf's clock test relaunched the app.
  { std::string k; if (zgfs::readAll(kNext, k, 32)) { sceIoRemove(kNext); while (!k.empty() && (k.back() == '\n' || k.back() == '\r' || k.back() == ' ')) k.pop_back(); for (int i = 0; i < kN; ++i) if (k == kTools[i].key) runTool(i); } }
  { std::string s; zerog::perf::Trial t; if (zgfs::readAll("ux0:data/zerog_perf/trial.txt", s, 512) && zerog::perf::parse(s, t) && (t.phase == zerog::perf::Trial::Armed || t.phase == zerog::perf::Trial::Running)) for (int i = 0; i < kN; ++i) if (!strcmp(kTools[i].key, "perf")) runTool(i); }
  int sel = 0; unsigned prev = ~0u; float quitHold = 0.f; bool circleFree = false; uint64_t last = sceKernelGetProcessTimeWide();   // quitting needs a fresh Circle press (a tool is often left by holding Circle)
  for (;;) {
    const uint64_t now = sceKernelGetProcessTimeWide(); const float dt = float(now - last) / 1e6f; last = now;
    SceCtrlData pad; memset(&pad, 0, sizeof pad); sceCtrlPeekBufferPositive(0, &pad, 1);
    const unsigned down = pad.buttons & ~prev; prev = pad.buttons;   // prev starts all-set, so buttons still held when a tool returns do nothing
    if (down & SCE_CTRL_DOWN) sel = (sel + 1) % kN;
    if (down & SCE_CTRL_UP) sel = (sel + kN - 1) % kN;
    if (down & SCE_CTRL_CROSS) { runTool(sel); prev = ~0u; quitHold = 0.f; circleFree = false; continue; }
    if (!(pad.buttons & SCE_CTRL_CIRCLE)) circleFree = true;
    if (circleFree && (pad.buttons & SCE_CTRL_CIRCLE)) { quitHold += dt; if (quitHold >= 1.f) break; } else quitHold = 0.f;
    vita2d_set_clear_color(zgui::th().bg);
    vita2d_start_drawing(); vita2d_clear_screen(); zgui::background();
    zgui::header(font, "FLUX CAPACITOR", "setup, plugins and system tools", zgui::th().accent[0]);
    for (int i = 0; i < kN; ++i) {
      const float y = 70.f + float(i) * 60.f; const bool on = i == sel;
      zgui::card(40, y, 880, 52, on ? zgui::th().accent[0] : zgui::th().faint, on);
      vita2d_pgf_draw_text(font, 60, y + 24, on ? zgui::th().value : zgui::th().text, 0.95f, kTools[i].name);
      vita2d_pgf_draw_text(font, 60, y + 44, zgui::th().dim, 0.62f, kTools[i].what);
    }
    zgui::footerLine(font, "cross open   hold circle 1 s quit   (inside a tool, its own quit comes back here)");
    if (quitHold > 0.f) vita2d_draw_rectangle(0, 538, 960.f * quitHold, 6, zgui::th().accent[0]);
    vita2d_end_drawing(); vita2d_wait_rendering_done(); vita2d_swap_buffers();
  }
  vita2d_free_pgf(font); vita2d_fini(); sceKernelExitProcess(0); return 0;
}
