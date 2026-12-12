// ZERO-G HUD settings app: edits ux0:data/zerog_hud/config.bin, which the HUD plugin re-reads every ~10 s.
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
using namespace zghudapp;
static bool save(const Config& c) {
  sceIoMkdir("ux0:data", 0777); sceIoMkdir("ux0:data/zerog_hud", 0777);
  SceUID f = sceIoOpen("ux0:data/zerog_hud/config.bin", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
  if (f < 0) return false;
  int n = sceIoWrite(f, &c, sizeof c);
  sceIoClose(f);
  return n == (int)sizeof c;
}
int main() {
  Config c; SceUID f = sceIoOpen("ux0:data/zerog_hud/config.bin", SCE_O_RDONLY, 0);
  if (f >= 0) { Config t; if (sceIoRead(f, &t, sizeof t) == (int)sizeof t) c = t; sceIoClose(f); }
  zerog::hud::sanitize(c);
#ifdef HAVE_VITA2D
  vita2d_init(); vita2d_pgf* font = vita2d_load_default_pgf(); zgui::loadTheme();
#endif
  zerog::FastScroll scr; uint64_t lastT = sceKernelGetProcessTimeWide();
  int sel = 0; unsigned prev = 0; char msg[48] = ""; uint64_t until = 0;
  for (;;) {
    SceCtrlData d; memset(&d, 0, sizeof d); sceCtrlPeekBufferPositive(0, &d, 1);
    const unsigned pr = d.buttons & ~prev; prev = d.buttons; const uint64_t now = sceKernelGetProcessTimeWide();
    if (pr & SCE_CTRL_CIRCLE) break;
    { float dt = float(now - lastT) / 1e6f; if (dt > 0.1f) dt = 0.1f; lastT = now;
      const int m = scr.step(d.buttons & SCE_CTRL_DOWN, d.buttons & SCE_CTRL_UP, pr & SCE_CTRL_DOWN, pr & SCE_CTRL_UP, dt);
      if (pr & (SCE_CTRL_DOWN | SCE_CTRL_UP)) sel = (sel + m + R_COUNT) % R_COUNT;   // a tap wraps around
      else { sel += m; if (sel < 0) sel = 0; if (sel >= R_COUNT) sel = R_COUNT - 1; } }   // holding stops at the ends
    int dir = (pr & SCE_CTRL_RIGHT) ? 1 : ((pr & SCE_CTRL_LEFT) ? -1 : 0);
    if ((pr & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT | SCE_CTRL_CROSS)) && sel != R_SAVE) adjust(c, sel, dir);
    if (((pr & SCE_CTRL_CROSS) && sel == R_SAVE) || (pr & SCE_CTRL_START)) { snprintf(msg, sizeof msg, save(c) ? "Saved (HUD reloads within 10 s)" : "Could not save"); until = now + 3000000; }
#ifdef HAVE_VITA2D
    {   // drawn on the shared UI kit
      namespace ui = zerog::ui; static ui::Canvas cv; const ui::Theme& t = ui::T();
      cv.clear(); ui::background(cv);
      ui::header(cv, "ZERO-G HUD", nullptr, 0, 0, nullptr, 0, t.accent[3]);
      for (int i = 0; i < R_COUNT; ++i) { char v[32]; valueText(c, i, v, sizeof v);
        const bool onoff = std::strcmp(v, "on") == 0 || std::strcmp(v, "off") == 0 || std::strcmp(v, "ON") == 0 || std::strcmp(v, "OFF") == 0;
        ui::RowSpec r{kNames[i], i == R_SAVE ? "press X" : v, i == R_SAVE ? ui::RAction : (onoff ? ui::RToggle : ui::RChoice), (std::strcmp(v, "on") == 0 || std::strcmp(v, "ON") == 0) ? 1.f : 0.f, false, -1.f, i == sel, false, false};
        ui::row(cv, 16, 60 + float(i) * ui::kRowH, 600, r, t.accent[3]); }
      ui::panel(cv, 632, 60, 312, 200, "IN A GAME", t.accent[1]);
      cv.print(646, 108, ui::kSmall, t.text, ui::Left, "hold L + R + SELECT for 1 s:"); cv.print(646, 126, ui::kSmall, t.dim, ui::Left, "show or hide the HUD");
      cv.print(646, 160, ui::kSmall, t.text, ui::Left, "hold L + R + START for 1 s:"); cv.print(646, 178, ui::kSmall, t.dim, ui::Left, "resolution page");
      const ui::Hint h[] = {{ui::GUpDown, "row"}, {ui::GLeftRight, "change"}, {ui::GStart, "save"}, {ui::GCircle, "exit"}}; ui::footer(cv, h, 4, nullptr);
      ui::toast(cv, now < until ? msg : nullptr, now < until ? 3.f - float(until - now) / 1e6f : 99.f, t.ok, 3.f);
      vita2d_start_drawing(); vita2d_clear_screen(); zgui::drawCanvas(font, cv);
    }
    vita2d_end_drawing(); vita2d_wait_rendering_done(); vita2d_swap_buffers();
#else
    sceKernelDelayThread(16000); (void)msg; (void)until;
#endif
  }
#ifdef HAVE_VITA2D
  vita2d_free_pgf(font); vita2d_fini();
#endif
  sceKernelExitProcess(0); return 0;
}
